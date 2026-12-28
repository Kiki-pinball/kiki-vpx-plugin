// license:GPLv3+

#include "KikiRuntime.h"

#include "KikiCommon.h"
#include "KikiDisplaySource.h"
#include "KikiSetup.h"
#include "KikiSaveProtection.h"
#include "KikiLocalPlayer.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <format>

namespace Kiki {
namespace {

constexpr size_t MAX_PENDING_CHANGES = 4096;
constexpr size_t AUDIO_CHUNK_FRAMES = 2048;

// Keep the bounded storage on the producer for synchronous cabinet edges.
// A script receives an owning vector only when it actually drains events.
template<class T>
void DrainEvents(std::vector<T>& source, std::vector<T>& result, bool retain)
{
	if (!retain)
		result.swap(source);
	else if (!source.empty()) {
		result.assign(source.begin(), source.end());
		source.clear();
	}
}

bool ParseManualNumber(const std::string& manualId, uint32_t* number)
{
	if (manualId.empty() || manualId.size() > 9)
		return false;
	uint32_t value = 0;
	for (const char c : manualId) {
		if (c < '0' || c > '9')
			return false;
		value = value * 10u + uint32_t(c - '0');
	}
	*number = value;
	return true;
}

int RuntimeEnvironmentOptionState(const char* name)
{
	const char* value = name ? getenv(name) : nullptr;
	if (!value || !value[0])
		return -1;
	std::string normalized(value);
	std::transform(normalized.begin(), normalized.end(), normalized.begin(),
		[](unsigned char character) { return static_cast<char>(std::tolower(character)); });
	if (normalized == "1" || normalized == "on" || normalized == "yes" ||
	    normalized == "true")
		return 1;
	if (normalized == "0" || normalized == "off" || normalized == "no" ||
	    normalized == "false")
		return 0;
	return -1;
}

/* The host admits one caller per lane and answers a second one BUSY instead of
 * waiting. The pump holds the status and input lanes for a moment on every
 * pass, so a call from another thread retries briefly rather than reporting
 * the collision as its answer. Bounded, because a guest restart holds every
 * lane for as long as the machine takes to boot. Only for rare calls a user
 * starts; the frame path reads what the pump sampled instead. keepTrying is
 * asked before every attempt and ends the retry with BUSY. */
template<class Call, class Continue> int32_t RetryBusy(Call&& call, Continue&& keepTrying)
{
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(5);
	for (;;) {
		if (!keepTrying())
			return KIKI_HOST_BUSY;
		const int32_t status = call();
		if (status != KIKI_HOST_BUSY || std::chrono::steady_clock::now() >= deadline)
			return status;
		std::this_thread::yield();
	}
}

template<class Call> int32_t RetryBusy(Call&& call)
{
	return RetryBusy(std::forward<Call>(call), [] { return true; });
}

/* How long the status lane may answer BUSY before the pump stops working on
 * its last observation. Every caller of the status lane besides the pump makes
 * one bounded call, so this needs a caller that misbehaves; it keeps a stop or
 * fault from going unnoticed behind one. */
constexpr uint64_t MAX_BUSY_STATUS_MS = 1000;

/* How long the pump waits for the lanes before it gives up restarting a
 * machine. The others in a lane each make one bounded call, so they are out
 * of it long before this; without the wait a restart that met one of them on
 * a busy computer ended the game. */
constexpr uint64_t MAX_BUSY_RESTART_MS = 2000;

} // namespace

KikiRuntime::~KikiRuntime() { Stop(); }

bool KikiRuntime::Start(const KikiRuntimeConfig& config, const KikiRuntimeHost& host, std::string* error)
{
	const auto profile = ResolvedProfile::Find(config.profileId, config.systemId);
	if (!profile) {
		if (error) *error = "The selected runtime does not contain this machine profile";
		return false;
	}
	return Start(config, *profile, host, error);
}

bool KikiRuntime::Start(const KikiRuntimeConfig& request, const ResolvedProfile& resolved,
	const KikiRuntimeHost& host, std::string* error)
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	const kiki_host_profile& profile = resolved.get();
	if (request.profileId != profile.profile_id ||
	    (!request.systemId.empty() && request.systemId != profile.system_id)) {
		if (error) *error = "The selected runtime does not contain this machine profile";
		return false;
	}
	KikiRuntimeConfig config = request;
	config.systemId = profile.system_id;
	if (m_session) {
		// Only the same machine on the same installation, with the same protection, joins the running session.
		if (m_pumpRunning && config.systemId == m_config.systemId && config.profileId == m_config.profileId &&
		    config.installationId == m_config.installationId && config.gamePath == m_config.gamePath &&
		    config.sysrootPath == m_config.sysrootPath && config.statePath == m_originalStatePath &&
		    config.protectEditorSaves == m_config.protectEditorSaves)
			return true;
		if (error) *error = "Stop the active table before opening another session";
		return false;
	}
	if (UsesPreparedGame(profile) && config.protectEditorSaves) {
		if (error) *error = kProtectedPreparedLaunchError;
		return false;
	}
	m_capabilities = profile.capabilities;
	m_originalStatePath = config.statePath;
	/* A successful kiki_host_start leaves the machine running. Seeded before
	 * the pump exists, so its first observation is never overwritten; a pump
	 * that stops on a fault clears m_pumpRunning, which Running() also reads. */
	m_hostState = KIKI_HOST_RUNNING;
	if (UsesPreparedGame(profile)) return StartPrepared(config, host, error);
	m_config = config;
	ResetLaunchStartup();
	m_host = host;
	kiki::game_library::InstallationPaths installation;
	try {
		installation.image = PathFromUtf8(m_config.sysrootPath.c_str());
		installation.state = PathFromUtf8(m_config.statePath.c_str());
		installation.id = m_config.installationId;
	} catch (const std::exception&) {
		if (error)
			*error = "Kiki cannot represent the selected installation paths";
		return false;
	}
	kiki::game_library::InstallationPaths normalizedInstallation;
	if (!kiki::game_library::validateInstallationPaths(
	        installation, &normalizedInstallation, error))
		return false;
	installation = std::move(normalizedInstallation);
	const auto existingStatePolicy =
		kiki::game_library::ExistingStatePolicy::RequireIdentity;
	if (!m_stateLease.acquire(installation.state, error) ||
	    !kiki::game_library::initializeStateOnce(
		    installation, existingStatePolicy, error)) {
		m_practiceState.clear();
		m_stateLease.release();
		return false;
	}
	if (m_config.protectEditorSaves) {
		if (!m_practiceState.prepare(installation.state, error)) {
			m_practiceState.clear();
			m_stateLease.release();return false;
		}
		const auto practicePath = m_practiceState.path().u8string();
		m_config.statePath.assign(reinterpret_cast<const char*>(practicePath.data()), practicePath.size());
	}
    auto options = HostRecord<kiki_host_options>();
    options.required_capabilities = KIKI_HOST_CAP_REALTIME_SWITCH | KIKI_HOST_CAP_CPU_FRAME |
                                    KIKI_HOST_CAP_AUDIO_S16 | KIKI_HOST_CAP_SIGNALS;
    options.system_id = profile.system_id;
    options.profile_id = profile.profile_id;
    options.game_path = m_config.gamePath.c_str();
    options.sysroot_path = m_config.sysrootPath.c_str();
    options.state_path = m_config.statePath.c_str();
    options.player_uuid = m_config.playerUuid.empty() ? nullptr : m_config.playerUuid.c_str();
    options.run_dir = m_config.runDir.empty() ? nullptr : m_config.runDir.c_str();
    options.control_port = m_config.controlPort;
    options.control_bind_address = m_config.controlBindAddress.empty() ? "127.0.0.1" : m_config.controlBindAddress.c_str();
    options.node_lcd_bank = m_config.nodeLcdBankPath.empty() ? nullptr : m_config.nodeLcdBankPath.c_str();
    options.flags = KIKI_HOST_OPTION_VIDEO_DECODE;
    if (m_config.recordScores) options.flags |= KIKI_HOST_OPTION_RECORD_SCORES;
    const int online = RuntimeEnvironmentOptionState("KIKI_RUNTIME_FLAG_IC_ONLINE");
    if (online >= 0) m_config.icOnline = online != 0;
    if (m_config.icOnline) options.flags |= KIKI_HOST_OPTION_ONLINE;
    int topper = RuntimeEnvironmentOptionState("KIKI_RUNTIME_OPTIONAL_FEATURE_TOPPER");
    options.topper = uint32_t(topper + 1);
    auto status = kiki_host_open(&options, &m_session);
    if (!status) status = kiki_host_start(m_session);
    if (status) {
        if (error) *error = HostFailure(m_session, status);
        CloseHost(m_session);
        m_practiceState.clear();
        m_stateLease.release();
        return false;
    }
	uint32_t displayWidth = 1920;
	uint32_t displayHeight = 1080;
	uint32_t displayFormat = KIKI_DISPLAY_RGB24;
	uint32_t displayTechnology = KIKI_DISPLAY_TECHNOLOGY_LCD;
	uint32_t displayFrameBytes = 0;
    auto info = HostRecord<kiki_host_frame>();
    if (!kiki_host_get_display(m_session, 0, &info)) {
		displayWidth = info.width;
		displayHeight = info.height;
		displayFormat = info.pixel_format;
		displayTechnology = Kiki::DisplayIsDotMatrix(info.pixel_format) ? KIKI_DISPLAY_TECHNOLOGY_DOT_MATRIX_LED : KIKI_DISPLAY_TECHNOLOGY_LCD;
		displayFrameBytes = info.bytes;
	}
	if (!displayFrameBytes)
		displayFrameBytes = uint32_t(size_t(displayWidth) * displayHeight * 3u);
	m_displayWidth = displayWidth;
	m_displayHeight = displayHeight;
	m_displayFormat = displayFormat;
	m_displayTechnology = displayTechnology;
	const size_t displayPixels = size_t(displayWidth) * displayHeight;
	{
		std::lock_guard<std::mutex> lock(m_frameMutex);
		m_renderFrame.assign(size_t(displayWidth) * displayHeight * 3u, 0);
		for (DmdFrameSlot& slot : m_dmdFrames) {
			slot.luminance.assign(
				Kiki::DisplayIsDotMatrix(displayFormat) ? displayPixels : 0, 0.f);
			slot.shades.assign(
				Kiki::DisplayIsDotMatrix(displayFormat) ? displayPixels : 0, 0);
		}
		m_dmdWriteSlot = 0;
		m_dmdReadSlot = 0;
		m_frameId++;
	}
	m_stagingFrame.assign(displayFrameBytes, 0);
	m_frameSequence = 0;
	/* A machine's second screen (a node-driven LCD insert) is NOT ready here:
	 * the guest has to load its content first, which happens well into the
	 * boot. PumpInsertDisplay picks it up when it appears. */
	m_insertAvailable = false;
	uint32_t audioRate = 44100;
	uint32_t audioChannels = 2;
    auto audio = HostRecord<kiki_host_audio>();
    if (!kiki_host_get_audio_format(m_session, &audio) && audio.channels && audio.channels <= 2) {
        audioRate = audio.sample_rate;
        audioChannels = audio.channels;
    }
    m_audioLowLatency = (m_capabilities & KIKI_HOST_CAP_LOW_LATENCY_AUDIO) != 0;
	m_audioRate = audioRate;
	m_audioChannels = audioChannels;
	m_audioEpochUs = 0;
	m_audioSent = 0;
	m_audioContinuity.Reset();
	m_audioGeneration++;
	m_pumpRunning = true;
	try {
		m_pump = std::thread([this] { PumpMain(); });
	} catch (const std::exception& exception) {
		m_pumpRunning = false;
		CloseHost(m_session);
		m_practiceState.clear();
		m_stateLease.release();
		if (error)
			*error = std::string("Unable to start the Kiki host pump: ") + exception.what();
		return false;
	}
	return true;
}

