// license:GPLv3+
//
// KikiPlugin — VPX 10.9 adapter for the dynamically loaded Kiki runtime.
// The game runs inside VPX's address space and publishes its state on the VPX
// message bus via the generic Controller contract (CTLPI), so downstream
// consumers (PUP, B2S, DOF, score/backglass renderers) work unmodified.
//
// This file is the glue: settings, the controller identity, the CTLPI
// providers, and the plugin lifecycle. The machine itself lives in
// KikiRuntime and the table's script object in KikiController.

#include "plugins/MsgPlugin.h"
#include "plugins/PluginStrings.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/LoggingPlugin.h"
#include "plugins/ScriptablePlugin.h"
#include "plugins/VPXPlugin.h"

#include <kiki/kiki_runtime.h>

#include "KikiCommon.h"
#include "KikiB2SBridge.h"
#include "KikiDebug.h"
#include "KikiRunDirectory.h"
#include "KikiDiagnosticIdentity.h"
#include "KikiController.h"
#include "KikiDisplaySource.h"
#include "KikiPlugin.h"
#include "KikiRuntime.h"
#include "KikiSetup.h"
#include "KikiRomEdition.h"
#include <kiki/kiki_rom_profiles.h>
#include <kiki/kiki_save_paths.h>
#include "game_library/GameInstallation.h"
#include "KikiTopper.h"
#include "KikiVersion.h"
#include "KikiScoreEligibility.h"
#include "KikiSettingsUI.h"
#include "KikiHost.h"
#include "KikiJson.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <climits>
#include <dlfcn.h>
#endif

