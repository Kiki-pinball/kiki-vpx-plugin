// license:GPLv3+
//
// KikiRuntime against a stand-in host that admits one caller per lane and
// answers a second one BUSY, as the runtime's host does. The plugin's pump
// claims the status lane on every pass, so whatever the table script asks
// from another thread must not read a collision as the call's answer.
#include "KikiCommon.h"
#include "KikiRuntime.h"

#include <kiki/kiki_runtime.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

namespace fs = std::filesystem;

namespace Kiki {
LPI_IMPLEMENT_CPP;

struct KikiRuntimeLanesTestAccess {
	static bool PumpRunning(const KikiRuntime& runtime) { return runtime.m_pumpRunning.load(); }
	static void NativeV1(KikiRuntime& runtime) { runtime.PrepareNativeV1(); }
	static void Lamp(KikiRuntime& runtime, uint32_t n, uint8_t value) { runtime.RecordNativeLamp(n, value); }
	static void Coil(KikiRuntime& runtime, uint8_t value) { runtime.RecordCoilEvent(7, value, 0); }
};
}

namespace {

int failed = 0;

void Check(bool ok, const char* message)
{
	if (!ok) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		++failed;
	}
}

void IndependentOutputReaders()
{
	using Access = Kiki::KikiRuntimeLanesTestAccess;
	Kiki::KikiRuntime runtime;
	Access::NativeV1(runtime);
	constexpr int last = Kiki::MAX_SYSTEM_LAMPS - 1;
	Access::Lamp(runtime, last, 255);
	Access::Lamp(runtime, 63, 10);
	Access::Lamp(runtime, 64, 22);
	Access::Lamp(runtime, 63, 0);
	auto lamps = runtime.DrainChangedLamps();
	Check(lamps.size() == 2 && lamps[0].number == 64 && lamps[0].value == 22 && lamps[1].number == last,
		"native lamps span blocks, coalesce and drain in address order");
	Access::Lamp(runtime, 64, 0);
	Access::Lamp(runtime, last, 120);
	lamps = runtime.DrainFeedbackChanges().lamps;
	Check(lamps.size() == 1 && lamps[0].number == last && lamps[0].value == 120,
		"slow feedback reads its own net changes");
	lamps = runtime.DrainChangedLamps();
	Check(lamps.size() == 2 && !lamps[0].value && lamps[1].value == 120 &&
		runtime.DrainChangedLamps().empty() && runtime.DrainFeedbackChanges().lamps.empty(),
		"draining feedback leaves script changes intact");

	for (int fast = 0; fast < 2; ++fast) {
		for (int i = 0; i < 5000; ++i) {
			Access::Coil(runtime, 255);
			if (fast) runtime.DrainChangedSolenoids();
			else runtime.DrainFeedbackChanges();
		}
		Access::Coil(runtime, 0);
		const auto table = runtime.DrainChangedSolenoids();
		const auto feedback = runtime.DrainFeedbackChanges().coils;
		Check(!table.empty() && !table.back().value && !feedback.empty() && !feedback.back().value &&
			(fast ? table : feedback).size() == 1, "overflow reconciles the slow reader's final release");
	}
	Access::Lamp(runtime, 0, 1);
	runtime.Stop();
	Check(runtime.DrainChangedLamps().empty() && runtime.DrainFeedbackChanges().lamps.empty(),
		"stop forgets pending native lamp updates");
}

enum Lane : uint32_t { Input = 1, Signals = 2, Audio = 4, Display = 8, Status = 16, Lifecycle = 32, Rules = 128 };

// A call the stand-in answers BUSY a set number of times before it accepts.
struct Scripted {
	std::atomic<int> busy{0};
	std::atomic<int> attempts{0};
	std::atomic<int> accepted{0};

	void Reset(int busyCalls)
	{
		busy = busyCalls;
		attempts = 0;
		accepted = 0;
	}
	bool Busy()
	{
		++attempts;
		int left = busy.load();
		while (left > 0)
			if (busy.compare_exchange_weak(left, left - 1))
				return true;
		return false;
	}
};