void KikiRuntime::Stop()
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	m_audioGeneration++;
	m_pumpRunning = false;
	{
		std::lock_guard<std::mutex> queue(m_queueMutex);
		if (m_nativeNotify) m_nativeNotify();
	}
	m_queueCv.notify_all();
	if (m_pump.joinable())
		m_pump.join();
	m_hostState = 0;
	{
		std::lock_guard<std::mutex> lock(m_contactMutex);
		m_namedContacts.clear();
	}
	m_systemReady = false;
    m_machineCatalog.clear();
    m_contacts = {};
    m_capabilities = 0;
    m_systemControls = false;
    CloseHost(m_session);
	{
		std::lock_guard<std::mutex> lock(m_queueMutex);
		m_switchQueue.clear();
		m_pumpCommands.clear();
		m_pendingReleases.clear();
	}
	{
		std::lock_guard<std::mutex> lock(m_stateMutex);
		memset(m_lampState, 0, sizeof(m_lampState));
		memset(m_giState, 0, sizeof(m_giState));
		memset(m_lampReported, 0, sizeof(m_lampReported));
		memset(m_giReported, 0, sizeof(m_giReported));
		m_outputLevelSeq = 0;
		memset(m_coilState, 0, sizeof(m_coilState));
		memset(m_coilReported, 0, sizeof(m_coilReported));
		memset(m_switchState, 0, sizeof(m_switchState));
		memset(m_mirrorOrder, 0, sizeof(m_mirrorOrder));
		m_stringSwitchState.clear();
		memset(m_motorState, 0, sizeof(m_motorState));
		memset(m_motorSeen, 0, sizeof(m_motorSeen));
		m_changedCoils.clear();
		m_nativeV1 = false;
		m_scriptLampBlocks = m_feedbackLampBlocks = 0;
		ResetCoilEvents();
		m_changedMotors.clear();
		m_systemServos.clear();
		memset(m_lampFeedback, 0, sizeof(m_lampFeedback));
		memset(m_giFeedback, 0, sizeof(m_giFeedback));
		memset(m_switchFeedback, 0, sizeof(m_switchFeedback));
		memset(m_coilFeedback, 0, sizeof(m_coilFeedback));
		memset(m_coilTable, 0, sizeof(m_coilTable));
		m_feedbackCoils.clear();
		m_feedbackOverflowWarned = false;
		m_outputDropWarned = false;
		ResetNativeSignals();
		m_systemEventTimes.clear();
	}
	{
		std::lock_guard<std::mutex> lock(m_frameMutex);
		ResetFrames();
		m_stagingFrame.clear();
		/* The insert belongs to the stopped session; a queued source-list
		 * broadcast that runs after this must not re-advertise it. */
		m_insertAvailable = false;
	}
	m_audioEpochUs = 0;
	m_audioSent = 0;
	m_audioContinuity.Reset();
	m_practiceState.clear();
	m_stateLease.release();
}

bool KikiRuntime::Running() const
{
	// No host call: a status query here would collide with the pump's and read BUSY as stopped.
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	const uint32_t state = m_hostState.load();
	return m_session && m_pumpRunning && (state == KIKI_HOST_RUNNING || state == KIKI_HOST_STARTING);
}

bool KikiRuntime::DeviceStateAvailable() const
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	return m_session != nullptr || m_systemControls;
}

std::string KikiRuntime::PlayerStateDirectory() const
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	return m_session ? m_config.statePath : std::string();
}

std::string KikiRuntime::LogInActivePlayer(const char* uuid, bool online)
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	if (!m_session || (m_config.systemId != "spike2" && m_config.systemId != "spike3"))
		return "Start a supported SPIKE 2 or SPIKE 3 table to log in.";
	if (!m_config.icOnline) return "Enable player login and restart the table.";
	if (online && !m_config.recordScores) return "Testing only. Start a table in Play mode to use Kiki IC.";
	const auto payload = uuid ? std::string(uuid) : LocalPlayer::LoginPayload(PathFromUtf8(m_config.statePath.c_str()), m_config.playerUuid);
	if (payload.empty()) return "Create or select a default player under Local players.";
	return QueueQrScanLocked(payload, nullptr) ? "Login sent. Check the player on the game display."
	                                         : "Login rejected. Check that the game is ready to scan.";
}

bool KikiRuntime::QueueQrScan(const std::string& payload, std::string* error)
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	return QueueQrScanLocked(payload, error);
}

bool KikiRuntime::QueueQrScanLocked(const std::string& payload, std::string* error)
{
	if (!m_session) {
		if (error)
			*error = "Start the Kiki runtime before scanning a QR code";
		return false;
	}
	// The pump sets switches in the same input lane; a scan must not be lost to that.
	const int32_t status = RetryBusy([&] {
		return kiki_host_spike_queue_qr(m_session, payload.c_str());
	});
	if (status == KIKI_STATUS_OK)
		return true;
	if (error) {
		*error = HostFailure(m_session, status);
	}
	return false;
}