namespace Kiki {

LPI_IMPLEMENT_CPP

namespace {

using namespace PinballPlugin::Controller;

#ifdef _WIN32
bool SupportedWindowsHost()
{
	// Read the running player's VERSIONINFO before using its preview plugin ABI.
	const HRSRC resource = FindResource(nullptr, MAKEINTRESOURCE(VS_VERSION_INFO), RT_VERSION);
	const HGLOBAL loaded = resource ? LoadResource(nullptr, resource) : nullptr;
	const void* data = loaded ? LockResource(loaded) : nullptr;
	VS_FIXEDFILEINFO* info = nullptr;
	UINT size = 0;
	return data && VerQueryValueW(data, L"\\", reinterpret_cast<void**>(&info), &size)
		&& size >= sizeof(*info) && info->dwSignature == VS_FFI_SIGNATURE
		&& HIWORD(info->dwProductVersionMS) == 10 && LOWORD(info->dwProductVersionMS) == 9;
}
#endif

constexpr char KIKI_GAME_ID_PREFIX[] = "kiki::";
constexpr uint32_t DISPLAY_RES_ID = 1;
/* A machine can carry a second, small LCD insert of its own. It is published
 * as its own display source so a table can point a DISPLAY-mode flasher at it
 * with ctrl://kiki/display?id=3, independently of the main display. */
constexpr uint32_t INSERT_DISPLAY_RES_ID = 3;
constexpr uint32_t SWITCH_STATE_RES_ID = 16;
constexpr uint32_t LAMP_STATE_RES_ID = 17;
constexpr uint32_t GI_STATE_RES_ID = 18;
constexpr uint32_t COIL_STATE_RES_ID = 19;
constexpr uint32_t AUDIO_RES_ID = 4;
constexpr uint32_t AUDIO_STREAM_RES_ID = 5;

const MsgPluginAPI* msgApi = nullptr;
VPXPluginAPI* vpxApi = nullptr;
ScriptablePluginAPI* scriptApi = nullptr;
uint32_t endpointId = 0;

unsigned int getVpxApiMsgId = 0;
unsigned int getScriptApiMsgId = 0;
unsigned int onAudioUpdateMsgId = 0;
unsigned int onVpxGameStartMsgId = 0;
unsigned int onVpxGameEndMsgId = 0;
unsigned int onIcKeyMsgId = 0;
unsigned int onIcFrameMsgId = 0, onIcPhysicsMsgId = 0;
bool icPhysicsAdvanced = false;
unsigned int onB2SStateChangeMsgId = 0;
std::unique_ptr<CtrlItemProvider<ControllerDef>> controllerProvider;
std::unique_ptr<CtrlItemProvider<StateSrcId>> stateProvider;
std::unique_ptr<CtrlItemProvider<DisplaySrcId>> displayProvider;
std::unique_ptr<CtrlItemProvider<AudioSrcId>> audioProvider;
std::unique_ptr<B2SBridge> b2sBridge;
std::mutex controllerIdentityMutex;
std::string controllerInstallationId;
std::string controllerGameName;
std::string controllerProfileId;
char effectiveControllerGameId[128] = "kiki";

KikiRuntime runtime;
SettingsUI settingsUI;
std::atomic<bool> gameAnnounced { false };
PreparedStartupNotice preparedNotice;

bool feedbackActive = false;
bool insertDisplayAnnounced = false;
/* A native system publishes its main display size with its first frame, so
 * the main source may be announced after the game itself. Announcing it at
 * 0x0 left ScoreView/Nixie with nothing to lay out. */
bool mainDisplayAnnounced = false;
bool scriptContributed = false;

MSGPI_STRING_VAL_SETTING(imagesPathProp, "ImagesPath", "Images root",
   "Override the default table folders kiki/images and pinmame/roms", true, "", 1024);
MSGPI_STRING_VAL_SETTING(statesPathProp, "StatesPath", "States root",
   "Save folder for game revisions. Blank uses your shared Kiki saves.", true, "", 1024);
MSGPI_STRING_VAL_SETTING(nodeLcdBankPathProp, "NodeLcdBankPath", "Node LCD frame bank",
   "Numbered PPM directory, absolute or relative to the table; empty = no explicit bank", true, "", 4096);
MSGPI_STRING_VAL_SETTING(playerUuidProp, "PlayerUuid", "IC player UUID",
   "Canonical Insider Connected player UUID used by new runtime sessions", true, "", 40);
MSGPI_BOOL_VAL_SETTING(controlProp, "Control", "Enable debug control server",
   "Gadget uses this to attach to a running table for live diagnostics and controls. Off by default.", true, false);
MSGPI_STRING_VAL_SETTING(controlPortProp, "ControlPort", "Debug control port",
   "TCP port for the debug control server (used when Control is on)", true, "47800", 16);
MSGPI_STRING_VAL_SETTING(controlBindAddressProp, "ControlBindAddress",
   "Control bind address",
   "Defaults to this computer. Use 0.0.0.0 only on a trusted development network.", true,
   "127.0.0.1", 16);
MSGPI_BOOL_VAL_SETTING(debugProp, "Debug", "Debug Logs",
   "Enable debug run logs", true, false);
MSGPI_BOOL_VAL_SETTING(pauseWithVpxProp, "PauseWithVPX", "Pause with VPX",
   "Freeze the Spike 2 game when the table requests a pause. Changes apply on the next pause.", true, true);
MSGPI_BOOL_VAL_SETTING(showStartupMessagesProp, "ShowStartupMessages", "Show startup messages",
   "Show initialization messages while the game starts; changes apply on the next start", true, true);
MSGPI_STRING_VAL_SETTING(debugPathProp, "DebugPath", "Debug Path",
   "Folder where debug run logs are stored (defaults to <prefs>/kiki)", true, "", 1024);
MSGPI_BOOL_VAL_SETTING(icLoginKeyProp, "IcPairedLoginKey", "Player Login on Add Credit 2",
   "Replace Add Credit 2 with login for the default local player or Kiki IC owner.",
   true, false);
#ifdef KIKI_IC_MODE
MSGPI_BOOL_VAL_SETTING(icInviteKeyProp, "IcInviteKey", "Hold Add Credit 2 to invite",
   "Hold for one second and release to invite guests. Tap to log in.",
   true, false);
std::chrono::steady_clock::time_point loginPressed {};
#endif
MSGPI_BOOL_VAL_SETTING(icOnlineProp, "IcOnline",
   "Enable player login",
   "Restart the table after turning the card reader on or off.",
   true, false);
MSGPI_BOOL_VAL_SETTING(fastFlippersProp, "FastFlippers", "Fast flippers",
   "Immediate player flippers on opted-in tables with a supported runtime rule; otherwise use normal game outputs", true, false);
MSGPI_INT_VAL_SETTING(coilMinPulseProp, "CoilMinPulseMs", "Shortest coil pulse (ms)",
   "A coil energized for less than this is treated as the boot-time node self-test and not reported (0 reports everything)", true, 0, 1000, 30);
// UI edits and script polling may run on different host threads.
std::atomic<int> projectionBrightness { 100 };
int MSGPIAPI GetProjectionBrightness() { return projectionBrightness.load(); }
void MSGPIAPI SetProjectionBrightness(int value)
{
	projectionBrightness.store(std::clamp(value, 0, 500));
}
MSGPI_INT_SETTING(projectionBrightnessProp, "ProjectionBrightness", "Projection brightness (%)",
   "Live projected-light gain for tables that support it: 100 uses the table's authored brightness; 0 turns the light off without hiding its receiving surfaces",
   true, 0, 500, 100, &GetProjectionBrightness, &SetProjectionBrightness);

std::atomic<bool> secondScreenPreview { false };
int MSGPIAPI GetSecondScreenPreview() { return secondScreenPreview.load() ? 1 : 0; }
void MSGPIAPI SetSecondScreenPreview(int value) { secondScreenPreview.store(value != 0); }
MSGPI_BOOL_SETTING(secondScreenPreviewProp, "SecondScreenPreview", "Show second screen",
   "Show the full secondary display alongside the table on supporting tables; independent of debug logging and projection brightness",
   true, false, &GetSecondScreenPreview, &SetSecondScreenPreview);

std::atomic<int> secondScreenXPercent { 1 };
std::atomic<int> secondScreenYPercent { 58 };
int MSGPIAPI GetSecondScreenXPercent() { return secondScreenXPercent.load(); }
int MSGPIAPI GetSecondScreenYPercent() { return secondScreenYPercent.load(); }
void MSGPIAPI SetSecondScreenXPercent(int value) { secondScreenXPercent.store(std::clamp(value, 0, 100)); }
void MSGPIAPI SetSecondScreenYPercent(int value) { secondScreenYPercent.store(std::clamp(value, 0, 100)); }
MSGPI_INT_SETTING(secondScreenXProp, "SecondScreenX", "Second screen horizontal position (%)",
   "Move the preview live: 0 is the left edge, 100 is the right edge; supporting tables keep the full preview on screen",
   true, 0, 100, 1, &GetSecondScreenXPercent, &SetSecondScreenXPercent);
MSGPI_INT_SETTING(secondScreenYProp, "SecondScreenY", "Second screen vertical position (%)",
   "Move the preview live: 0 is the top edge, 100 is the bottom edge; supporting tables keep the full preview on screen",
   true, 0, 100, 58, &GetSecondScreenYPercent, &SetSecondScreenYPercent);

std::atomic<int> secondScreenSize { 1 };
int MSGPIAPI GetSecondScreenSize() { return secondScreenSize.load(); }
void MSGPIAPI SetSecondScreenSize(int value) { secondScreenSize.store(std::clamp(value, 0, 2)); }
const char* secondScreenSizes[] = { "Small", "Medium", "Large" };
MSGPI_ENUM_SETTING(secondScreenSizeProp, "SecondScreenSize", "Second screen size",
   "Resize the separate display while preserving its aspect ratio and keeping it on screen",
   true, 0, 3, secondScreenSizes, 1, &GetSecondScreenSize, &SetSecondScreenSize);

void RefreshControllerGameIdLocked()
{
	const std::string selected = ResolveControllerGameId(
		controllerInstallationId, controllerGameName, controllerProfileId);
	snprintf(effectiveControllerGameId, sizeof(effectiveControllerGameId),
		"%s%s", KIKI_GAME_ID_PREFIX, selected.c_str());
}

void SetControllerInstallationId(const std::string& installationId)
{
	std::lock_guard<std::mutex> lock(controllerIdentityMutex);
	controllerInstallationId = installationId;
	RefreshControllerGameIdLocked();
}

void RefreshControllerGameId()
{
	std::lock_guard<std::mutex> lock(controllerIdentityMutex);
	RefreshControllerGameIdLocked();
}

bool ResolveAssetPaths(KikiRuntimeConfig& config, const std::string& gameName,
	std::optional<ResolvedProfile>& resolved, std::string* error)
{
	std::filesystem::path tableDir, tableFile;
	if (vpxApi) {
		VPXTableInfo info;
		memset(&info, 0, sizeof(info));
		vpxApi->GetTableInfo(&info);
		if (info.path && info.path[0]) {
			try {
				tableFile = PluginStrings::PathFromNative(info.path);
				tableDir = tableFile.parent_path();
			} catch (const std::exception&) {
				if (error)
					*error = "Kiki cannot represent the active table path";
				return false;
			}
		}
	}
	AssetPathSettings settings;
	settings.imagesRoot = imagesPathProp_Val;
	settings.statesRoot = statesPathProp_Val;
	const bool spike2 = !resolved || std::string_view(resolved->get().system_id) == "spike2";
	std::string installed;
	auto edition = SelectedRomEdition(tableFile, config.profileId, spike2, &installed);
	const bool infer = !resolved;
	if (infer) {
		if (edition.empty()) {
			const auto slash = config.profileId.find('/');
			const bool byProfile = slash != std::string::npos;
			const auto& stem = byProfile || config.profileId.empty() ? gameName : config.profileId;
			edition = FindSpike2Set(tableDir, settings.imagesRoot, stem, byProfile ? config.profileId : "");
		}
		if (edition.empty() || !(resolved = ResolvedProfile::ForRom(edition, config.profileId))) {
			if (error) *error = "Kiki could not identify a game in the selected images folder";
			return false;
		}
	}
	const auto& profile = resolved->get();
	auto inventory = HostRecord<kiki_host_inventory>();
	if (kiki_host_get_inventory(profile.index, &inventory)) {
		if (error) *error = "Kiki machine inventory unavailable";
		return false;
	}

	// Keep a table's installation identity when a nearby profile runs its ROM.
	std::string installation;
	auto saveProfile = installed.empty() ? config.profileId : installed;
	if (!kiki::game_library::installationIdFromProfileId(saveProfile.c_str(), &installation, nullptr)) {
		saveProfile = profile.profile_id;
		// A manual execution override does not change the original save ID.
		const kiki::spike2::RomAssociation association(PathFromUtf8(edition.c_str()));
		if (!association.selected.empty() && !association.detected.empty() &&
		    CompiledProfile(association.detected, "spike2"))
			saveProfile = association.detected;
		const auto version = kiki::spike2::versionHint(kiki::spike2::baseName(edition));
		if (!version.empty())
			saveProfile = saveProfile.substr(0, saveProfile.find('/') + 1) + version;
	}
	settings.profileId = saveProfile.c_str();
	if (!edition.empty())
		settings.game = settings.sysroot = edition.c_str();
	kiki_machine_profile_info_t info{};
	info.struct_size = sizeof(info);
	info.profile_id_utf8 = profile.profile_id;
	info.game_version_utf8 = profile.game_version;
	info.game_dir_name_utf8 = inventory.directory;
	if (spike2) info.platform = KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF;
	settings.profileInfo = &info;
	settings.gameFormats = profile.formats;
	AssetPaths paths;
	if (!ResolveKikiAssetPaths(tableDir, settings, &paths, error))
		return false;
	if (!ResolveNodeLcdBankPath(tableDir, nodeLcdBankPathProp_Val,
	        &config.nodeLcdBankPath, error))
		return false;
	if (!infer && spike2 && paths.game == paths.sysroot) {
		auto selected = ResolvedProfile::ForRom(paths.game, config.profileId);
		if (selected) resolved = selected;
	}
	config.systemId = resolved->get().system_id;
	config.profileId = resolved->get().profile_id;
	config.gamePath = paths.game;
	config.sysrootPath = paths.sysroot;
	const auto state = PathFromUtf8(paths.state.c_str());
	if (state.parent_path() == kiki::saves::root()) {
		kiki::saves::importTable(tableDir, state);
		kiki::saves::carryForward(state);
	}
	config.statePath = paths.state;
	config.installationId = paths.installationId;
	SetControllerInstallationId(paths.installationId);
	return true;
}

std::string DebugRunDir(const KikiRuntimeConfig& config)
{
	if (!vpxApi)
		return {};
	VPXInfo info;
	memset(&info, 0, sizeof(info));
	vpxApi->GetVpxInfo(&info);
	std::filesystem::path base;
	try {
		if (debugPathProp_Val[0])
			base = PathFromUtf8(debugPathProp_Val);
		if (info.prefPath && info.prefPath[0]) {
			const std::filesystem::path pref = PluginStrings::PathFromNative(info.prefPath);
			if (base.empty())
				base = pref / "kiki";
			else if (base.is_relative())
				base = pref / base;
		}
	} catch (const std::exception&) {
		LOGW("Invalid DebugPath or preferences path; run logs are disabled"s);
		return {};
	}
	if (base.empty()) {
		LOGW("DebugPath is not set and no preferences path is available; run logs are disabled"s);
		return {};
	}
	std::error_code ec;
	const std::filesystem::path runDir = CreateRunDirectory(base, config.profileId, ec);
	const std::u8string utf8 = runDir.u8string();
	std::string value(reinterpret_cast<const char*>(utf8.data()), utf8.size());
	if (ec) {
		LOGW(std::format("Failed to create run log folder '{}': {}", value, ec.message()));
		return {};
	}
	std::ofstream metadata(runDir / "host-session.txt", std::ios::binary);
	metadata << "format=1\nhost=vpx\nprofile=" << config.profileId
		<< "\nplugin_git=" << KIKI_PLUGIN_SHA
		<< "\nplugin_version=" << KIKI_PLUGIN_VERSION
		<< "\ndebug=" << debugProp_Val
		<< "\nbuild=" << KIKI_HOST_BUILD_ID
		<< "\ngame=" << config.gamePath << "\nstate=" << config.statePath
		<< "\nsysroot=" << config.sysrootPath
		<< "\nnode_lcd_bank=" << config.nodeLcdBankPath << '\n';
	metadata << "started_at_ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::system_clock::now().time_since_epoch()).count() << '\n';
#ifdef _WIN32
	metadata << "pid=" << GetCurrentProcessId() << '\n';
#endif
	WriteDiagnosticModuleIdentity(metadata, "host", nullptr, debugProp_Val);
	WriteDiagnosticModuleIdentity(metadata, "plugin", reinterpret_cast<const void*>(&DebugRunDir), debugProp_Val);
	WriteDiagnosticModuleIdentity(metadata, "runtime", reinterpret_cast<const void*>(kiki_host_get_identity), debugProp_Val);
	VPXTableInfo table{};
	vpxApi->GetTableInfo(&table);
	if (table.path && table.path[0]) {
		auto path = PathFromUtf8(table.path);
		WriteDiagnosticFileIdentity(metadata, "table", path, debugProp_Val);
		for (const char* extension : { ".ini", ".scv", ".nix", ".directb2s", ".b2spro" }) {
			path.replace_extension(extension);
			WriteDiagnosticFileIdentity(metadata, extension + 1, path, debugProp_Val);
		}
	}
	metadata.close();
	if (!metadata) LOGW("Could not finish diagnostic host identity"s);
	LOGI("Writing run logs to " + value);
	return value;
}

bool BuildRuntimeConfig(KikiRuntimeConfig& config, std::optional<ResolvedProfile>& resolved, std::string* error)
{
	std::string gameName;
	{
		std::lock_guard<std::mutex> lock(controllerIdentityMutex);
		config.profileId = controllerProfileId;
		gameName = controllerGameName;
	}
	config.showStartupMessages = showStartupMessagesProp_Val;
	if (controlProp_Val) {
		config.controlPort = static_cast<uint16_t>(atoi(controlPortProp_Val));
		config.controlBindAddress = controlBindAddressProp_Val;
	}
	if (!CompatibleHost()) {
		if (error) *error = "Kiki host build mismatch";
		return false;
	}
	resolved = ResolvedProfile::Find(config.profileId);
	const bool scoreEligible = ScoreEligibleLaunch();
	if (resolved && UsesPreparedGame(resolved->get())) {
		const auto* profile = &resolved->get();
		config.systemId = profile->system_id;
        VPXTableInfo info{};
        if (vpxApi) vpxApi->GetTableInfo(&info);
        try {
            const auto table = info.path ? PluginStrings::PathFromNative(info.path) : std::filesystem::path{};
            if (!SelectPreparedGame(*profile, table, imagesPathProp_Val,
                                    statesPathProp_Val, config, error))
                return false;
            SetControllerInstallationId(config.installationId);
            return true;
        } catch (const std::exception& e) {
            if (error) *error = e.what();
            return false;
        }
    }
	try {
		if (!ResolveAssetPaths(config, gameName, resolved, error)) return false;
	} catch (const std::exception& e) {
		if (error) *error = e.what();
		return false;
	}
	config.playerUuid = playerUuidProp_Val;
	config.runDir = DebugRunDir(config);
	if (!ConfigureNodebusCapture(debugProp_Val)) {
		if (error) *error = "Unable to configure Nodebus command capture";
		return false;
	}
	kiki_host_spike_set_log(debugProp_Val ? 1 : 0);
	if (controlProp_Val) {
		config.controlPort = static_cast<uint16_t>(atoi(controlPortProp_Val));
		config.controlBindAddress = controlBindAddressProp_Val;
	}
	config.icOnline = icOnlineProp_Val != 0;
	config.recordScores = scoreEligible;
	config.coilMinPulseMs = coilMinPulseProp_Val;
	return true;
}

AudioQueue realtimeAudio;

void MSGPIAPI OnAudioBroadcast(void* userData)
{
	auto payload = userData ? std::unique_ptr<AudioChunk>(static_cast<AudioChunk*>(userData)) : realtimeAudio.Take();
	if (!payload || !gameAnnounced || payload->generation != runtime.AudioGeneration())
		return;
	if (msgApi && !payload->samples.empty() && payload->sampleRate) {
		AudioUpdateMsg msg = {};
		msg.sourceId = { { endpointId, AUDIO_RES_ID } };
		msg.streamId = { { endpointId, AUDIO_STREAM_RES_ID } };
		msg.channelFormat = payload->channels >= 2 ? CTLPI_AUDIO_FORMAT_CHANNEL_STEREO
		                                           : CTLPI_AUDIO_FORMAT_CHANNEL_MONO;
		msg.sampleFormat = payload->floatSamples ? CTLPI_AUDIO_FORMAT_SAMPLE_FLOAT : CTLPI_AUDIO_FORMAT_SAMPLE_INT16;
		msg.sampleRate = payload->sampleRate;
		msg.volume = 1.f;
		msg.bufferSize = static_cast<unsigned int>(payload->samples.size());
		msg.buffer = payload->samples.data();
		msgApi->BroadcastMsg(endpointId, onAudioUpdateMsgId, &msg);
	}
}

struct B2SPluginEvent {
	uint8_t type;
	int32_t index;
	int32_t value;
};

void BroadcastFeedback(char type, const std::vector<OutputChange>& changes)
{
	for (const OutputChange& change : changes)
		BroadcastFeedbackEvent(type, change.number, change.value);
}

void MSGPIAPI OnFeedbackTick(void*)
{
	if (!feedbackActive || !msgApi)
		return;
	const FeedbackChanges changes = runtime.DrainFeedbackChanges();
	BroadcastFeedback('W', changes.switches);
	BroadcastFeedback('S', changes.coils);
	BroadcastFeedback('L', changes.lamps);
	BroadcastFeedback('G', changes.gi);
	msgApi->RunOnMainThread(endpointId, 1. / 60., OnFeedbackTick, nullptr);
}

DisplaySrcId InsertDisplaySrc();
DisplaySrcId MainDisplaySrc();
void AnnounceDisplayRegions(uint32_t source);

/* The provider list survives a guest self-restart, so an insert display
 * rediscovered during the reboot must not be advertised a second time. */
void MSGPIAPI OnInsertDisplayAppeared(void*)
{
	if (gameAnnounced && displayProvider && runtime.InsertDisplayAvailable() &&
	    !insertDisplayAnnounced) {
		insertDisplayAnnounced = true;
		displayProvider->AddItem(InsertDisplaySrc());
		AnnounceDisplayRegions(INSERT_DISPLAY_RES_ID);
	}
}

void MSGPIAPI OnMainDisplayAppeared(void*)
{
	if (gameAnnounced && displayProvider && !mainDisplayAnnounced &&
	    runtime.DisplayWidth() > 0 && runtime.DisplayHeight() > 0) {
		mainDisplayAnnounced = true;
		displayProvider->AddItem(MainDisplaySrc());
		AnnounceDisplayRegions(DISPLAY_RES_ID);
	}
}

void MSGPIAPI OnRuntimeFailure(void*)
{
	if (preparedNotice.active())
		preparedNotice.fail(vpxApi, runtime.FailureDetail());
	StopGame();
}

/* The runtime's pump thread reports through these; everything that touches
 * the bus is moved to the main thread first. */
KikiRuntimeHost RuntimeHost()
{
	KikiRuntimeHost host;
	host.onAudio = [](AudioChunk* chunk) {
		if (!msgApi)
			delete chunk;
		else if (!chunk->realtime)
			msgApi->RunOnMainThread(endpointId, 0, OnAudioBroadcast, chunk);
		else if (realtimeAudio.Push(std::unique_ptr<AudioChunk>(chunk)))
			msgApi->RunOnMainThread(endpointId, 0, OnAudioBroadcast, nullptr);
	};
	host.onInsertDisplay = [] {
		if (msgApi)
			msgApi->RunOnMainThread(endpointId, 0, OnInsertDisplayAppeared, nullptr);
	};
	host.onMainDisplay = [] {
		if (msgApi)
			msgApi->RunOnMainThread(endpointId, 0, OnMainDisplayAppeared, nullptr);
	};
	host.onFailure = [] {
		if (msgApi)
			msgApi->RunOnMainThread(endpointId, 0, OnRuntimeFailure, nullptr);
	};
	return host;
}

// Switches, lamps, GI and coils are published as one CTLPI state block each;
// the state index within a block is the device's factory manual number.
std::vector<StateDef> switchDefs;
std::vector<StateDef> lampDefs;
std::vector<StateDef> giDefs;
std::vector<StateDef> coilDefs;
std::vector<std::string> deviceNames;
std::vector<uint32_t> stateIndices;

unsigned int StateIndex(void* context)
{
	return *static_cast<const uint32_t*>(context);
}

void MSGPIAPI GetSwitchState(void* context, void* pResult)
{
	*static_cast<uint8_t*>(pResult) = runtime.SwitchState(StateIndex(context)) ? 1 : 0;
}

void MSGPIAPI SetSwitchState(void* context, const void* pValue)
{
	runtime.QueueSwitch(StateIndex(context), *static_cast<const uint8_t*>(pValue) != 0);
}

void MSGPIAPI GetLampState(void* context, void* pResult)
{
	*static_cast<float*>(pResult) = float(runtime.Lamp(int(StateIndex(context)))) / 255.f;
}

void MSGPIAPI GetGIState(void* context, void* pResult)
{
	*static_cast<float*>(pResult) = float(runtime.GI(int(StateIndex(context)))) / 255.f;
}

void MSGPIAPI GetCoilState(void* context, void* pResult)
{
	*static_cast<float*>(pResult) = float(runtime.Solenoid(int(StateIndex(context)))) / 255.f;
}

void BuildStateDefs(std::vector<StateDef>& defs, const char* prefix,
	uint32_t count, int dataFormat, int semanticType,
	void(MSGPIAPI* getState)(void*, void*),
	void(MSGPIAPI* setState)(void*, const void*))
{
	defs.reserve(count);
	for (uint32_t i = 0; i < count; i++) {
		deviceNames.push_back(prefix + std::to_string(i));
		stateIndices.push_back(i);
		defs.emplace_back(StateDef { deviceNames.back().c_str(), nullptr, i, dataFormat,
			semanticType, &stateIndices.back(), getState, setState });
	}
}

void BuildDeviceDefs()
{
	if (!switchDefs.empty())
		return;
	// reserve() keeps the name and index storage from reallocating, so the
	// pointers handed to the SDK stay valid.
	deviceNames.reserve(MAX_SWITCHES + MAX_SYSTEM_LAMPS + MAX_GI + MAX_COILS);
	stateIndices.reserve(MAX_SWITCHES + MAX_SYSTEM_LAMPS + MAX_GI + MAX_COILS);
	BuildStateDefs(switchDefs, "Switch ", MAX_SWITCHES,
		CTLPI_STATE_FORMAT_UINT8, CTLPI_STATE_TYPE_SWITCH, &GetSwitchState, &SetSwitchState);
	BuildStateDefs(lampDefs, "Lamp ", MAX_SYSTEM_LAMPS,
		CTLPI_STATE_FORMAT_FLOAT, CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS, &GetLampState, nullptr);
	BuildStateDefs(giDefs, "GI ", MAX_GI,
		CTLPI_STATE_FORMAT_FLOAT, CTLPI_STATE_TYPE_RELATIVE_BRIGHTNESS, &GetGIState, nullptr);
	BuildStateDefs(coilDefs, "Coil ", MAX_COILS,
		CTLPI_STATE_FORMAT_FLOAT, CTLPI_STATE_TYPE_CUSTOM, &GetCoilState, nullptr);
}

uint32_t mainDisplayContext = DISPLAY_RES_ID;
uint32_t insertDisplayContext = INSERT_DISPLAY_RES_ID;

DisplayFrame MSGPIAPI GetRenderFrame(void* context)
{
	if (*static_cast<const uint32_t*>(context) == INSERT_DISPLAY_RES_ID)
		return runtime.InsertRenderFrame();
	return runtime.DisplayIsDotMatrix() ? runtime.DmdRenderFrame()
	                                    : runtime.ScoreViewFrame();
}

DisplayFrame MSGPIAPI GetIdentifyFrame(void*)
{
	return runtime.DmdIdentifyFrame();
}

DisplaySrcId MainDisplaySrc()
{
	const Kiki::DisplaySourceFormat format = Kiki::DisplaySourceFormatFor(
		runtime.DisplayFormat(), runtime.DisplayTechnology());
	const auto size = Kiki::ScoreViewBuffer::Size(runtime.DisplayWidth(), runtime.DisplayHeight());
	return {
		.id = { { endpointId, DISPLAY_RES_ID } },
		.width = size.width,
		.height = size.height,
		.hardware = format.hardware,
		.callContext = &mainDisplayContext,
		.frameFormat = format.frameFormat,
		.GetRenderFrame = &GetRenderFrame,
		.identifyFormat = format.identifyFormat,
		.GetIdentifyFrame = format.identifyFormat ? &GetIdentifyFrame : nullptr };
}

/* A machine's own second screen is a separate source, not a group member of
 * the main display: a table points a DISPLAY-mode flasher straight at it. */
DisplaySrcId InsertDisplaySrc()
{
	return {
		.id = { { endpointId, INSERT_DISPLAY_RES_ID } },
		.width = runtime.InsertDisplayWidth(),
		.height = runtime.InsertDisplayHeight(),
		.hardware = CTLPI_DISPLAY_HARDWARE_LCD_DISPLAY,
		.callContext = &insertDisplayContext,
		.frameFormat = CTLPI_DISPLAY_FORMAT_SRGB888,
		.GetRenderFrame = &GetRenderFrame };
}

/* Each region owns a stable context until the display provider is retracted.
 * Consumers see ordinary RGB screens; VPX does not need URL-crop support. */
std::vector<std::unique_ptr<uint32_t>> regionContexts;

DisplayFrame MSGPIAPI GetRegionFrame(void* context)
{
	return runtime.RegionRenderFrame(*static_cast<const uint32_t*>(context));
}

void AnnounceDisplayRegions(uint32_t source)
{
	for (const auto& region : runtime.DisplayRegionSources(source)) {
		regionContexts.push_back(std::make_unique<uint32_t>(region.id));
		displayProvider->AddItem({
			.id = { { endpointId, region.id } },
			.width = region.width,
			.height = region.height,
			.hardware = CTLPI_DISPLAY_HARDWARE_LCD_DISPLAY,
			.callContext = regionContexts.back().get(),
			.frameFormat = CTLPI_DISPLAY_FORMAT_SRGB888,
			.GetRenderFrame = &GetRegionFrame });
	}
}

void AnnounceBackglass()
{
	if (b2sBridge && gameAnnounced && !stateProvider->GetItems().empty())
		b2sBridge->Announce(switchDefs, lampDefs, runtime.LampCount(), giDefs, coilDefs);
}

void AnnounceGame()
{
	if (gameAnnounced.exchange(true))
		return;
	// Native dimensions may arrive later. Publish the source and its
	// projections together through the same once-per-game callback.
	OnMainDisplayAppeared(nullptr);
	{
		std::lock_guard<std::mutex> lock(controllerIdentityMutex);
		controllerProvider->SetItem({
			.endpointId = endpointId,
			.gameId = effectiveControllerGameId });
	}
	insertDisplayAnnounced = runtime.InsertDisplayAvailable();
	if (insertDisplayAnnounced) {
		displayProvider->AddItem(InsertDisplaySrc());
		AnnounceDisplayRegions(INSERT_DISPLAY_RES_ID);
	}
	if (runtime.DeviceStateAvailable()) stateProvider->AddItems({
		{ .id = { { endpointId, SWITCH_STATE_RES_ID } },
			.name = "Switches",
			.nStates = static_cast<unsigned int>(switchDefs.size()),
			.stateDefs = switchDefs.data() },
		{ .id = { { endpointId, LAMP_STATE_RES_ID } },
			.name = "Lamps",
			.nStates = runtime.LampCount(),
			.stateDefs = lampDefs.data() },
		{ .id = { { endpointId, GI_STATE_RES_ID } },
			.name = "GI",
			.nStates = static_cast<unsigned int>(giDefs.size()),
			.stateDefs = giDefs.data() },
		{ .id = { { endpointId, COIL_STATE_RES_ID } },
			.name = "Coils",
			.nStates = static_cast<unsigned int>(coilDefs.size()),
			.stateDefs = coilDefs.data() } });
	AnnounceBackglass();
	audioProvider->SetItem({
		.id = { { endpointId, AUDIO_RES_ID } },
		.name = "Kiki",
		.desc = "Kiki game audio",
		.target = CTLPI_AUDIO_TARGET_BACKGLASS });
	feedbackActive = true;
	msgApi->RunOnMainThread(endpointId, 0., OnFeedbackTick, nullptr);
}

void RetractGame()
{
	if (!gameAnnounced.exchange(false))
		return;
	if (b2sBridge) b2sBridge->Retract();
	controllerProvider->ClearItems();
	displayProvider->ClearItems();
	regionContexts.clear();
	stateProvider->ClearItems();
	audioProvider->ClearItems();
	insertDisplayAnnounced = false;
	mainDisplayAnnounced = false;
}

void DestroyAudioStream()
{
	if (!msgApi || !gameAnnounced)
		return;
	AudioUpdateMsg msg = {};
	msg.sourceId = { { endpointId, AUDIO_RES_ID } };
	msg.streamId = { { endpointId, AUDIO_STREAM_RES_ID } };
	msg.buffer = nullptr;
	msgApi->BroadcastMsg(endpointId, onAudioUpdateMsgId, &msg);
}

void RegisterSettings()
{
	MsgSettingDef* fastFlippersSetting = &fastFlippersProp;
	std::vector<MsgSettingDef*> settings { &icOnlineProp, &icLoginKeyProp, &playerUuidProp,
		fastFlippersSetting, &pauseWithVpxProp, &coilMinPulseProp, &projectionBrightnessProp,
		&secondScreenPreviewProp, &secondScreenSizeProp, &secondScreenXProp, &secondScreenYProp,
		&imagesPathProp, &statesPathProp, &nodeLcdBankPathProp,
		&debugProp, &debugPathProp, &controlProp, &controlPortProp, &controlBindAddressProp,
		&showStartupMessagesProp };
#ifdef KIKI_IC_MODE
	settings.push_back(&icInviteKeyProp);
#endif
	MsgSettingDef* extra = nullptr;
	for (auto* setting : settings)
		msgApi->RegisterSetting(endpointId, setting);
	TopperRegisterSettings();
	const auto topperSettings = TopperSettings();
	settings.insert(settings.end(), topperSettings.begin(), topperSettings.end());
	settingsUI.Register(settings, extra);
	RefreshControllerGameId();
}

/* Setting values resolve against the active table's settings when a player
 * exists, so re-registering here picks up per-table [Plugin.Kiki] overrides
 * that are not visible at plugin load. */
void MSGPIAPI OnVpxGameStart(const unsigned int, void*, void*)
{
	// Current VPX sends this after table Init. Preserve the authored display
	// mapping and UI capabilities; the previous table was cleared at game end.
	RegisterSettings();
	if (preparedNotice.pending()) preparedNotice.enabled = showStartupMessagesProp_Val;
}

void MSGPIAPI OnIcPhysics(const unsigned int, void*, void*)
{
	icPhysicsAdvanced = true;
}

uint64_t StartupTimeMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

void MSGPIAPI OnIcFrame(const unsigned int, void*, void*)
{
	runtime.BeginPlayerFrame();
	if (preparedNotice.pending())
		preparedNotice.frame(vpxApi, runtime.SystemReady(), mainDisplayAnnounced, StartupTimeMs());
	// Frames continue while editing. Only dispatch in-game shortcuts when
	// the playfield advanced, never when typing in the settings sheet.
	settingsUI.PlayerFrame(icPhysicsAdvanced && gameAnnounced.load());
	icPhysicsAdvanced = false;
}

void MSGPIAPI OnIcKey(const unsigned int, void*, void* data)
{
	auto* event = static_cast<VPXActionEvent*>(data);
	if (!event || event->action != VPXACTION_AddCredit2 || !icLoginKeyProp_Val || !runtime.Running()) return;
	event->enableVPXProcessing = 0;
#ifdef KIKI_IC_MODE
	if (icInviteKeyProp_Val && !settingsUI.LocalPlayersOnly()) {
		const auto now = std::chrono::steady_clock::now();
		if (event->isPressed) {
			if (loginPressed == decltype(loginPressed){}) loginPressed = now;
		} else if (loginPressed != decltype(loginPressed){}) {
			const auto held = now - loginPressed;
			loginPressed = {};
			if (held >= std::chrono::seconds(1)) settingsUI.InvitePlayers();
			else {
				settingsUI.PairedLoginKey(true);
				settingsUI.PairedLoginKey(false);
			}
		}
		return;
	}
#endif
	settingsUI.PairedLoginKey(event->isPressed != 0);
}

void MSGPIAPI OnVpxGameEnd(const unsigned int, void*, void*)
{
	StopGame();
	icPhysicsAdvanced = false;
	settingsUI.ResetTable();
#ifdef KIKI_IC_MODE
	loginPressed = {};
#endif
	scriptContributed = false;
	runtime.ConfigureDisplayRegions("", nullptr);
}

} // namespace

/* The folder this plugin was loaded from; kikicontroller.vbs ships in its assets. */
std::filesystem::path PluginDirectory()
{
#ifdef _WIN32
	HMODULE module = nullptr;
	if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCSTR>(&PluginDirectory), &module))
		return {};
	wchar_t buffer[32768];
	const DWORD length = GetModuleFileNameW(module, buffer, std::size(buffer));
	if (length == 0 || length >= std::size(buffer))
		return {};
	return std::filesystem::path(buffer).parent_path();