struct Fixture {
	std::atomic<uint32_t> lanes{0};
	std::atomic<uint32_t> phase{KIKI_HOST_OPENED};
	std::atomic<uint32_t> machine{KIKI_HOST_RUNNING};
	std::atomic<bool> contactClosed{true};
	std::atomic<int> reloads{0};
	std::atomic<int> failures{0};
	std::atomic<int> switchSets{0};
	std::atomic<int> audioChunks{0};
	std::atomic<int> scriptContactReads{0};
	// How long the stand-in keeps the lane for each busy answer to a reload.
	std::atomic<int> busyReloadMs{0};
	std::thread::id scriptThread;
	std::string openedState;
	Scripted qr, startDiagnostics, eventQueue, probes, reload;
	std::mutex mutex;
	std::condition_variable changed;
	bool parkStatus = false;
	bool statusParked = false;
	bool parkReload = false;
	bool reloadParked = false;
};
Fixture fixture;
int session;

// Mirrors the host's claim: a held lane, or any lane during a lifecycle call,
// is BUSY; a lifecycle call is BUSY while any other lane is held.
class Claim {
public:
	explicit Claim(uint32_t bit) : bit_(bit)
	{
		const uint32_t prior = fixture.lanes.fetch_or(bit);
		if (prior & bit)
			return;
		owner_ = true;
		ok_ = !(prior & Lifecycle) && !(bit == Lifecycle && prior);
	}
	~Claim()
	{
		if (owner_)
			fixture.lanes.fetch_and(~bit_);
	}
	bool ok() const { return ok_; }

private:
	uint32_t bit_;
	bool owner_ = false;
	bool ok_ = false;
};

int32_t RunningCall(uint32_t lane)
{
	Claim claim(lane);
	if (!claim.ok())
		return KIKI_HOST_BUSY;
	return fixture.phase == KIKI_HOST_RUNNING ? KIKI_HOST_OK : KIKI_HOST_WRONG_STATE;
}

int32_t ScriptedCall(uint32_t lane, Scripted& call)
{
	if (call.Busy())
		return KIKI_HOST_BUSY;
	const int32_t status = RunningCall(lane);
	if (status == KIKI_HOST_OK)
		++call.accepted;
	return status;
}

void Park(bool& park, bool& parked)
{
	std::unique_lock<std::mutex> lock(fixture.mutex);
	if (!park)
		return;
	parked = true;
	fixture.changed.notify_all();
	fixture.changed.wait(lock, [&] { return !park; });
	parked = false;
}

void Arm(bool& park)
{
	std::lock_guard<std::mutex> lock(fixture.mutex);
	park = true;
}

bool WaitFor(bool& flag)
{
	std::unique_lock<std::mutex> lock(fixture.mutex);
	return fixture.changed.wait_for(lock, std::chrono::seconds(5), [&] { return flag; });
}

void Release(bool& park)
{
	std::lock_guard<std::mutex> lock(fixture.mutex);
	park = false;
	fixture.changed.notify_all();
}