bool KikiRuntime::DisplayIsDotMatrix() const
{
	return Kiki::DisplayIsDotMatrix(m_displayFormat.load());
}

DisplayFrame KikiRuntime::RenderFrame()
{
	std::lock_guard<std::mutex> lock(m_frameMutex);
	return DisplayFrame { m_frameId, m_renderFrame.data() };
}

DisplayFrame KikiRuntime::DmdRenderFrame()
{
	std::lock_guard<std::mutex> lock(m_frameMutex);
	return DisplayFrame { m_frameId, m_dmdFrames[m_dmdReadSlot].luminance.data() };
}

DisplayFrame KikiRuntime::DmdIdentifyFrame()
{
	std::lock_guard<std::mutex> lock(m_frameMutex);
	return DisplayFrame { m_frameId, m_dmdFrames[m_dmdReadSlot].shades.data() };
}

DisplayFrame KikiRuntime::InsertRenderFrame()
{
	std::lock_guard<std::mutex> lock(m_frameMutex);
	return DisplayFrame { m_insertFrameId, m_insertFrames[m_insertReadSlot].data() };
}

bool KikiRuntime::ConfigureDisplayRegions(const std::string& json, std::string* error)
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	if (m_session) {
		if (error) *error = "ConfigureDisplayRegions must be called before Run";
		return false;
	}
	std::lock_guard<std::mutex> lock(m_frameMutex);
	return m_displayRegions.Configure(json, error);
}

std::vector<DisplayRegion> KikiRuntime::DisplayRegionSources(uint32_t source)
{
	std::lock_guard<std::mutex> lock(m_frameMutex);
	if (source != m_displayRegions.Source()) return {};
	const uint32_t width = source == 3 ? m_insertWidth.load() : m_displayWidth.load();
	const uint32_t height = source == 3 ? m_insertHeight.load() : m_displayHeight.load();
	if (source == 3 && !m_insertAvailable) return {};
	if ((source == 1 && DisplayIsDotMatrix()) ||
		width != m_displayRegions.Width() || height != m_displayRegions.Height()) {
		LOGE(std::format("Display regions require RGB source {} at {}x{}; actual source is {}x{}{}",
			source, m_displayRegions.Width(), m_displayRegions.Height(), width, height,
			(source == 1 && DisplayIsDotMatrix()) ? " (dot matrix)" : ""));
		return {};
	}
	return m_displayRegions.Definitions();
}

DisplayFrame KikiRuntime::RegionRenderFrame(uint32_t id)
{
	std::lock_guard<std::mutex> lock(m_frameMutex);
	return { m_displayRegions.Sequence(), m_displayRegions.Frame(id) };
}

std::vector<uint8_t> KikiRuntime::DmdLuminancePercent()
{
	std::vector<uint8_t> pixels;
	std::lock_guard<std::mutex> lock(m_frameMutex);
	const std::vector<uint8_t>& shades = m_dmdFrames[m_dmdReadSlot].shades;
	pixels.reserve(shades.size());
	for (uint8_t shade : shades)
		pixels.push_back(Kiki::DmdShadePercent(shade));
	return pixels;
}

std::vector<int> KikiRuntime::DmdGrayPixels()
{
	std::vector<int> pixels;
	std::lock_guard<std::mutex> lock(m_frameMutex);
	const std::vector<uint8_t>& shades = m_dmdFrames[m_dmdReadSlot].shades;
	pixels.reserve(shades.size());
	for (uint8_t shade : shades)
		pixels.push_back(Kiki::DmdShadeGrayPixel(shade));
	return pixels;
}

int KikiRuntime::SwitchState(unsigned int index)
{
	if (index >= MAX_SWITCHES)
		return 0;
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return m_switchState[index];
}

bool KikiRuntime::SwitchStateId(const std::string& manualId)
{
	uint32_t number;
	if (ParseManualNumber(manualId, &number))
		return SwitchState(number) != 0;
	return RuntimeSwitchStateId(manualId);
}

bool KikiRuntime::RuntimeSwitchStateId(const std::string& manualId)
{
	// Read the runtime-visible contact, including runtime-owned mechanism limits.
	// This snapshot does not acknowledge that the guest has processed a transition.
	{
		std::lock_guard<std::mutex> lock(m_contactMutex);
		const auto found = m_namedContacts.find(manualId);
		if (found != m_namedContacts.end() && found->second.sampled)
			return found->second.closed;
		if (found == m_namedContacts.end()) {
			if (m_namedContacts.size() >= MAX_SWITCHES)
				return false;
			m_namedContacts.emplace(manualId, NamedContact {});
		}
	}
	/* Until the pump has sampled a new name, ask once, without waiting for
	 * Start or Stop and without retrying; the topper asks again next frame. */
	std::unique_lock<std::mutex> lifecycle(m_lifecycleMutex, std::try_to_lock);
	if (!lifecycle.owns_lock() || !m_session || m_hostState.load() != KIKI_HOST_RUNNING)
		return false;
	kiki_switch_diagnostics_t diagnostics;
	memset(&diagnostics, 0, sizeof(diagnostics));
	diagnostics.struct_size = sizeof(diagnostics);
	const int32_t status = kiki_host_spike_switch_diagnostics(
		m_session, manualId.c_str(), &diagnostics, sizeof(diagnostics));
	if (status == KIKI_HOST_BUSY)
		return false;
	const bool closed = status == KIKI_STATUS_OK && diagnostics.visible_closed != 0;
	std::lock_guard<std::mutex> lock(m_contactMutex);
	const auto found = m_namedContacts.find(manualId);
	if (found != m_namedContacts.end() && !found->second.sampled)
		found->second = { true, closed };
	return closed;
}

/* Pump thread. Samples the contacts readers asked for by name, at most every
 * 10 ms; a busy lane keeps the last value until the next round. */
void KikiRuntime::PumpNamedContacts()
{
	const uint64_t now = NowMs();
	if (now < m_nextContactSampleMs)
		return;
	m_nextContactSampleMs = now + 10;
	std::vector<std::string> names;
	{
		std::lock_guard<std::mutex> lock(m_contactMutex);
		for (const auto& entry : m_namedContacts)
			names.push_back(entry.first);
	}
	for (const std::string& name : names) {
		kiki_switch_diagnostics_t diagnostics;
		memset(&diagnostics, 0, sizeof(diagnostics));
		diagnostics.struct_size = sizeof(diagnostics);
		const int32_t status = kiki_host_spike_switch_diagnostics(
			m_session, name.c_str(), &diagnostics, sizeof(diagnostics));
		if (status == KIKI_HOST_BUSY)
			continue;
		// An unknown name reads open, as it always has.
		std::lock_guard<std::mutex> lock(m_contactMutex);
		const auto found = m_namedContacts.find(name);
		if (found != m_namedContacts.end())
			found->second = { true, status == KIKI_STATUS_OK && diagnostics.visible_closed != 0 };
	}
}

DiagnosticRows KikiRuntime::StartDiagnostics()
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	kiki_runtime_start_diagnostics_t snapshot {};
	snapshot.struct_size = sizeof(snapshot);
	snapshot.failed_device_index = UINT32_MAX;
	const int32_t status = m_session ? RetryBusy([&] {
		return kiki_host_spike_start_diagnostics(m_session, &snapshot, sizeof(snapshot));
	}) : KIKI_STATUS_INVALID_STATE;
	return StartDiagnosticsToArray(status, snapshot);
}

std::vector<int> KikiRuntime::ProfileProbe(const std::string& tag)
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	kiki_runtime_profile_probe_diagnostics_t snapshot {};
	snapshot.struct_size = sizeof(snapshot);
	const int32_t status = m_session ? RetryBusy([&] {
		return kiki_host_spike_profile_probes(m_session, &snapshot, sizeof(snapshot));
	}) : KIKI_STATUS_INVALID_STATE;
	return ProfileProbeToArray(status, snapshot, tag);
}

int KikiRuntime::SwitchRule(int switchId, int driverId)
{
	std::unique_lock<std::mutex> lifecycleLock(m_lifecycleMutex, std::try_to_lock);
	if (!lifecycleLock.owns_lock() || switchId < 0 || driverId < 0) return -1;
	if (!m_session) return -1;
	uint32_t rulePermission = 0;
	return kiki_host_switch_rule(m_session, uint32_t(switchId), uint32_t(driverId), &rulePermission) == KIKI_STATUS_OK
		? (rulePermission <= 2 ? int(rulePermission) : -1) : -1;
}