#else
	Dl_info info {};
	if (dladdr(reinterpret_cast<void*>(&PluginDirectory), &info) == 0 || !info.dli_fname)
		return {};
	char buffer[PATH_MAX];
	if (!realpath(info.dli_fname, buffer))
		return {};
	return std::filesystem::path(buffer).parent_path();
#endif
}

/* A kikicontroller.vbs beside the table takes precedence over the plugin's
 * own copy, so a table author can work on the loader without rebuilding. */
static std::filesystem::path ContributedScriptFile()
{
	VPXTableInfo info;
	memset(&info, 0, sizeof(info));
	vpxApi->GetTableInfo(&info);
	if (info.path && info.path[0]) {
		try {
			const std::filesystem::path tableCopy = PluginStrings::PathFromNative(info.path).parent_path() / "kikicontroller.vbs";
			if (std::filesystem::is_regular_file(tableCopy))
				return tableCopy;
		} catch (const std::exception&) {
		}
	}
	return PluginDirectory() / "assets" / "kikicontroller.vbs";
}

static void RestoreLegacyPauseDefaults(std::string& script)
{
	// A table-local copy can shadow the fixed loader. Match only the old
	// KikiInit prologue in memory, keeping GetRef and all table handlers intact.
	for (const char* eol : { "\n", "\r\n" }) {
		auto prologue = [eol](const char* pause, const char* resume) {
			return std::format("Sub KikiInit(aTable){0}\tDim tableName : tableName = aTable.Name{0}\tOn Error Resume Next{0}"
				R"(	If Not IsObject(GetRef(tableName & "_Paused")) Or Err Then Err.Clear : ExecuteGlobal "Sub " & tableName & "_Paused : {1}End Sub"{0})"
				R"(	If Not IsObject(GetRef(tableName & "_UnPaused")) Or Err Then Err.Clear : ExecuteGlobal "Sub " & tableName & "_UnPaused : {2}End Sub"{0})",
				eol, pause, resume);
		};
		const auto legacy = prologue("", "");
		const auto offset = script.find(legacy);
		if (offset != std::string::npos && (offset == 0 || script[offset - 1] == '\n')) {
			script.replace(offset, legacy.size(), prologue("Controller.Pause = True : ", "Controller.Pause = False : "));
			break;
		}
	}
}

