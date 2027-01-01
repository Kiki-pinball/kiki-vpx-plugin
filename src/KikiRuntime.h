// license:GPLv3+
//
// KikiRuntime — one kiki machine running in its own pump thread. It owns the
// runtime handle, the switch queue and its mirrors, the coil/lamp/GI/motor
// state the table reads, the display and insert frame rings and the audio
// clock. It knows nothing about VPX: the plugin hands it a resolved
// configuration and three callbacks.
#pragma once

#include "plugins/ControllerPlugin.h"

#include <kiki/kiki_runtime.h>

#include "game_library/GameInstallation.h"
#include "KikiPracticeState.h"
#include "KikiAudioContinuity.h"
#include "KikiAudioQueue.h"
#include "KikiDiagnostics.h"
#include "KikiDisplayRegions.h"
#include "KikiScoreView.h"
#include "KikiStartupIndicator.h"
#include "KikiHost.h"
#include "KikiSystemCatalog.h"
#include <memory>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

struct kiki_host_session;

namespace Kiki {

/* Device tables are indexed by the factory manual's reference numbers, which
 * are sparse and not zero-based: factory manuals number lamps into the 800s,
 * GI strings beyond 280 and drivers into the 280s. */
constexpr uint32_t MAX_LAMPS = 1024;
// Independent modules can address five LED boards with 256 channels each.
constexpr uint32_t MAX_SYSTEM_LAMPS = 5 * 256;
constexpr uint32_t MAX_GI = 1024;
constexpr uint32_t MAX_COILS = 512;
/* Position-controlled mechanisms also use sparse factory IDs (401/402/403). */
constexpr uint32_t MAX_MOTORS = 512;
constexpr uint32_t MAX_SWITCHES = 256;

struct OutputChange {
	int number;
	int value;
};

/* A resync is a current level, never a request to replay a missed impulse. */
struct CoilEvent {
	uint32_t number;
	uint32_t value;
	uint32_t durationMs;
	uint32_t flags;
};
constexpr uint32_t COIL_EVENT_RESYNC = 1;

struct FeedbackChanges {
	std::vector<OutputChange> switches;
	std::vector<OutputChange> lamps;
	std::vector<OutputChange> gi;
	std::vector<OutputChange> coils;
};

struct KikiRuntimeConfig {
    std::string systemId;
	std::string profileId;
	std::string gamePath;
	std::string sysrootPath;
	std::string statePath;
	std::string installationId;
	std::string runDir;
	std::string playerUuid;
	std::string nodeLcdBankPath;
	uint16_t controlPort = 0;
	std::string controlBindAddress;
	/* Direct launches stay offline unless explicitly enabled. A managed
	 * launch can override this choice; neither state contacts Stern. */
	bool icOnline = false;
	bool systemOptionEnabled = true;
	bool recordScores = false;
	bool protectEditorSaves = false;
	bool showStartupMessages = true;
	int coilMinPulseMs = 30;
};

/* What the runtime needs from its host. All three are called from the pump
 * thread; the host owns the AudioChunk it is handed. */
struct KikiRuntimeHost {
	std::function<void(AudioChunk*)> onAudio;
	std::function<void()> onInsertDisplay;
	/* A native system's main display size is known only from its first
	 * frame; the host announces the main display source then. */
	std::function<void()> onMainDisplay;
	std::function<void()> onFailure;
};

struct SwitchCommand {
    uint32_t systemKind = KIKI_HOST_PHYSICAL;
    bool pause = false;
    double position = 0;
	std::vector<kiki_switch_state_t> states;
	uint32_t manualId = 0;
	std::string stringId;
	int32_t closed = 0;
	uint64_t holdMs = 0;
	uint64_t releaseAtMs = 0;
	uint64_t inputOrder = 0;
};

class KikiRuntime final {
public:
	~KikiRuntime();