bool KikiRuntime::SetPaused(bool paused)
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	if (!m_session || !m_pumpRunning || !(m_capabilities & KIKI_HOST_CAP_PAUSE)) return false;
    SwitchCommand command;
    command.pause = true;
    command.closed = paused;
    Enqueue(std::move(command));
    return true;
}

DiagnosticRows KikiRuntime::EventQueueDiagnostics()
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	kiki_runtime_event_queue_diagnostics_t snapshot {};
	snapshot.struct_size = sizeof(snapshot);
	const int32_t status = m_session ? RetryBusy([&] {
		return kiki_host_spike_event_queue_diagnostics(m_session, &snapshot, sizeof(snapshot));
	}) : KIKI_STATUS_INVALID_STATE;
	return EventQueueDiagnosticsToArray(status, snapshot);
}

void KikiRuntime::QueueSwitch(uint32_t manualId, bool closed, uint64_t holdMs)
{
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	if ((!m_session && !m_systemControls) || !m_pumpRunning || manualId >= MAX_SWITCHES)
		return;
	SwitchCommand command;
	command.manualId = manualId;
	command.closed = closed ? 1 : 0;
	command.holdMs = holdMs;
	if (m_systemControls && m_systemReady && !holdMs && TryNativeSwitch(command))
		return;
	EnqueueMirrored(std::move(command));
}

void KikiRuntime::QueueSwitchId(const std::string& manualId, bool closed, uint64_t holdMs)
{
	uint32_t number;
	if (ParseManualNumber(manualId, &number)) {
		QueueSwitch(number, closed, holdMs);
		return;
	}
	std::lock_guard<std::mutex> lifecycle(m_lifecycleMutex);
	if (!m_session || !m_pumpRunning)
		return;
	SwitchCommand command;
	command.stringId = manualId;
	command.closed = closed ? 1 : 0;
	command.holdMs = holdMs;
	EnqueueMirrored(std::move(command));
}

int KikiRuntime::Motor(int number)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	if (number >= 0 && number < int(MAX_MOTORS)) return m_motorState[number];
	const auto servo = m_systemServos.find(uint32_t(number));
	return servo == m_systemServos.end() ? 0 : servo->second;
}

int KikiRuntime::Lamp(int number)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return number >= 0 && number < int(LampCount()) ? m_lampState[number] : 0;
}

int KikiRuntime::Solenoid(int number)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return number >= 0 && number < int(MAX_COILS) ? m_coilState[number] : 0;
}

int KikiRuntime::GI(int number)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return number >= 0 && number < int(MAX_GI) ? m_giState[number] : 0;
}

std::vector<int> KikiRuntime::Switches()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return std::vector<int>(m_switchState, m_switchState + MAX_SWITCHES);
}

std::vector<int> KikiRuntime::Lamps()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return std::vector<int>(m_lampState, m_lampState + LampCount());
}

std::vector<int> KikiRuntime::Solenoids()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return std::vector<int>(m_coilState, m_coilState + MAX_COILS);
}

std::vector<int> KikiRuntime::GIStrings()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return std::vector<int>(m_giState, m_giState + MAX_GI);
}

uint64_t KikiRuntime::NowMs()
{
	return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count());
}

void KikiRuntime::Enqueue(SwitchCommand&& command)
{
	std::lock_guard<std::mutex> lock(m_queueMutex);
	command.inputOrder = ++m_inputOrder;
	m_switchQueue.push_back(std::move(command));
	NotifySwitchQueue();
}

void KikiRuntime::EnqueueMirrored(SwitchCommand&& command)
{
	// Mirror and queue describe one input edge. Restart must observe both or
	// neither; publishing them under separate locks can resurrect an old level.
	std::scoped_lock lock(m_stateMutex, m_queueMutex);
	command.inputOrder = ++m_inputOrder;
	if (!command.stringId.empty())
		m_stringSwitchState[command.stringId] = uint8_t(command.closed);
	else if (command.manualId < MAX_SWITCHES) {
		m_switchState[command.manualId] = uint8_t(command.closed);
		m_mirrorOrder[command.manualId] = command.inputOrder;
	}
	m_switchQueue.push_back(std::move(command));
	NotifySwitchQueue();
}

void KikiRuntime::MirrorSwitch(const SwitchCommand& command)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	if (!command.stringId.empty())
		m_stringSwitchState[command.stringId] = uint8_t(command.closed);
	else if (command.manualId < MAX_SWITCHES && command.inputOrder >= m_mirrorOrder[command.manualId]) {
		m_switchState[command.manualId] = uint8_t(command.closed);
		m_mirrorOrder[command.manualId] = command.inputOrder;
	}
}

/* Preserve the legacy duration heuristic for existing tables and feedback.
 * It also filters legitimate short pulses; duration alone cannot identify a
 * self-test. The opt-in CoilEvents stream precedes this filter.
 * Caller holds m_stateMutex. */
bool KikiRuntime::AcceptCoilEvent(uint32_t manualId, uint32_t value, uint32_t durationMs)
{
	const bool energized = value != 0;
	const uint32_t minPulse = uint32_t(std::max(0, m_config.coilMinPulseMs));
	if (energized && durationMs > 0 && durationMs < minPulse)
		return false;
	if (!energized && !m_coilReported[manualId])
		return false;
	m_coilReported[manualId] = energized;
	m_coilState[manualId] = uint8_t(value);
	return true;
}

void KikiRuntime::PrepareNativeV1()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	m_changedCoils.reserve(MAX_PENDING_CHANGES);
	m_feedbackCoils.reserve(MAX_PENDING_CHANGES);
	m_coilEvents.reserve(MAX_PENDING_CHANGES);
	m_nativeV1 = true;
}

void KikiRuntime::SetCoilEventsEnabled(bool enabled)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	if (m_coilEventsEnabled == enabled)
		return;
	m_coilEventsEnabled = enabled;
	m_coilEvents.clear();
	m_coilEventsOverflow = false;
	m_coilEventDrops = 0;
	if (enabled)
		for (uint32_t id = 0; id < MAX_COILS; ++id)
			if (m_rawCoilSeen[id])
				m_coilEvents.push_back({ id, m_rawCoilState[id], 0, COIL_EVENT_RESYNC });
}

bool KikiRuntime::CoilEventsEnabled()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return m_coilEventsEnabled;
}

double KikiRuntime::CoilEventDrops()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	return double(m_coilEventDrops);
}

std::vector<CoilEvent> KikiRuntime::DrainCoilEvents()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	std::vector<CoilEvent> events;
	if (m_coilEventsOverflow) {
		// Atomically replace lost history with unfiltered current levels.
		for (uint32_t id = 0; id < MAX_COILS; ++id)
			if (m_rawCoilSeen[id])
				events.push_back({ id, m_rawCoilState[id], 0, COIL_EVENT_RESYNC });
		m_coilEventsOverflow = false;
	} else {
		DrainEvents(m_coilEvents, events, m_nativeV1);
	}
	return events;
}

void KikiRuntime::RecordCoilEvent(uint32_t manualId, uint32_t value, uint32_t durationMs)
{
	if (manualId >= MAX_COILS || value > 255)
		return;
	// Drop loader kicks before both raw and filtered VPX delivery. Do not
	// save an ON level that could be replayed by a later resynchronization.
	if (m_holdLaunch && (manualId == 1 || manualId == 2)) return;
	m_rawCoilState[manualId] = uint8_t(value);
	m_rawCoilSeen[manualId] = true;
	if (m_coilEventsEnabled) {
		if (m_coilEvents.size() >= MAX_PENDING_CHANGES) {
			m_coilEventDrops += m_coilEvents.size();
			m_coilEvents.clear();
			m_coilEventsOverflow = true;
		}
		if (m_coilEventsOverflow)
			++m_coilEventDrops;
		else
			m_coilEvents.push_back({ manualId, value, durationMs, 0 });
	}
	if (AcceptCoilEvent(manualId, value, durationMs))
		PushCoilChange({ int(manualId), int(value) });
}

void KikiRuntime::ResetCoilEvents()
{
	m_coilEvents.clear();
	m_coilEventsOverflow = false;
	m_coilEventDrops = 0;
	// Release held mechanisms before publishing any events from the next guest.
	if (m_coilEventsEnabled)
		for (uint32_t id = 0; id < MAX_COILS; ++id)
			if (m_rawCoilSeen[id])
				m_coilEvents.push_back({ id, 0, 0, COIL_EVENT_RESYNC });
	memset(m_rawCoilState, 0, sizeof(m_rawCoilState));
	// Keep seen IDs so overflow before the next drain still recovers every off.
}