void ContributeScript()
{
	if (scriptContributed || !vpxApi)
		return;
	scriptContributed = true;
	const std::filesystem::path file = ContributedScriptFile();
	std::ifstream input(file, std::ios::binary);
	if (!input) {
		LOGE(std::format("kikicontroller.vbs is missing from the plugin assets ({})", file.string()));
		return;
	}
	std::string script((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
	RestoreLegacyPauseDefaults(script);
	vpxApi->RunScript(script.c_str());
	LOGI(std::format("kikicontroller.vbs added to the table script ({})", file.string()));
}

PSC_ERROR_IMPLEMENT(scriptApi)

KikiRuntime& Runtime() { return runtime; }
bool PauseWithVPX() { return pauseWithVpxProp_Val; }
bool FastFlippersRequested() { return fastFlippersProp_Val; }
int ProjectionBrightnessPercent() { return projectionBrightness.load(); }
bool SecondScreenPreviewEnabled() { return secondScreenPreview.load(); }
int SecondScreenXPercent() { return secondScreenXPercent.load(); }
int SecondScreenYPercent() { return secondScreenYPercent.load(); }
int SecondScreenSizeIndex() { return secondScreenSize.load(); }
void SetProjectionControlsAvailable(bool available) { settingsUI.SetProjectionAvailable(available); }
void SetSecondScreenControlsAvailable(bool available) { settingsUI.SetSecondScreenAvailable(available); }
void SetFastFlippersControlsAvailable(bool available) { settingsUI.SetFastFlippersAvailable(available); }

void SetControllerGameName(const std::string& gameName)
{
	std::lock_guard<std::mutex> lock(controllerIdentityMutex);
	controllerGameName = gameName;
	RefreshControllerGameIdLocked();
}

void SetControllerProfileId(const std::string& profileId)
{
	std::lock_guard<std::mutex> lock(controllerIdentityMutex);
	controllerProfileId = profileId;
	RefreshControllerGameIdLocked();
}

bool StartGame(std::string* error, std::string* activeProfile)
{
	BuildDeviceDefs();
	KikiRuntimeConfig config;
	std::optional<ResolvedProfile> profile;
	const bool configured = BuildRuntimeConfig(config, profile, error);
	if (profile && UsesPreparedGame(profile->get()) && !gameAnnounced)
		preparedNotice.begin(config.showStartupMessages, StartupTimeMs());
	if (!configured || !runtime.Start(config, *profile, RuntimeHost(), error)) {
		preparedNotice.fail(vpxApi, error ? *error : std::string{});
		StopGame();
		return false;
	}
	// Keep the resolved model that actually started, even if a script later
	// edits the controller's requested profile before restarting the table.
	const auto& active = profile->get();
	*activeProfile = active.profile_id;
	const auto support = PlayerSupportFor(active.system_id);
	settingsUI.SetPlayerTable(support != PlayerSupport::Unavailable && active.game_id ? active.game_id : "",
	                          support == PlayerSupport::LocalScores);
	AnnounceGame();
	return true;
}

void BroadcastFeedbackEvent(char type, int number, int value)
{
	if (!msgApi)
		return;
	B2SPluginEvent event { uint8_t(type), number, value };
	msgApi->BroadcastMsg(endpointId, onB2SStateChangeMsgId, &event);
}

void StopGame()
{
	preparedNotice.clear(vpxApi);
	feedbackActive = false;
	runtime.Stop();
	realtimeAudio.Take();
	if (msgApi)
		msgApi->FlushPendingCallbacks(endpointId);
	DestroyAudioStream();
	RetractGame();
	settingsUI.SetPlayerTable({}, false);
	TopperOnGameEnd();
}

} // namespace Kiki

using namespace Kiki;

MSGPI_EXPORT void MSGPIAPI KikiB2SPluginLoad(const uint32_t id, const MsgPluginAPI* api)
{
#ifdef _WIN32
	if (!SupportedWindowsHost()) return;
#endif
	b2sBridge = std::make_unique<B2SBridge>(api, id);
	AnnounceBackglass();
}

MSGPI_EXPORT void MSGPIAPI KikiB2SPluginUnload()
{
	b2sBridge.reset();
}

MSGPI_EXPORT void MSGPIAPI KikiPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
#ifdef _WIN32
	if (!SupportedWindowsHost()) {
		constexpr char message[] = "Kiki requires Visual Pinball 10.9. Upgrade VPX before installing this plugin.\n";
		OutputDebugStringA(message);
		std::fputs(message, stderr);
		return;
	}
#endif
    if (!CompatibleHost()) {
        std::fputs("Incompatible Kiki runtime. Install the matching host and runtime together.\n", stderr);
        return;
    }
	msgApi = api;
	endpointId = sessionId;
	LPISetup(endpointId, msgApi);

	getVpxApiMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
	msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
	getScriptApiMsgId = msgApi->GetMsgID(SCRIPTPI_NAMESPACE, SCRIPTPI_MSG_GET_API);
	msgApi->BroadcastMsg(endpointId, getScriptApiMsgId, &scriptApi);

	TopperLoad(msgApi, vpxApi, endpointId);
	settingsUI.Load(msgApi, endpointId);
	VPXInfo info {};
	if (vpxApi && vpxApi->GetVpxInfo) vpxApi->GetVpxInfo(&info);
	settingsUI.SetPlayerKeys(PluginStrings::PathFromNative(info.prefPath), SettingsUI::HostKeyboard());
	settingsUI.SetIcActions([] {
#ifdef KIKI_IC_MODE
		auto players = HostRecord<kiki_host_ic_pair_state>();
		const auto directory = runtime.PlayerStateDirectory();
		if (!kiki_host_ic_pair(KIKI_IC_PLAYERS, directory.c_str(), &players) && *players.uuid && *players.avatar)
			return runtime.LogInActivePlayer(players.uuid);
#endif
		return runtime.LogInActivePlayer();
	}, kiki_host_ic_pair, [] {
		auto profile = HostRecord<kiki_host_ic_pair_state>();
		if (kiki_host_ic_pair(KIKI_IC_PROFILE, nullptr, &profile))
			return std::string("Pair a cabinet first.");
		return runtime.LogInActivePlayer(profile.uuid, true);
	}, [] { return runtime.PlayerStateDirectory(); },
	   [](const char* uuid) { return runtime.LogInActivePlayer(uuid); },
	   [](const char* uuid) { return runtime.LogInActivePlayer(uuid, true); });
	RegisterSettings();

	onAudioUpdateMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG);
	onVpxGameStartMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_START);
	onIcKeyMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_ACTION_CHANGED);
	onIcFrameMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_PREPARE_FRAME);
	onIcPhysicsMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_UPDATE_PHYSICS);
	onVpxGameEndMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_END);
	onB2SStateChangeMsgId = msgApi->GetMsgID("B2S", "OnStateChange:1");

	controllerProvider = std::make_unique<CtrlItemProvider<ControllerDef>>(
		msgApi, endpointId, CTLPI_CONTROLLERS_GET_MSG, CTLPI_CONTROLLERS_ON_CHG_MSG);
	stateProvider = std::make_unique<CtrlItemProvider<StateSrcId>>(
		msgApi, endpointId, CTLPI_STATE_GET_SRC_MSG, CTLPI_STATE_ON_SRC_CHG_MSG);
	displayProvider = std::make_unique<CtrlItemProvider<DisplaySrcId>>(
		msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG);
	audioProvider = std::make_unique<CtrlItemProvider<AudioSrcId>>(
		msgApi, endpointId, CTLPI_AUDIO_GET_SRC_MSG, CTLPI_AUDIO_ON_SRC_CHG_MSG);

	msgApi->SubscribeMsg(endpointId, onVpxGameStartMsgId, OnVpxGameStart, nullptr);
	msgApi->SubscribeMsg(endpointId, onIcKeyMsgId, OnIcKey, nullptr);
	msgApi->SubscribeMsg(endpointId, onIcFrameMsgId, OnIcFrame, nullptr);
	msgApi->SubscribeMsg(endpointId, onIcPhysicsMsgId, OnIcPhysics, nullptr);
	msgApi->SubscribeMsg(endpointId, onVpxGameEndMsgId, OnVpxGameEnd, nullptr);

	if (scriptApi)
		RegisterControllerScriptClass(scriptApi, endpointId);

	LOGI(std::format("Kiki plugin v{}.{} ({}) loaded (host ABI {})",
		KIKI_PLUGIN_VERSION, KIKI_PLUGIN_REVISION, KIKI_PLUGIN_SHA, KIKI_HOST_ABI));
}