template<class Predicate> bool Eventually(Predicate predicate)
{
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (std::chrono::steady_clock::now() < deadline) {
		if (predicate())
			return true;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return predicate();
}

// Another thread holding a lane until the test lets go of it.
class LaneHolder {
public:
	explicit LaneHolder(uint32_t lane)
	{
		thread_ = std::thread([this, lane] {
			for (;;) {
				Claim claim(lane);
				if (!claim.ok())
					continue;
				held_ = true;
				while (!release_) {}
				return;
			}
		});
		while (!held_) {}
	}
	~LaneHolder()
	{
		release_ = true;
		thread_.join();
	}

private:
	std::atomic<bool> held_{false};
	std::atomic<bool> release_{false};
	std::thread thread_;
};

struct Installation {
	fs::path root;
	Kiki::KikiRuntimeConfig config;
};

Installation MakeInstallation()
{
	const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
	Installation installation;
	installation.root = fs::temp_directory_path() / ("kiki-runtime-lanes-" + std::to_string(nonce));
	const fs::path image = installation.root / "images" / "fixture-1.0.0";
	for (const char* relative : {"data", "connectivity", "tmp", "var/tmp"})
		fs::create_directories(image / relative);
	std::ofstream(image / "data" / "factory.dat", std::ios::binary) << "factory";
	auto& config = installation.config;
	config.systemId = "fixture";
	config.profileId = "FIXTURE/1.0.0";
	config.installationId = "fixture-1.0.0";
	config.gamePath = (image / "game").string();
	config.sysrootPath = image.string();
	config.statePath = (installation.root / "states" / "fixture-1.0.0").string();
	return installation;
}

void Start(Kiki::KikiRuntime& runtime, const Installation& installation)
{
	fixture.machine = KIKI_HOST_RUNNING;
	fixture.failures = 0;
	fixture.reloads = 0;
	Kiki::KikiRuntimeHost host;
	host.onFailure = [] { ++fixture.failures; };
	host.onAudio = [](Kiki::AudioChunk* chunk) {
		++fixture.audioChunks;
		delete chunk;
	};
	std::string error;
	const auto profile = Kiki::ResolvedProfile::Find(installation.config.profileId, installation.config.systemId);
	const bool started = profile && runtime.Start(installation.config, *profile, host, &error);
	Check(started, ("start: " + error).c_str());
	if (!started)
		std::exit(1);
}

void EditorAndPlayShareSaves(Installation installation)
{
	Kiki::KikiRuntime runtime;
	installation.config.recordScores = false;
	Start(runtime, installation);
	Check(fixture.openedState == installation.config.statePath, "editor play uses installed saves");
	Check(!fs::exists(installation.config.statePath + ".kiki.lock"), "no session lock beside the save folder");
	std::ofstream(fs::path(fixture.openedState) / "data" / "adjustment") << "updated";
	runtime.Stop();
	installation.config.recordScores = true;
	Start(runtime, installation);
	std::string saved;
	std::ifstream(fs::path(fixture.openedState) / "data" / "adjustment") >> saved;
	Check(saved == "updated", "regular play retains adjustments made in the editor");
	runtime.Stop();
}

// The script asks right after Run while the pump is inside its status call.
void RunningWhileThePumpObserves(const Installation& installation)
{
	Arm(fixture.parkStatus);
	Kiki::KikiRuntime runtime;
	Start(runtime, installation);
	Check(WaitFor(fixture.statusParked), "the pump reaches its status call");
	Check(runtime.Running(), "a started game is running while the pump holds the status lane");
	Release(fixture.parkStatus);
	Check(runtime.Running(), "a started game is running");
	runtime.Stop();
	Check(!runtime.Running(), "a stopped game is not running");
}

void FaultIsReportedPromptly(const Installation& installation)
{
	Kiki::KikiRuntime runtime;
	Start(runtime, installation);
	Check(runtime.Running(), "running before the fault");
	Check(runtime.FailureDetail().empty(), "a running game has no failure");
	fixture.machine = KIKI_HOST_FAULTED;
	Check(Eventually([&] { return !runtime.Running(); }), "a faulted game stops running");
	Check(Eventually([] { return fixture.failures.load() == 1; }), "the host hears about the fault once");
	Check(runtime.FailureDetail() == "Guest exited", "the notification can show the host failure before teardown");
	runtime.Stop();
	Check(runtime.FailureDetail().empty(), "a closed session cannot report a stale failure");
}

// A guest that asks to restart is starting, not stopped, at every moment the
// script can look, and the restart is not given up over a busy lane.
void RestartIsStarting(const Installation& installation)
{
	fixture.reload.Reset(2);
	Arm(fixture.parkReload);
	Kiki::KikiRuntime runtime;
	Start(runtime, installation);
	std::atomic<bool> polling{true};
	std::atomic<int> notRunning{0};
	std::thread poller([&] {
		while (polling)
			if (!runtime.Running())
				++notRunning;
	});
	fixture.machine = KIKI_HOST_STOPPED;
	Check(WaitFor(fixture.reloadParked), "the pump restarts the guest after a busy lane");
	Check(fixture.reload.attempts == 3, "the busy reloads are retried");
	Check(runtime.Running(), "a restarting game is running");
	Release(fixture.parkReload);
	Check(Eventually([] { return fixture.reloads.load() == 1; }), "one restart");
	const int chunks = fixture.audioChunks;
	Check(Eventually([&] { return fixture.audioChunks > chunks + 1; }), "the pump works on the restarted guest");
	polling = false;
	poller.join();
	Check(notRunning == 0, "a script read during the restart never reports the game stopped");
	Check(runtime.Running() && fixture.failures == 0, "the restarted game runs");
	runtime.Stop();
}

// A lane that stays busy for longer than a user's call is retried, as on a
// computer under load, does not end the game: the restart waits for it.
void RestartWaitsForABusyLane(const Installation& installation)
{
	fixture.reload.Reset(4);
	fixture.busyReloadMs = 10;
	fixture.reloads = 0;
	Kiki::KikiRuntime runtime;
	Start(runtime, installation);
	fixture.machine = KIKI_HOST_STOPPED;
	Check(Eventually([] { return fixture.reloads.load() == 1; }), "the restart waits for a lane held longer");
	Check(fixture.reload.attempts == 5, "every busy answer is followed by another attempt");
	const int chunks = fixture.audioChunks;
	Check(Eventually([&] { return fixture.audioChunks > chunks + 1; }), "the pump works after the wait");
	Check(runtime.Running() && fixture.failures == 0, "the game was not ended by the busy lane");
	fixture.busyReloadMs = 0;
	runtime.Stop();
}

// What the pump observes after Stop() has asked it to end is not acted on: a
// guest that asks to restart is not booted again, and a fault is not reported.
void NothingAfterStop(const Installation& installation, uint32_t observed)
{
	fixture.reload.Reset(0);
	Kiki::KikiRuntime runtime;
	Start(runtime, installation);
	Arm(fixture.parkStatus);
	Check(WaitFor(fixture.statusParked), "the pump reaches its status call");
	fixture.machine = observed;
	std::thread stopper([&] { runtime.Stop(); });
	Check(Eventually([&] { return !Kiki::KikiRuntimeLanesTestAccess::PumpRunning(runtime); }),
		"Stop() asks the pump to end");
	Release(fixture.parkStatus);
	stopper.join();
	Check(fixture.reload.attempts == 0 && fixture.reloads == 0, "no guest restart after Stop()");
	Check(fixture.failures == 0, "an intentional stop is not reported as a failure");
}

void UserCallsRetryABusyLane(const Installation& installation)
{
	Kiki::KikiRuntime runtime;
	Start(runtime, installation);
	std::string error;
	fixture.qr.Reset(3);
	Check(runtime.QueueQrScan("payload", &error), "a QR scan is not lost to a busy input lane");
	Check(fixture.qr.attempts == 4 && fixture.qr.accepted == 1, "the scan is retried and accepted once");
	fixture.startDiagnostics.Reset(3);
	Kiki::DiagnosticRows rows = runtime.StartDiagnostics();
	Check(!rows.empty() && rows[0].size() > 1 && rows[0][1] == KIKI_STATUS_OK &&
		fixture.startDiagnostics.attempts >= 4 && fixture.startDiagnostics.accepted == 1,
		"start diagnostics are retried, not reported busy");
	fixture.eventQueue.Reset(3);
	rows = runtime.EventQueueDiagnostics();
	Check(!rows.empty() && rows[0].size() > 1 && rows[0][1] == KIKI_STATUS_OK &&
		fixture.eventQueue.attempts >= 4 && fixture.eventQueue.accepted == 1,
		"event queue diagnostics are retried, not reported busy");
	fixture.probes.Reset(3);
	const std::vector<int> probe = runtime.ProfileProbe("tag");
	Check(probe.size() > 1 && probe[1] == KIKI_STATUS_OK && fixture.probes.attempts >= 4 &&
		fixture.probes.accepted == 1, "profile probes are retried, not reported busy");
	runtime.Stop();
}

// The topper reads named contacts on every frame: only the first read of a
// name reaches the host, the pump keeps the value current.
void NamedContactsComeFromThePump(const Installation& installation)
{
	fixture.contactClosed = true;
	fixture.scriptContactReads = 0;
	Kiki::KikiRuntime runtime;
	Start(runtime, installation);
	// The first reads may find the lane busy; the pump samples the name soon after.
	Check(Eventually([&] { return runtime.RuntimeSwitchStateId("C9"); }), "a closed contact reads closed");
	const int reads = fixture.scriptContactReads;
	Check(reads >= 1, "an unsampled name asks the host from the reader's thread");
	for (int frame = 0; frame < 100; ++frame)
		Check(runtime.RuntimeSwitchStateId("C9"), "a sampled closed contact reads closed");
	fixture.contactClosed = false;
	Check(Eventually([&] { return !runtime.RuntimeSwitchStateId("C9"); }), "the pump samples the contact again");
	Check(fixture.scriptContactReads == reads, "reads of a sampled name do not call the host");
	{
		LaneHolder holder(Status);
		Check(!runtime.RuntimeSwitchStateId("C9"), "a busy status lane keeps the sampled value");
	}
	runtime.Stop();
}

void PumpWorksWhileStatusIsHeld(const Installation& installation)
{
	Kiki::KikiRuntime runtime;
	Start(runtime, installation);
	{
		LaneHolder holder(Status);
		const int switches = fixture.switchSets;
		const int chunks = fixture.audioChunks;
		runtime.QueueSwitch(5, true);
		Check(Eventually([&] { return fixture.switchSets > switches; }), "switches reach the host");
		Check(Eventually([&] { return fixture.audioChunks > chunks + 2; }), "audio keeps flowing");
		Check(runtime.Running(), "running while another thread holds the status lane");
	}
	runtime.Stop();
}

template<class T> int32_t Snapshot(int32_t status, void* destination, uint32_t bytes)
{
	if (status != KIKI_HOST_OK)
		return status;
	if (!destination || bytes != sizeof(T))
		return KIKI_HOST_INVALID;
	T record{};
	record.struct_size = sizeof(T);
	std::memcpy(destination, &record, sizeof(T));
	return KIKI_HOST_OK;
}

} // namespace