void KikiRuntime::WarnDroppedOutput(uint32_t kind, uint32_t manualId)
{
	if (m_outputDropWarned)
		return;
	m_outputDropWarned = true;
	LOGW(std::format("output kind {} manual id {} exceeds the plugin's device "
		"table and was dropped (further drops are not reported)", kind, manualId));
}

std::vector<OutputChange> KikiRuntime::Drain(std::vector<OutputChange>& source)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	std::vector<OutputChange> result;
	result.swap(source);
	return result;
}

std::vector<OutputChange> KikiRuntime::DrainChanged(const uint8_t* state, uint8_t* reported, uint32_t count)
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	std::vector<OutputChange> result;
	DiffInto(state, reported, count, result);
	return result;
}

/* Caller holds m_stateMutex. */
void KikiRuntime::DiffInto(const uint8_t* state, uint8_t* reported, uint32_t count, std::vector<OutputChange>& changes)
{
	for (uint32_t i = 0; i < count; i++) {
		if (state[i] == reported[i])
			continue;
		reported[i] = state[i];
		changes.push_back({ int(i), state[i] });
	}
}

void KikiRuntime::RecordNativeLamp(uint32_t address, uint8_t value)
{
	static_assert(MAX_SYSTEM_LAMPS <= 32 * 64 && MAX_SYSTEM_LAMPS % 64 == 0);
	m_lampState[address] = value;
	const uint32_t block = 1u << (address / 64);
	m_scriptLampBlocks |= block;
	m_feedbackLampBlocks |= block;
}

void KikiRuntime::DrainLampsInto(uint8_t* reported, uint32_t& blocks, std::vector<OutputChange>& changes)
{
	if (!m_nativeV1) {
		DiffInto(m_lampState, reported, LampCount(), changes);
		return;
	}
	// Multiple writes may cancel before a reader runs. Preserve ascending
	// address order and compare against that reader's last delivered level.
	for (; blocks; blocks &= blocks - 1) {
		const uint32_t first = std::countr_zero(blocks) * 64;
		for (uint32_t i = first; i < first + 64; ++i) {
			if (m_lampState[i] == reported[i]) continue;
			reported[i] = m_lampState[i];
			changes.push_back({ int(i), m_lampState[i] });
		}
	}
}

std::vector<OutputChange> KikiRuntime::DrainChangedLamps()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	std::vector<OutputChange> changes;
	DrainLampsInto(m_lampReported, m_scriptLampBlocks, changes);
	return changes;
}

std::vector<OutputChange> KikiRuntime::DrainChangedSolenoids()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	std::vector<OutputChange> changes;
	DrainEvents(m_changedCoils, changes, m_nativeV1);
	// Scripts and feedback drain independently. Deliver queued impulses in
	// order, then reconcile dropped final levels against this reader alone.
	for (const auto& change : changes)
		m_coilTable[change.number] = uint8_t(change.value);
	// Native edges are the only writers to this table. A dropped edge
	// is possible only when the reader's queue reached capacity.
	if (!m_nativeV1 || changes.size() >= MAX_PENDING_CHANGES)
		DiffInto(m_coilState, m_coilTable, MAX_COILS, changes);
	return changes;
}

FeedbackChanges KikiRuntime::DrainFeedbackChanges()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	FeedbackChanges changes;
	DiffInto(m_switchState, m_switchFeedback, MAX_SWITCHES, changes.switches);
	DrainLampsInto(m_lampFeedback, m_feedbackLampBlocks, changes.lamps);
	DiffInto(m_giState, m_giFeedback, MAX_GI, changes.gi);
	DrainEvents(m_feedbackCoils, changes.coils, m_nativeV1);
	for (const OutputChange& change : changes.coils)
		m_coilFeedback[change.number] = uint8_t(change.value);
	// If the bounded event queue overflowed, reconcile its last delivered
	// levels with the current state so a dropped release cannot stick on DOF.
	if (!m_nativeV1 || changes.coils.size() >= MAX_PENDING_CHANGES)
		DiffInto(m_coilState, m_coilFeedback, MAX_COILS, changes.coils);
	return changes;
}

void KikiRuntime::PushChange(std::vector<OutputChange>& queue, const OutputChange& change)
{
	if (queue.size() >= MAX_PENDING_CHANGES) {
		if (!m_changeOverflowWarned) {
			m_changeOverflowWarned = true;
			LOGW("change queue overflow; the table is not draining its "
				"change queues (further overflows are not reported)"s);
		}
		return;
	}
	queue.push_back(change);
}

/* Caller holds m_stateMutex. */
void KikiRuntime::PushCoilChange(const OutputChange& change)
{
	PushChange(m_changedCoils, change);
	if (m_feedbackCoils.size() < MAX_PENDING_CHANGES)
		m_feedbackCoils.push_back(change);
	else if (!m_feedbackOverflowWarned) {
		m_feedbackOverflowWarned = true;
		LOGW("feedback coil queue overflow; intermediate events were lost, "s +
			"final levels will be synchronized on the next feedback tick");
	}
}

/* Caller holds m_frameMutex. */
void KikiRuntime::ResetFrames()
{
	m_startupWindow = {};
	m_startupBanner = StartupBanner::Hidden;
	m_nextStartupPollMs = 0;
	m_startupRawFrame.clear();
	m_displayRegions.Reset();
	std::fill(m_renderFrame.begin(), m_renderFrame.end(), 0);
	for (DmdFrameSlot& slot : m_dmdFrames) {
		std::fill(slot.luminance.begin(), slot.luminance.end(), 0.f);
		std::fill(slot.shades.begin(), slot.shades.end(), 0);
	}
	m_dmdWriteSlot = 0;
	m_dmdReadSlot = 0;
	m_frameId++;
	m_frameSequence = 0;
	for (std::vector<uint8_t>& slot : m_insertFrames)
		std::fill(slot.begin(), slot.end(), 0);
	m_insertWriteSlot = 0;
	m_insertReadSlot = 0;
	m_insertFrameId++;
	m_insertFrameSequence = 0;
}

bool KikiRuntime::QueueSwitchBatch(const std::vector<int>& ids, const std::vector<int>& closed)
{
	// The independent v1 module accepts individual settled contacts, not atomic batches.
	if (m_systemControls) return false;
	if (ids.empty() || ids.size() > KIKI_SWITCH_BATCH_MAX || ids.size() != closed.size())
		return false;
	SwitchCommand command;
	for (size_t i = 0; i < ids.size(); ++i) {
		if (ids[i] < 0 || ids[i] >= int(MAX_SWITCHES) || (closed[i] != 0 && closed[i] != 1))
			return false;
		for (size_t j = 0; j < i; ++j)
			if (ids[j] == ids[i]) return false;
		command.states.push_back({uint32_t(ids[i]), int32_t(closed[i])});
	}
	Enqueue(std::move(command));
	return true;
}

bool KikiRuntime::PumpSwitches()
{
	return PumpSwitches(NowMs(), [this](const SwitchCommand& command) {
		const auto rc = command.pause ? kiki_host_set_paused(m_session, command.closed)
            : !command.states.empty()
			? kiki_host_set_switch_batch(m_session, command.states.data(), uint32_t(command.states.size()))
			: !command.stringId.empty()
			? kiki_host_set_switch_id(m_session, command.stringId.c_str(), command.closed)
			: kiki_host_set_switch(m_session, command.manualId, command.closed);
		return rc == KIKI_HOST_BUSY || rc == KIKI_HOST_WRONG_STATE ? int32_t(KIKI_STATUS_INVALID_STATE) : rc;
	});
}