MSGPI_EXPORT void MSGPIAPI KikiPluginUnload()
{
	if (!msgApi) return;
	StopGame();
	settingsUI.Unload();
	TopperUnload();

	if (scriptApi)
		UnregisterControllerScriptClass(scriptApi);

	controllerProvider.reset();
	stateProvider.reset();
	displayProvider.reset();
	audioProvider.reset();

	if (msgApi) {
		msgApi->UnsubscribeMsg(onVpxGameStartMsgId, OnVpxGameStart, nullptr);
		msgApi->UnsubscribeMsg(onIcKeyMsgId, OnIcKey, nullptr);
		msgApi->UnsubscribeMsg(onIcFrameMsgId, OnIcFrame, nullptr);
		msgApi->UnsubscribeMsg(onIcPhysicsMsgId, OnIcPhysics, nullptr);
		msgApi->UnsubscribeMsg(onVpxGameEndMsgId, OnVpxGameEnd, nullptr);
		msgApi->ReleaseMsgID(onAudioUpdateMsgId);
		msgApi->ReleaseMsgID(onVpxGameStartMsgId);
		msgApi->ReleaseMsgID(onIcKeyMsgId);
		msgApi->ReleaseMsgID(onIcFrameMsgId);
		msgApi->ReleaseMsgID(onIcPhysicsMsgId);
		msgApi->ReleaseMsgID(onVpxGameEndMsgId);
		msgApi->ReleaseMsgID(onB2SStateChangeMsgId);
		msgApi->ReleaseMsgID(getVpxApiMsgId);
		msgApi->ReleaseMsgID(getScriptApiMsgId);
	}

	vpxApi = nullptr;
	scriptApi = nullptr;
	msgApi = nullptr;
	endpointId = 0;
}

#if defined(_WIN32)
// Presence-only capability marker, inspected without loading DLL dependencies.
extern "C" __declspec(dllexport) void KikiRomSetsV1() {}
extern "C" __declspec(dllexport) void KikiRomSetsV2() {}
extern "C" __declspec(dllexport) void KikiSelectedRomV1() {}
// Archives named by the exact installation ID work without a title catalog.
extern "C" __declspec(dllexport) void KikiProfileZipV1() {}
#endif