extern "C" {

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_get_identity(kiki_host_identity* result)
{
	result->library = KIKI_HOST_LIBRARY_NAME;
	result->build = KIKI_HOST_BUILD_ID;
	result->profiles = 1;
	return KIKI_HOST_OK;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_resolve_rom(const char*, const char*, kiki_host_profile*)
{
	return KIKI_HOST_NOT_FOUND;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_find_profile(const char*, const char* profile_id, kiki_host_profile* result)
{
	if (!profile_id || std::strcmp(profile_id, "FIXTURE/1.0.0"))
		return KIKI_HOST_INVALID;
	result->formats = 1;
	result->system_id = "fixture";
	result->profile_id = "FIXTURE/1.0.0";
	result->capabilities = KIKI_HOST_CAP_REALTIME_SWITCH | KIKI_HOST_CAP_CPU_FRAME | KIKI_HOST_CAP_AUDIO_S16 |
		KIKI_HOST_CAP_SIGNALS | KIKI_HOST_CAP_PAUSE;
	return KIKI_HOST_OK;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_open(const kiki_host_options* options, kiki_host_session** result)
{
	fixture.openedState = options->state_path ? options->state_path : "";
	fixture.lanes = 0;
	fixture.phase = KIKI_HOST_OPENED;
	*result = reinterpret_cast<kiki_host_session*>(&session);
	return KIKI_HOST_OK;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_start(kiki_host_session*)
{
	Claim claim(Lifecycle);
	if (!claim.ok())
		return KIKI_HOST_BUSY;
	fixture.phase = KIKI_HOST_RUNNING;
	return KIKI_HOST_OK;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_get_status(kiki_host_session*, kiki_host_status* result)
{
	Claim claim(Status);
	if (!claim.ok()) {
		if (fixture.phase != KIKI_HOST_STARTING)
			return KIKI_HOST_BUSY;
		result->state = KIKI_HOST_STARTING;
		return KIKI_HOST_OK;
	}
	Park(fixture.parkStatus, fixture.statusParked);
	const uint32_t phase = fixture.phase;
	result->state = phase == KIKI_HOST_RUNNING ? fixture.machine.load() : phase;
	result->error = result->state == KIKI_HOST_FAULTED ? "Guest exited" : nullptr;
	return KIKI_HOST_OK;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_stop(kiki_host_session*)
{
	Claim claim(Lifecycle);
	if (!claim.ok())
		return KIKI_HOST_BUSY;
	fixture.phase = KIKI_HOST_STOPPED;
	return KIKI_HOST_OK;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_destroy(kiki_host_session*)
{
	return fixture.phase == KIKI_HOST_STOPPED && !fixture.lanes ? KIKI_HOST_OK : KIKI_HOST_BUSY;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_reload(kiki_host_session*)
{
	Claim claim(Lifecycle);
	if (!claim.ok())
		return KIKI_HOST_BUSY;
	if (fixture.reload.Busy()) {
		if (const int held = fixture.busyReloadMs)
			std::this_thread::sleep_for(std::chrono::milliseconds(held));
		return KIKI_HOST_BUSY;
	}
	if (fixture.phase != KIKI_HOST_RUNNING || fixture.machine != KIKI_HOST_STOPPED)
		return KIKI_HOST_WRONG_STATE;
	fixture.phase = KIKI_HOST_STARTING;
	Park(fixture.parkReload, fixture.reloadParked);
	fixture.machine = KIKI_HOST_RUNNING;
	fixture.phase = KIKI_HOST_RUNNING;
	++fixture.reloads;
	return KIKI_HOST_OK;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_get_display(kiki_host_session*, uint32_t, kiki_host_frame*)
{
	const int32_t status = RunningCall(Display);
	return status == KIKI_HOST_OK ? KIKI_HOST_END : status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_read_frame(kiki_host_session*, uint32_t, uint64_t, void*, uint32_t,
	kiki_host_frame*)
{
	const int32_t status = RunningCall(Display);
	return status == KIKI_HOST_OK ? KIKI_HOST_END : status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_get_audio_format(kiki_host_session*, kiki_host_audio*)
{
	const int32_t status = RunningCall(Audio);
	return status == KIKI_HOST_OK ? KIKI_HOST_END : status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_read_audio(kiki_host_session*, void*, uint32_t, kiki_host_audio*)
{
	const int32_t status = RunningCall(Audio);
	return status == KIKI_HOST_OK ? KIKI_HOST_END : status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_audio_stats(kiki_host_session*, void*, uint32_t)
{
	const int32_t status = RunningCall(Audio);
	return status == KIKI_HOST_OK ? KIKI_HOST_END : status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_read_signals(kiki_host_session*, void*, uint32_t, uint32_t, uint32_t* count)
{
	*count = 0;
	return RunningCall(Signals);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_coils(kiki_host_session*, void*, uint32_t, uint32_t, uint32_t* used)
{
	*used = 0;
	return RunningCall(Signals);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_levels(kiki_host_session*, uint64_t, void*, uint32_t, void*, uint32_t,
	void*, uint32_t)
{
	const int32_t status = RunningCall(Signals);
	return status == KIKI_HOST_OK ? KIKI_HOST_END : status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_set_switch(kiki_host_session*, uint32_t, uint32_t)
{
	const int32_t status = RunningCall(Input);
	if (status == KIKI_HOST_OK)
		++fixture.switchSets;
	return status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_set_switch_id(kiki_host_session*, const char*, uint32_t)
{
	return RunningCall(Input);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_set_switch_batch(kiki_host_session*, const void*, uint32_t)
{
	return RunningCall(Input);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_set_paused(kiki_host_session*, uint32_t)
{
	return RunningCall(Input);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_switch_rule(kiki_host_session*, uint32_t, uint32_t, uint32_t* permission)
{
	*permission = 1;
	return RunningCall(Rules);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_queue_qr(kiki_host_session*, const char*)
{
	return ScriptedCall(Input, fixture.qr);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_switch_diagnostics(kiki_host_session*, const char*,
	void* destination, uint32_t bytes)
{
	if (std::this_thread::get_id() == fixture.scriptThread)
		++fixture.scriptContactReads;
	const int32_t status = Snapshot<kiki_switch_diagnostics_t>(RunningCall(Status), destination, bytes);
	if (status == KIKI_HOST_OK)
		static_cast<kiki_switch_diagnostics_t*>(destination)->visible_closed = fixture.contactClosed ? 1 : 0;
	return status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_startup_status(kiki_host_session*, void*, uint32_t)
{
	const int32_t status = RunningCall(Status);
	return status == KIKI_HOST_OK ? KIKI_HOST_END : status;
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_start_diagnostics(kiki_host_session*, void* destination,
	uint32_t bytes)
{
	return Snapshot<kiki_runtime_start_diagnostics_t>(ScriptedCall(Status, fixture.startDiagnostics), destination,
		bytes);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_event_queue_diagnostics(kiki_host_session*, void* destination,
	uint32_t bytes)
{
	return Snapshot<kiki_runtime_event_queue_diagnostics_t>(ScriptedCall(Status, fixture.eventQueue), destination,
		bytes);
}

KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_spike_profile_probes(kiki_host_session*, void* destination,
	uint32_t bytes)
{
	return Snapshot<kiki_runtime_profile_probe_diagnostics_t>(ScriptedCall(Status, fixture.probes), destination,
		bytes);
}

} // extern "C"

int main()
{
	IndependentOutputReaders();
	fixture.scriptThread = std::this_thread::get_id();
	const Installation installation = MakeInstallation();
	EditorAndPlayShareSaves(installation);
	RunningWhileThePumpObserves(installation);
	FaultIsReportedPromptly(installation);
	RestartIsStarting(installation);
	RestartWaitsForABusyLane(installation);
	NothingAfterStop(installation, KIKI_HOST_STOPPED);
	NothingAfterStop(installation, KIKI_HOST_FAULTED);
	UserCallsRetryABusyLane(installation);
	NamedContactsComeFromThePump(installation);
	PumpWorksWhileStatusIsHeld(installation);
	std::error_code ignored;
	fs::remove_all(installation.root, ignored);
	if (failed)
		return 1;
	std::puts("runtime lanes: ok");
	return 0;
}