bool KikiRuntime::PumpSwitches(uint64_t currentTimeMs,
	const std::function<int32_t(const SwitchCommand&)>& applySwitch)
{
	auto& pendingCommands = m_pumpCommands;
	uint64_t releaseOrder;
	{
		std::lock_guard<std::mutex> lock(m_queueMutex);
		if (m_switchQueue.empty() && std::none_of(m_pendingReleases.begin(), m_pendingReleases.end(),
			[currentTimeMs](const SwitchCommand& release) { return release.releaseAtMs <= currentTimeMs; }))
			return false;
		pendingCommands.swap(m_switchQueue);
		// Due releases follow this batch and precede all newly queued edges.
		releaseOrder = ++m_inputOrder;
	}
	for (auto pendingRelease = m_pendingReleases.begin(); pendingRelease != m_pendingReleases.end();) {
		if (pendingRelease->releaseAtMs <= currentTimeMs) {
			SwitchCommand release = *pendingRelease;
			release.closed = 0;
			release.releaseAtMs = 0;
			release.inputOrder = releaseOrder;
			MirrorSwitch(release);
			pendingCommands.push_back(std::move(release));
			pendingRelease = m_pendingReleases.erase(pendingRelease);
		} else {
			++pendingRelease;
		}
	}
	// Consume by index. Advancing a deque's head on every single switch
	// would periodically allocate a fresh block even with depth one.
	for (size_t i = 0; i < pendingCommands.size(); ++i) {
		auto& command = pendingCommands[i];
		const int32_t status = applySwitch(command);
		if (status == KIKI_STATUS_INVALID_STATE) {
			/* Native nodes may refuse admission until earlier bus work commits.
			 * Keep this edge and the remaining batch ahead of newer producers;
			 * in particular, never lose a release or split a trough transaction.
			 * Yield to output polling so node service can relieve the pressure. */
			std::lock_guard<std::mutex> lock(m_queueMutex);
			if (m_switchQueue.empty()) {
				pendingCommands.erase(pendingCommands.begin(), pendingCommands.begin() + i);
				pendingCommands.swap(m_switchQueue);
			} else {
				for (size_t j = pendingCommands.size(); j > i; --j)
					m_switchQueue.push_front(std::move(pendingCommands[j - 1]));
				pendingCommands.clear();
			}
			return true;
		}
		if (!command.states.empty()) {
			if (status == KIKI_STATUS_OK) {
				std::lock_guard<std::mutex> lock(m_stateMutex);
				// Singles publish immediately, including while this batch waits
				// for admission. Never overwrite a newer edge on that contact.
				for (const auto& state : command.states) {
					const auto id = state.manual_id;
					if (m_mirrorOrder[id] > command.inputOrder)
						continue;
					m_switchState[id] = uint8_t(state.closed);
					m_mirrorOrder[id] = command.inputOrder;
				}
			}
			else
				LOGW(std::format("switch batch ({} inputs) rejected: {}",
					command.states.size(), std::to_string(status)));
			continue;
		}
		if (status != KIKI_STATUS_OK) {
			LOGW(std::format("switch {}{} -> {} rejected: {} (switches are addressed "
				"by the factory manual's callout numbers)",
				command.stringId, command.manualId, command.closed,
				std::to_string(status)));
			continue;
		}
		if (command.holdMs) {
			// Admission delays must not shorten a momentary switch pulse.
			command.releaseAtMs = currentTimeMs + command.holdMs;
			command.holdMs = 0;
			m_pendingReleases.push_back(std::move(command));
		}
	}
	pendingCommands.clear();
	return false;
}

void KikiRuntime::AcceptMotorEvent(uint32_t manualId, uint32_t value)
{
	if (manualId >= MAX_MOTORS)
		return;
	/* The mech position is signed; the ring carries its two's-complement
	 * pattern (see kiki_output_kind_t). */
	const int32_t position = int32_t(value);
	if (!m_motorSeen[manualId] || m_motorState[manualId] != position) {
		m_motorSeen[manualId] = true;
		m_motorState[manualId] = position;
		m_changedMotors.push_back({ int(manualId), position });
	}
}

bool KikiRuntime::PumpOutputs()
{
	kiki_host_signal events[128];
	uint32_t drained = 0;
	int32_t signalStatus, coilStatus;
	while ((signalStatus = kiki_host_read_signals(m_session, events, 128, sizeof(events[0]), &drained)) == KIKI_HOST_OK && drained) {
		std::lock_guard<std::mutex> lock(m_stateMutex);
		for (size_t i = 0; i < drained; i++) {
			const kiki_host_signal& event = events[i];
			const uint32_t cap = event.kind == KIKI_OUTPUT_LAMP ? MAX_LAMPS
				: event.kind == KIKI_OUTPUT_GI ? MAX_GI
				: event.kind == KIKI_OUTPUT_COIL ? MAX_COILS
				: event.kind == KIKI_OUTPUT_MOTOR ? MAX_MOTORS : 0;
			if (cap && event.number >= cap) {
				WarnDroppedOutput(event.kind, event.number);
				continue;
			}
			switch (event.kind) {
			case KIKI_OUTPUT_COIL:
				RecordCoilEvent(event.number, event.value, 0);
				break;
			case KIKI_OUTPUT_MOTOR:
				AcceptMotorEvent(event.number, event.value);
				break;
			default:
				break;
			}
		}
		if (drained < 128)
			break;
	}
	kiki_coil_event_t coils[64];
	for (unsigned i = 0; i < sizeof(coils) / sizeof(coils[0]); i++) {
		memset(&coils[i], 0, sizeof(coils[i]));
		coils[i].struct_size = sizeof(coils[i]);
	}
	while ((coilStatus = kiki_host_spike_coils(m_session, coils, 64, sizeof(*coils), &drained)) == KIKI_STATUS_OK && drained) {
		std::lock_guard<std::mutex> lock(m_stateMutex);
		for (size_t i = 0; i < drained; i++) {
			const kiki_coil_event_t& event = coils[i];
			if (event.manual_id >= MAX_COILS) {
				WarnDroppedOutput(KIKI_OUTPUT_COIL, event.manual_id);
				continue;
			}
			/* kiki_coil_ring.h: repeated equal pulses are separate physical
			 * impulses and must not be folded into a level compare. */
			RecordCoilEvent(event.manual_id, event.value, event.duration_ms);
		}
		if (drained < 64)
			break;
	}
	// A busy queue can still contain loader pulses. Retry before lifting
	// the startup hold, even if a separate status read would succeed.
	return signalStatus != KIKI_HOST_BUSY && coilStatus != KIKI_HOST_BUSY;
}

void KikiRuntime::PumpOutputLevels()
{
	kiki_output_levels_t levels;
	memset(&levels, 0, sizeof(levels));
	levels.struct_size = sizeof(levels);
	std::lock_guard<std::mutex> lock(m_stateMutex);
	if (kiki_host_spike_levels(m_session, m_outputLevelSeq,
	        m_lampState, MAX_LAMPS, m_giState, MAX_GI,
	        &levels, sizeof(levels)) != KIKI_STATUS_OK)
		return;
	m_outputLevelSeq = levels.sequence;
}

void KikiRuntime::ResetLaunchStartup()
{
	m_holdLaunch = m_config.systemId == "spike2" && m_config.profileId == "DUNGEONS_AND_DRAGONS_LE/1.11.0";
}

void KikiRuntime::ObserveLaunchStartup(int32_t status, const kiki_runtime_startup_status_t& snapshot)
{
	// The pump drains startup events before checking this milestone. Neither
	// the banner timeout nor a busy/unknown snapshot authorizes a launch.
	if (!m_holdLaunch) return;
	// Hosts without an observer must retain normal switch and coil delivery.
	if (status == KIKI_STATUS_NOT_IMPLEMENTED ||
	    (status == KIKI_STATUS_OK && snapshot.status == KIKI_STARTUP_UNAVAILABLE)) {
		m_holdLaunch = false;
		return;
	}
	if (status != KIKI_STATUS_OK) return;
	if (snapshot.status == KIKI_STARTUP_COMPLETE &&
	    StartupBannerForSnapshot(StartupBanner::Unknown, status, snapshot) == StartupBanner::Hidden)
		m_holdLaunch = false;
}

bool KikiRuntime::PumpStartupStatus()
{
	if (!m_config.showStartupMessages && !m_holdLaunch) return false;
	const auto now = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count());
	if (now < m_nextStartupPollMs) return false;
	m_nextStartupPollMs = now + (m_holdLaunch ? 16 : 100);
	kiki_runtime_startup_status_t snapshot{};
	snapshot.struct_size = sizeof(snapshot);
	const int32_t status = kiki_host_spike_startup_status(m_session, &snapshot, sizeof(snapshot));
	if (status == KIKI_HOST_BUSY) {
		// A script's diagnostics query holds the lane; that is no news about startup.
		m_nextStartupPollMs = now;
		return false;
	}
	ObserveLaunchStartup(status, snapshot);
	if (!m_config.showStartupMessages) return false;
	const StartupBanner next = m_startupWindow.filter(
		StartupBannerForSnapshot(m_startupBanner, status, snapshot), snapshot, now);
	const bool changed = next != m_startupBanner;
	m_startupBanner = next;
	return changed;
}