	bool Start(const KikiRuntimeConfig& config, const KikiRuntimeHost& host, std::string* error);
	// Starts with a profile the caller already looked up; the config must name that profile.
	bool Start(const KikiRuntimeConfig& config, const ResolvedProfile& profile, const KikiRuntimeHost& host,
		std::string* error);
	void Stop();
	bool Running() const;
	std::string FailureDetail() const;
	bool SystemReady() const { return m_systemReady; }
	void BeginPlayerFrame() { m_playerFrame.fetch_add(1, std::memory_order_relaxed); }
	// Copies cached metadata under the lifecycle lock; never calls the module.
	std::string SystemCatalog(const std::string& profile = {}) const;
	std::string SystemCabinetSwitch(const std::string& profile, const std::string& role, std::string* name = nullptr) const;
	bool SetSystemContact(const std::string& symbol, bool active, const std::string& profile = {});
	bool DeviceStateAvailable() const;
	uint32_t LampCount() const { return m_systemControls ? MAX_SYSTEM_LAMPS : MAX_LAMPS; }

	/* Bumped on every start, restart and stop; an AudioChunk carrying an older
	 * value belongs to a session that is gone. */
	uint64_t AudioGeneration() const { return m_audioGeneration.load(); }

	uint32_t DisplayWidth() const { return m_displayWidth.load(); }
	uint32_t DisplayHeight() const { return m_displayHeight.load(); }
	uint32_t DisplayFormat() const { return m_displayFormat.load(); }
	uint32_t DisplayTechnology() const { return m_displayTechnology.load(); }
	bool DisplayIsDotMatrix() const;
	bool InsertDisplayAvailable() const { return m_insertAvailable.load(); }
	uint32_t InsertDisplayWidth() const { return m_insertWidth.load(); }
	uint32_t InsertDisplayHeight() const { return m_insertHeight.load(); }

	// Bus-facing getters: thread safe per the CTLPI contract.
	DisplayFrame ScoreViewFrame()
	{
		std::lock_guard<std::mutex> lock(m_frameMutex);
		return { m_frameId, m_scoreView.Pixels(m_renderFrame) };
	}
	DisplayFrame DmdRenderFrame();
	DisplayFrame DmdIdentifyFrame();
	DisplayFrame InsertRenderFrame();
	bool ConfigureDisplayRegions(const std::string& json, std::string* error);
	std::vector<DisplayRegion> DisplayRegionSources(uint32_t source);
	DisplayFrame RegionRenderFrame(uint32_t id);
	std::vector<uint8_t> DmdLuminancePercent();
	std::vector<int> DmdGrayPixels();

	int SwitchState(unsigned int index);
	bool SwitchStateId(const std::string& manualId);
	bool RuntimeSwitchStateId(const std::string& manualId);
	DiagnosticRows StartDiagnostics();
	std::vector<int> ProfileProbe(const std::string& tag);
	int SwitchRule(int switchId, int driverId);
	// Optional host pause (runtime export kiki_runtime_set_paused). Returns
	// false when the engine lacks it or the platform does not support it.
	bool SetPaused(bool paused);
	DiagnosticRows EventQueueDiagnostics();

	// Producers may call from any thread; the pump thread is the single
	// designated kiki switch setter required by the runtime contract.
	void QueueSwitch(uint32_t manualId, bool closed, uint64_t holdMs = 0);
	bool QueueMotionFeedback(uint32_t axis, double position, bool homeSensor);
	// Typed native-system events retain source addresses, units and event time.
	void DrainSystemSignals(std::vector<kiki_host_signal>& result);
	std::vector<kiki_host_signal> DrainSystemSignals() {
		std::vector<kiki_host_signal> result;
		DrainSystemSignals(result);
		return result;
	}
	bool QueueSwitchBatch(const std::vector<int>& ids, const std::vector<int>& closed);
	/* Cabinet switches with no callout number ("C9") only exist on this path;
	 * a numeric id written as a string is the same switch as Switch(n) and is
	 * mirrored the same way, so read-back and restart replay agree. */
	void QueueSwitchId(const std::string& manualId, bool closed, uint64_t holdMs = 0);
	bool QueueQrScan(const std::string& payload, std::string* error);
	std::string PlayerStateDirectory() const;
	std::string LogInActivePlayer(const char* uuid = nullptr, bool online = false);

	std::vector<OutputChange> DrainChangedLamps();
	std::vector<OutputChange> DrainChangedSolenoids();
	std::vector<OutputChange> DrainChangedGI() { return DrainChanged(m_giState, m_giReported, MAX_GI); }
	std::vector<OutputChange> DrainChangedMotors() { return Drain(m_changedMotors); }
	FeedbackChanges DrainFeedbackChanges();
	void SetCoilEventsEnabled(bool enabled);
	bool CoilEventsEnabled();
	double CoilEventDrops();
	std::vector<CoilEvent> DrainCoilEvents();