void KikiRuntime::PumpDisplay(bool bannerChanged)
{
	auto frame = HostRecord<kiki_host_frame>();
	const int32_t status = kiki_host_read_frame(m_session, 0, m_frameSequence,
		m_stagingFrame.data(), uint32_t(m_stagingFrame.size()), &frame);
	const bool freshFrame = status == KIKI_STATUS_OK && frame.sequence != m_frameSequence;
	if (!freshFrame && !bannerChanged)
		return;
	if (freshFrame) m_frameSequence = frame.sequence;
	if (Kiki::DisplayIsDotMatrix(m_displayFormat.load())) {
		if (freshFrame) PublishDmdFrame();
	}
	else {
		const uint32_t width = freshFrame ? frame.width : m_displayWidth.load();
		const uint32_t height = freshFrame ? frame.height : m_displayHeight.load();
		if (freshFrame && m_startupBanner != StartupBanner::Hidden)
			m_startupRawFrame = m_stagingFrame;
		else if (!freshFrame) {
			if (m_startupRawFrame.empty()) {
				std::lock_guard<std::mutex> lock(m_frameMutex);
				m_startupRawFrame = m_renderFrame;
			}
			m_stagingFrame = m_startupRawFrame;
		}
		DrawStartupBanner(m_stagingFrame, width, height, m_startupBanner, m_config.showStartupMessages);
		std::lock_guard<std::mutex> lock(m_frameMutex);
		m_displayRegions.Publish(1, width, height, m_stagingFrame);
		m_renderFrame.swap(m_stagingFrame);
		m_frameId++;
		if (m_startupBanner == StartupBanner::Hidden)
			m_startupRawFrame.clear();
	}
}

void KikiRuntime::PublishDmdFrame()
{
	std::lock_guard<std::mutex> lock(m_frameMutex);
	DmdFrameSlot& slot = m_dmdFrames[m_dmdWriteSlot];
	const size_t pixels = std::min(slot.shades.size(), m_stagingFrame.size());
	if (!pixels)
		return;
	for (size_t i = 0; i < pixels; i++) {
		const uint8_t shade = uint8_t(m_stagingFrame[i] & 0x0fu);
		slot.shades[i] = shade;
		slot.luminance[i] = Kiki::DmdShadeLuminance(shade);
	}
	m_dmdReadSlot = m_dmdWriteSlot;
	m_dmdWriteSlot = (m_dmdWriteSlot + 1u) % FRAME_RING_SLOTS;
	m_frameId++;
}

void KikiRuntime::PumpInsertDisplay()
{
	if (!m_insertAvailable.load()) {
        auto insert = HostRecord<kiki_host_frame>();
        if (kiki_host_get_display(m_session, 1, &insert) || insert.pixel_format != KIKI_HOST_RGB24 ||
		    insert.width == 0 || insert.height == 0)
			return;
		m_insertWidth = insert.width;
		m_insertHeight = insert.height;
		{
			std::lock_guard<std::mutex> lock(m_frameMutex);
			for (std::vector<uint8_t>& slot : m_insertFrames)
				slot.assign(size_t(insert.width) * insert.height * 3u, 0);
			m_insertWriteSlot = 0;
			m_insertReadSlot = 0;
			m_insertFrameId++;
		}
		m_insertFrameSequence = 0;
		m_insertAvailable = true;
		if (m_host.onInsertDisplay)
			m_host.onInsertDisplay();
		LOGI(std::format("Kiki second display available: {}x{}", insert.width, insert.height));
	}
	std::vector<uint8_t>& target = m_insertFrames[m_insertWriteSlot];
	if (target.empty())
		return;
    auto frame = HostRecord<kiki_host_frame>();
    const int32_t status = kiki_host_read_frame(m_session, 1, m_insertFrameSequence,
        target.data(), uint32_t(target.size()), &frame);
	if (status != KIKI_STATUS_OK || frame.sequence == m_insertFrameSequence)
		return;
	m_insertFrameSequence = frame.sequence;
	std::lock_guard<std::mutex> lock(m_frameMutex);
	m_displayRegions.Publish(3, frame.width, frame.height, target);
	m_insertReadSlot = m_insertWriteSlot;
	m_insertWriteSlot = (m_insertWriteSlot + 1u) % FRAME_RING_SLOTS;
	m_insertFrameId++;
}

/* Feed VPX like a DAC would: exactly the frames the wall clock calls for,
 * read from the runtime's ring at that moment. The ring keeps the machine's
 * own lead, which kiki's pacer reads back to hold the machine one lead
 * ahead of real time; draining the ring on sight would hide that backlog and
 * count every short read as an underrun, and the pacer would answer by letting
 * the machine run ahead without bound. A shortfall here is padded with silence. */
void KikiRuntime::PumpAudio()
{
	if (!m_host.onAudio)
		return;
	const uint64_t nowUs = uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count());
	const uint64_t lead = m_audioRate / (m_audioLowLatency ? 50u : 8u);
	if (!m_audioEpochUs) {
		if (m_audioLowLatency) {
			kiki_audio_stats_t stats{};
			stats.struct_size = sizeof(stats);
			if (kiki_host_spike_audio_stats(m_session, &stats, sizeof(stats)) != KIKI_STATUS_OK ||
				stats.queued_frames < lead)
				return; // Prime from real PCM; boot silence is not an underrun.
		}
		m_audioEpochUs = nowUs;
	}
	uint64_t targetFrames = (nowUs - m_audioEpochUs) * m_audioRate / 1000000ull + lead;
	if (targetFrames > m_audioSent + m_audioRate) {
		/* More than a second behind (host paused or stalled): resync rather
		 * than flooding the stream with catch-up frames. */
		m_audioEpochUs = nowUs - m_audioSent * 1000000ull / m_audioRate;
		targetFrames = m_audioSent + lead;
	}
	int16_t chunk[AUDIO_CHUNK_FRAMES * 2];
	while (m_audioSent < targetFrames) {
		const size_t want = size_t(std::min<uint64_t>(AUDIO_CHUNK_FRAMES, targetFrames - m_audioSent));
		auto info = HostRecord<kiki_host_audio>();
        const size_t have = !kiki_host_read_audio(m_session, chunk, uint32_t(want * m_audioChannels * sizeof(int16_t)), &info)
            && info.channels == m_audioChannels && info.format == KIKI_HOST_S16_LE ? info.frames : 0;
		if (m_audioLowLatency)
			m_audioContinuity.Fill(chunk, have, want, m_audioChannels);
		AudioChunk* payload = new AudioChunk;
		payload->sampleRate = m_audioRate;
		payload->channels = m_audioChannels;
		payload->generation = m_audioGeneration.load();
		payload->samples.assign(want * m_audioChannels * sizeof(int16_t), 0);
		const size_t copyFrames = m_audioLowLatency ? want : have;
		if (copyFrames)
			memcpy(payload->samples.data(), chunk, copyFrames * m_audioChannels * sizeof(int16_t));
		m_host.onAudio(payload);
		m_audioSent += want;
	}
}