	int Motor(int number);
	int Lamp(int number);
	int Solenoid(int number);
	int GI(int number);
	std::vector<int> Switches();
	std::vector<int> Lamps();
	std::vector<int> Solenoids();
	std::vector<int> GIStrings();

private:
	bool QueueQrScanLocked(const std::string& payload, std::string* error);
	friend struct KikiRuntimeSwitchTestAccess;
	friend struct KikiRuntimeCoilTestAccess;
	friend struct KikiRuntimeMotorTestAccess;
	friend struct KikiRuntimeFeedbackTestAccess;
	friend struct KikiRuntimeLanesTestAccess;
	static uint64_t NowMs();
	void Enqueue(SwitchCommand&& command);
	void EnqueueMirrored(SwitchCommand&& command);
	void MirrorSwitch(const SwitchCommand& command);
	bool AcceptCoilEvent(uint32_t manualId, uint32_t value, uint32_t durationMs);
	// Caller holds m_stateMutex for ingestion and restart reset.
	void RecordCoilEvent(uint32_t manualId, uint32_t value, uint32_t durationMs);
	void ResetCoilEvents();
	// Caller holds m_stateMutex, as in PumpOutputs.
	void AcceptMotorEvent(uint32_t manualId, uint32_t value);
	void WarnDroppedOutput(uint32_t kind, uint32_t manualId);
	std::vector<OutputChange> Drain(std::vector<OutputChange>& source);
	std::vector<OutputChange> DrainChanged(const uint8_t* state, uint8_t* reported, uint32_t count);
	void PushChange(std::vector<OutputChange>& queue, const OutputChange& change);
	void PushCoilChange(const OutputChange& change);
	void DiffInto(const uint8_t* state, uint8_t* reported, uint32_t count, std::vector<OutputChange>& changes);
	void ResetFrames();

	void PumpMain();
	bool StartPrepared(const KikiRuntimeConfig&, const KikiRuntimeHost&, std::string*);
	void PumpNativeSystem();
	bool PumpNativeDevices(bool& retry);
	bool DrainNativeDevices(unsigned batches, bool* retry = nullptr);
	bool RecordNativeSignals(const kiki_host_signal* signals, uint32_t count);
	bool TryNativeSwitch(SwitchCommand& command);
	void PrepareNativeV1();
	void RecordNativeLamp(uint32_t address, uint8_t value);
	void DrainLampsInto(uint8_t* reported, uint32_t& blocks, std::vector<OutputChange>& changes);
	// The independent script and feedback readers only revisit changed
	// 64-byte blocks of the native lamp table. Protected by m_stateMutex.
	uint32_t m_scriptLampBlocks = 0, m_feedbackLampBlocks = 0;
	bool m_nativeV1 = false; // Written at startup and stop while holding the state lock.
	std::mutex m_nativeDeviceMutex;
	std::atomic<bool> m_nativeFailed { false };
	bool PumpNativeVideo(struct NativeVideoState& state);
	bool PumpNativeAudio(struct NativeAudioState& state);
	// Native signal batches never hold up the switch mirror. Shutdown joins
	// the pump before publishing off levels to the script.
	std::mutex m_signalMutex;
	void ResetNativeSignals();
	void CompactSystemSignals();
	std::atomic<bool> m_systemControls{false};
	// Physics can skip the signal lock until this frame. Zero means
	// immediate delivery, UINT64_MAX means both queues are empty.
	std::atomic<uint64_t> m_nextSignalFrame{UINT64_MAX};
	std::vector<kiki_host_signal> m_systemSignals;
	std::atomic<uint64_t> m_playerFrame{0};
	uint64_t m_lastRgbFrame = 0;
	bool m_frameRgb = false;
	std::vector<kiki_host_signal> m_frameEdges;
	// Reuse the persistent level entry for the index of an undelivered
	// colour. Draining advances the generation without rebuilding a map.
	struct SystemLevel {
		kiki_host_signal signal{};
		uint64_t generation = 0;
		size_t pending = 0;
	};
	SystemLevel* NativeLevel(const kiki_host_signal& signal);
	// Cache recent RGB addresses across boards. Map nodes keep stable
	// addresses for the lifetime of the runtime, including across Stop.
	std::array<SystemLevel*, 1024> m_rgbIndex{};
	std::array<SystemLevel*, 24> m_coilIndex{};
	uint64_t m_signalGeneration = 1;
	size_t m_supersededRgb = 0;
	std::map<std::tuple<uint32_t, uint32_t, uint32_t>, SystemLevel> m_systemLevels;
	std::map<uint32_t, uint64_t> m_systemEventTimes;
	std::array<kiki_host_frame, 2> m_nativeDisplays{};
	uint32_t m_nativeDisplayCount = 2; // Fixed before the media worker starts.
	std::array<uint64_t, 2> m_nativeSequences{};
	std::array<std::vector<uint8_t>, 2> m_nativePixels;
	bool RestartGuest();
	bool RestartGuest(const std::function<int32_t()>& reloadGuest);
	std::vector<SwitchCommand> AbsorbPreRestartSwitches();
	void ResetOutputsForRestart();
	void EnqueueSwitchLevelsForRestart(std::vector<SwitchCommand> replay);
	bool PumpSwitches();
	bool PumpSwitches(uint64_t currentTimeMs,
		const std::function<int32_t(const SwitchCommand&)>& applySwitch);
	void PumpOutputs();
	void PumpOutputLevels();
	void PumpDisplay();
	bool PumpStartupStatus();
	void PublishDmdFrame();
	void PumpInsertDisplay();
	void PumpAudio();
	void PumpNamedContacts();