std::vector<SwitchCommand> KikiRuntime::AbsorbPreRestartSwitches()
{
	// One boundary with numeric/string producers and queued batches. Hold no
	// input locks while loading/starting the guest or waiting for its thread.
	std::scoped_lock lock(m_stateMutex, m_queueMutex);
	std::deque<SwitchCommand> preRestart;
	preRestart.swap(m_switchQueue);
	// A missing mirror is different from a switch explicitly held open.
	// Drop a canceled pulse entirely so it cannot release a resting contact.
	auto fold = [this](const SwitchCommand& command, bool cancel) {
		if (!command.stringId.empty()) {
			if (cancel)
				m_stringSwitchState.erase(command.stringId);
			else
				m_stringSwitchState[command.stringId] = uint8_t(command.closed != 0);
		} else if (command.manualId < MAX_SWITCHES) {
			m_switchState[command.manualId] = uint8_t(!cancel && command.closed != 0);
			m_mirrorOrder[command.manualId] = cancel ? 0 : command.inputOrder;
		}
	};
	for (const SwitchCommand& pending : m_pendingReleases)
		fold(pending, true);
	m_pendingReleases.clear();
	std::optional<SwitchCommand> pendingPause;
    for (const SwitchCommand& command : preRestart) {
        if (command.pause) { pendingPause = command; continue; }
		if (!command.states.empty()) {
			for (const auto& state : command.states) {
				if (state.manual_id >= MAX_SWITCHES)
					continue;
				m_switchState[state.manual_id] = uint8_t(state.closed != 0);
				m_mirrorOrder[state.manual_id] = command.inputOrder;
			}
		} else {
			fold(command, command.holdMs != 0);
		}
	}
	// Freeze both levels before reload. Later inputs follow this snapshot.
	std::vector<SwitchCommand> replay;
	for (uint32_t id = 0; id < MAX_SWITCHES; ++id) {
		if (!m_switchState[id] && !m_mirrorOrder[id])
			continue;
		SwitchCommand command;
		command.manualId = id;
		command.closed = m_switchState[id];
		command.inputOrder = m_mirrorOrder[id];
		replay.push_back(std::move(command));
	}
	for (const auto& [id, closed] : m_stringSwitchState) {
		SwitchCommand command;
		command.stringId = id;
		command.closed = closed;
		replay.push_back(std::move(command));
	}
	if (pendingPause) replay.push_back(*pendingPause);
	return replay;
}

void KikiRuntime::ResetOutputsForRestart()
{
	std::lock_guard<std::mutex> lock(m_stateMutex);
	ResetCoilEvents();
	ResetLaunchStartup();
	bool pendingOff[MAX_COILS] = {};
	for (const OutputChange& change : m_changedCoils)
		if (change.number >= 0 && change.number < int(MAX_COILS) && change.value == 0)
			pendingOff[change.number] = true;
	m_changedCoils.clear();
	m_feedbackCoils.clear();
	m_changeOverflowWarned = false;
	m_feedbackOverflowWarned = false;
	m_outputDropWarned = false;
	for (uint32_t id = 0; id < MAX_COILS; ++id) {
		const bool active = m_coilState[id] != 0 || m_coilReported[id];
		m_coilState[id] = 0;
		m_coilReported[id] = false;
		if (active)
			PushCoilChange({ int(id), 0 });
		else if (pendingOff[id])
			PushChange(m_changedCoils, { int(id), 0 });
	}
	m_changedMotors.clear();
	m_systemServos.clear();
	memset(m_motorState, 0, sizeof(m_motorState));
	memset(m_motorSeen, 0, sizeof(m_motorSeen));
	memset(m_lampState, 0, sizeof(m_lampState));
	if (m_nativeV1)
		m_scriptLampBlocks = m_feedbackLampBlocks = UINT32_MAX >> (32 - MAX_SYSTEM_LAMPS / 64);
	memset(m_giState, 0, sizeof(m_giState));
	m_outputLevelSeq = 0;
}

void KikiRuntime::EnqueueSwitchLevelsForRestart(std::vector<SwitchCommand> replay)
{
	if (replay.empty())
		return;
	std::lock_guard<std::mutex> lock(m_queueMutex);
	for (auto it = replay.rbegin(); it != replay.rend(); ++it)
		m_switchQueue.push_front(std::move(*it));
	m_queueCv.notify_one();
}

/* Bring the machine back after it asked to restart.
 *
 * The runtime can rebuild the guest on its own, but it cannot put back what
 * this side owns. VPX reports a switch only when it changes, so a fresh guest
 * would never learn that the balls are in the trough or the coin door is open,
 * and it would sit in the service menu ignoring input. The frame state has the
 * same problem from the other direction: the new guest has drawn nothing yet
 * and its LCD insert has to be rediscovered during boot, so anything left over
 * from the previous session would be shown forever. */
bool KikiRuntime::RestartGuest()
{
	/* A restart needs every lane free; a script's query must not end the game,
	 * so a busy lane is waited for. Stop() may already be waiting for this
	 * thread: never boot a guest then. */
	return RestartGuest([this] {
		// Checked before every attempt, so none starts after the limit.
		const uint64_t deadline = NowMs() + MAX_BUSY_RESTART_MS;
		const auto wanted = [this, deadline] { return m_pumpRunning.load() && NowMs() <= deadline; };
		for (;;) {
			const int32_t status = RetryBusy([this] { return kiki_host_spike_reload(m_session); }, wanted);
			if (status != KIKI_HOST_BUSY || !wanted())
				return status;
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	});
}

bool KikiRuntime::RestartGuest(const std::function<int32_t()>& reloadGuest)
{
	auto replay = AbsorbPreRestartSwitches();
	ResetOutputsForRestart();
	{
		// The guest that owned these contacts is gone; the new one reports its own.
		std::lock_guard<std::mutex> lock(m_contactMutex);
		for (auto& entry : m_namedContacts)
			entry.second = { true, false };
	}
	const int32_t status = reloadGuest();
	if (status != KIKI_STATUS_OK) {
		if (!m_pumpRunning)
			return false;
		const auto detail = HostFailure(m_session, status);
		LOGE(std::format("Kiki runtime could not restart the machine: {} ({})",
			std::to_string(status), detail));
		return false;
	}
	{
		std::lock_guard<std::mutex> lock(m_frameMutex);
		ResetFrames();
	}
	m_insertAvailable = false;
	m_audioEpochUs = 0;
	m_audioSent = 0;
	m_audioContinuity.Reset();
	m_audioGeneration++;
	EnqueueSwitchLevelsForRestart(std::move(replay));
	LOGI("Kiki machine restarted at its own request"s);
	return true;
}

void KikiRuntime::PumpMain()
{
	bool runtimeFailed = false;
	uint64_t busySinceMs = 0;
	while (m_pumpRunning) {
		auto transport = HostRecord<kiki_host_status>();
		const auto observed = kiki_host_get_status(m_session, &transport);
		/* BUSY means another thread is in a status query (a script's
		 * diagnostics), not that the machine changed: carry on with the last
		 * observation instead of stalling input and audio. */
		uint32_t state = 0;
		if (observed == KIKI_HOST_BUSY) {
			const uint64_t now = NowMs();
			if (!busySinceMs)
				busySinceMs = now;
			if (now - busySinceMs > MAX_BUSY_STATUS_MS) {
				// Running() keeps the last state; only the work waits for news.
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
				continue;
			}
			state = m_hostState.load();
		} else {
			busySinceMs = 0;
			if (observed == KIKI_HOST_OK)
				state = transport.state;
		}
		if (state != KIKI_HOST_RUNNING) {
			if (state == KIKI_HOST_FAULTED) {
				m_hostState = state;
				LOGE("Kiki runtime failed: "s + HostFailure(m_session, transport.native_code));
				runtimeFailed = true;
				break;
			}
			/* STOPPED while the pump is still running means the machine ended
			 * its own session and wants to come back -- a service-menu factory
			 * reset finishes exactly that way, as a real machine reboots
			 * afterwards. Stop() clears m_pumpRunning before it stops the
			 * runtime, so a host-driven shutdown never reaches here. */
			if (state == KIKI_HOST_STOPPED) {
				/* The machine is coming back, so the table keeps seeing it run;
				 * STOPPED itself is never published. */
				m_hostState = KIKI_HOST_STARTING;
				if (!RestartGuest()) {
					if (!m_pumpRunning)
						break;
					m_hostState = KIKI_HOST_FAULTED;
					runtimeFailed = true;
					break;
				}
				continue;
			}
			m_hostState = state;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			continue;
		}
		m_hostState = KIKI_HOST_RUNNING;
		const bool switchAdmissionBlocked = PumpSwitches();
		const bool outputsDrained = PumpOutputs();
		PumpOutputLevels();
		const bool bannerChanged = (!m_holdLaunch || outputsDrained) && PumpStartupStatus();
		PumpDisplay(bannerChanged);
		/* Pumped on its own clock, not the main display's: the insert must be
		 * discovered and keep updating even while the main panel is idle. */
		PumpInsertDisplay();
		PumpAudio();
		PumpNamedContacts();
		std::unique_lock<std::mutex> lock(m_queueMutex);
		if (switchAdmissionBlocked || m_switchQueue.empty())
			m_queueCv.wait_for(lock, std::chrono::milliseconds(4));
	}
	// A fault seen while Stop() was already ending the session is not news.
	const bool stopping = !m_pumpRunning.exchange(false);
	if (runtimeFailed && !stopping && m_host.onFailure)
		m_host.onFailure();
}

} // namespace Kiki