	mutable std::mutex m_lifecycleMutex;
	std::mutex m_systemQueryMutex;
	kiki_host_session* m_session = nullptr;
    std::string m_machineCatalog;
    SystemCatalogIndex m_contacts;
    uint64_t m_capabilities = 0;
	std::atomic<bool> m_systemReady { false };
	KikiRuntimeConfig m_config;
	// A practice session replaces m_config.statePath with a disposable copy.
	std::string m_originalStatePath;
	KikiRuntimeHost m_host;
	kiki::game_library::StateLease m_stateLease;
	PracticeState m_practiceState;
	std::thread m_pump;
	std::atomic<bool> m_pumpRunning { false };
	/* The machine state the pump last observed (KIKI_HOST_*), seeded by Start.
	 * Running() reads this instead of asking the host: the host admits one
	 * caller per lane and answers BUSY to a second, and the pump is in the
	 * status lane on every pass. */
	std::atomic<uint32_t> m_hostState { 0 };

	std::atomic<uint32_t> m_displayWidth { 1920 };
	std::atomic<uint32_t> m_displayHeight { 1080 };
	std::atomic<uint32_t> m_displayFormat { KIKI_DISPLAY_RGB24 };
	std::atomic<uint32_t> m_displayTechnology { KIKI_DISPLAY_TECHNOLOGY_LCD };
	std::atomic<bool> m_insertAvailable { false };
	std::atomic<uint32_t> m_insertWidth { 0 };
	std::atomic<uint32_t> m_insertHeight { 0 };
	std::atomic<uint32_t> m_audioRate { 44100 };
	std::atomic<uint32_t> m_audioChannels { 2 };
	uint64_t m_audioEpochUs = 0;
	uint64_t m_audioSent = 0;
	bool m_audioLowLatency = false;
	AudioContinuity m_audioContinuity;
	std::atomic<uint64_t> m_audioGeneration { 0 };

	std::mutex m_frameMutex;
	ScoreViewBuffer m_scoreView;
	std::vector<uint8_t> m_renderFrame;
	std::vector<uint8_t> m_stagingFrame;
	unsigned int m_frameId = 0;
	uint64_t m_frameSequence = 0;
	StartupWindow m_startupWindow{};
	StartupBanner m_startupBanner = StartupBanner::Hidden;
	uint64_t m_nextStartupPollMs = 0;
	std::vector<uint8_t> m_startupRawFrame;
	/* The bus takes a POINTER to the published frame and copies it later, off
	 * our lock. A two-buffer swap therefore lets the next publish overwrite the
	 * buffer a consumer is still reading -- at 60Hz publish against a 60Hz
	 * renderer that happens constantly, and the copy comes out as two different
	 * animation frames stitched together. Publish into a ring instead, so a
	 * buffer handed out is not written again for several frames. */
	static constexpr size_t FRAME_RING_SLOTS = 4;
	/* Luminance and shades share a slot so a consumer never pairs them across
	 * frames. */
	struct DmdFrameSlot {
		std::vector<float> luminance;
		std::vector<uint8_t> shades;
	};
	DmdFrameSlot m_dmdFrames[FRAME_RING_SLOTS];
	size_t m_dmdWriteSlot = 0;
	size_t m_dmdReadSlot = 0;
	std::vector<uint8_t> m_insertFrames[FRAME_RING_SLOTS];
	DisplayRegions m_displayRegions;
	size_t m_insertWriteSlot = 0;
	size_t m_insertReadSlot = 0;
	unsigned int m_insertFrameId = 0;
	uint64_t m_insertFrameSequence = 0;

	std::mutex m_stateMutex;
	uint8_t m_lampState[MAX_SYSTEM_LAMPS] = {};
	uint8_t m_giState[MAX_GI] = {};
	uint8_t m_lampReported[MAX_SYSTEM_LAMPS] = {};
	uint8_t m_giReported[MAX_GI] = {};
	uint64_t m_outputLevelSeq = 0;
	/* A mech position is signed and is NOT a level, so it keeps its own state
	 * table rather than sharing the 0..255 output arrays. */
	int32_t m_motorState[MAX_MOTORS] = {};
	bool m_motorSeen[MAX_MOTORS] = {};
	uint8_t m_coilState[MAX_COILS] = {};
	bool m_coilReported[MAX_COILS] = {};
	uint8_t m_switchState[MAX_SWITCHES] = {};
	// Queue order is assigned under m_queueMutex. Last mirrored order uses m_stateMutex.
	uint64_t m_inputOrder = 0;
	uint64_t m_mirrorOrder[MAX_SWITCHES] = {};
	std::map<std::string, uint8_t> m_stringSwitchState;
	bool m_outputDropWarned = false;
	bool m_changeOverflowWarned = false;
	bool m_coilEventsEnabled = false;
	bool m_coilEventsOverflow = false;
	uint64_t m_coilEventDrops = 0;
	uint8_t m_rawCoilState[MAX_COILS] = {};
	bool m_rawCoilSeen[MAX_COILS] = {};
	std::vector<CoilEvent> m_coilEvents;
	std::vector<OutputChange> m_changedCoils;
	std::vector<OutputChange> m_changedMotors;
	// System servos: (i2c controller << 8 | channel) -> last commanded microseconds.
	std::map<uint32_t, int32_t> m_systemServos;
	uint8_t m_lampFeedback[MAX_SYSTEM_LAMPS] = {};
	uint8_t m_giFeedback[MAX_GI] = {};
	uint8_t m_switchFeedback[MAX_SWITCHES] = {};
	uint8_t m_coilFeedback[MAX_COILS] = {};
	uint8_t m_coilTable[MAX_COILS] = {};
	std::vector<OutputChange> m_feedbackCoils;
	bool m_feedbackOverflowWarned = false;

	std::mutex m_queueMutex;
	std::condition_variable m_queueCv;
	// Installed and invoked under m_queueMutex for a native timed wait.
	std::function<void()> m_nativeNotify;
	void NotifySwitchQueue() { if (m_nativeNotify) m_nativeNotify(); else m_queueCv.notify_one(); }
	std::deque<SwitchCommand> m_switchQueue;
	// Pump-owned batch. Swap with the producer and reuse both deque blocks.
	std::deque<SwitchCommand> m_pumpCommands;
	std::vector<SwitchCommand> m_pendingReleases;

	/* Contacts read by name, which the topper does on every frame. Readers only
	 * look here; the pump samples every requested name, so the frame path never
	 * waits on the host. Guarded by m_contactMutex. */
	struct NamedContact {
		bool sampled = false;
		bool closed = false;
	};
	std::mutex m_contactMutex;
	std::map<std::string, NamedContact> m_namedContacts;
	uint64_t m_nextContactSampleMs = 0; // pump thread only
};

} // namespace Kiki
