// license:GPLv3+
#include "KikiCommon.h"
#include "KikiRuntime.h"

#include <cstdio>
#include <cstdlib>

namespace Kiki {
LPI_IMPLEMENT_CPP;

struct KikiRuntimeFeedbackTestAccess {
	static void Levels(KikiRuntime& runtime, uint8_t closed, uint8_t lamp, uint8_t gi)
	{
		std::lock_guard<std::mutex> lock(runtime.m_stateMutex);
		runtime.m_switchState[71] = closed;
		runtime.m_lampState[23] = lamp;
		runtime.m_giState[2] = gi;
	}
	static bool Gi(KikiRuntime& runtime, uint32_t id, uint8_t value)
	{
		std::lock_guard<std::mutex> lock(runtime.m_stateMutex);
		if (id >= sizeof(runtime.m_giState))
			return false;
		runtime.m_giState[id] = value;
		return true;
	}
	static void Coil(KikiRuntime& runtime, uint32_t id, uint32_t value, uint32_t duration = 0)
	{
		std::lock_guard<std::mutex> lock(runtime.m_stateMutex);
		runtime.RecordCoilEvent(id, value, duration);
	}
	static void Boot(KikiRuntime& runtime, const char* profile)
	{
		runtime.m_config.systemId = "spike2";
		runtime.m_config.profileId = profile;
		runtime.m_config.showStartupMessages = false;
		runtime.ResetLaunchStartup();
	}
	static void Observe(KikiRuntime& runtime, const kiki_runtime_startup_status_t& snapshot)
	{
		runtime.ObserveLaunchStartup(KIKI_STATUS_OK, snapshot);
	}
	static void MinPulse(KikiRuntime& runtime, int ms) { runtime.m_config.coilMinPulseMs = ms; }
};
}

namespace {
void Check(bool condition, const char* message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}
bool Is(const std::vector<Kiki::OutputChange>& changes, int number, int value)
{
	return changes.size() == 1 && changes[0].number == number && changes[0].value == value;
}
bool Empty(const Kiki::FeedbackChanges& changes)
{
	return changes.switches.empty() && changes.lamps.empty() && changes.gi.empty() && changes.coils.empty();
}
}

int main()
{
	using Access = Kiki::KikiRuntimeFeedbackTestAccess;
	{
		Kiki::KikiRuntime game;
		Access::Boot(game, "DUNGEONS_AND_DRAGONS_LE/1.11.0");
		game.SetCoilEventsEnabled(true);
		kiki_runtime_startup_status_t boot{};
		boot.struct_size = sizeof(boot);
		boot.status_version = KIKI_STARTUP_STATUS_VERSION;
		boot.runtime_instance_id = boot.session_generation = boot.reinitialization_generation = 1;
		boot.required_roots = 1;
		for (auto state : { KIKI_STARTUP_INITIALIZING, KIKI_STARTUP_UNKNOWN, KIKI_STARTUP_COMPLETE }) {
			boot.status = state;
			Access::Observe(game, boot); // even COMPLETE is invalid with no completed root
			Access::Coil(game, 1, 255, 40);
			Access::Coil(game, 2, 255, 40);
		}
		Check(!game.Solenoid(1) && !game.Solenoid(2) && game.DrainCoilEvents().empty() &&
		      game.DrainChangedSolenoids().empty() && Empty(game.DrainFeedbackChanges()), "loader cannot serve or plunge");
		Access::Coil(game, 3, 255, 40);
		Check(Is(game.DrainChangedSolenoids(), 3, 255), "other mechanisms remain active during boot");
		boot.entered_roots = boot.completed_roots = 1;
		Access::Observe(game, boot);
		Check(game.DrainChangedSolenoids().empty(), "completion never replays startup pulses");
		Access::Coil(game, 1, 255, 40);
		Access::Coil(game, 2, 255, 40);
		Check(game.DrainChangedSolenoids().size() == 2, "fresh launches work before any Start press");
		Access::Boot(game, "OTHER/1.11.0");
		Access::Coil(game, 1, 255, 40);
		Check(Is(game.DrainChangedSolenoids(), 1, 255), "other games retain their own coil mappings");
	}
	Kiki::KikiRuntime runtime;
	Check(Empty(runtime.DrainFeedbackChanges()), "new session has no phantom events");
	Access::Levels(runtime, 1, 128, 255);
	Check(Is(runtime.DrainChangedLamps(), 23, 128), "table receives lamp level");
	Check(Is(runtime.DrainChangedGI(), 2, 255), "table receives GI level");
	auto feedback = runtime.DrainFeedbackChanges();
	Check(Is(feedback.switches, 71, 1) && Is(feedback.lamps, 23, 128) && Is(feedback.gi, 2, 255),
		"table drains cannot consume feedback; manual IDs and levels survive");
	Check(Empty(runtime.DrainFeedbackChanges()), "unchanged levels do not repeat");
	Access::Levels(runtime, 0, 0, 0);
	feedback = runtime.DrainFeedbackChanges();
	Check(Is(feedback.switches, 71, 0) && Is(feedback.lamps, 23, 0) && Is(feedback.gi, 2, 0),
		"feedback publishes releases");
	Check(Is(runtime.DrainChangedLamps(), 23, 0) && Is(runtime.DrainChangedGI(), 2, 0),
		"feedback drains cannot consume table changes");

	// Switch/lamp/GI feedback is sampled state, like VPX's polling consumer.
	Access::Levels(runtime, 1, 255, 255);
	Access::Levels(runtime, 0, 0, 0);
	Check(Empty(runtime.DrainFeedbackChanges()), "state polling coalesces transitions within one tick");

	// Sparse manual IDs must survive every GI consumer, including above 255.
	for (const uint32_t id : {281u, 1023u}) {
		Check(Access::Gi(runtime, id, 192), "sparse GI manual ID fits the output state");
		const auto levels = runtime.GIStrings();
		Check(runtime.GI(int(id)) == 192 && levels.size() > id && levels[id] == 192,
			"sparse GI level is visible in scalar and full snapshots");
		Check(Is(runtime.DrainChangedGI(), int(id), 192), "table receives sparse GI level");
		Check(Is(runtime.DrainFeedbackChanges().gi, int(id), 192),
			"table drain cannot consume sparse GI feedback");
		Check(runtime.DrainChangedGI().empty() && Empty(runtime.DrainFeedbackChanges()),
			"unchanged sparse GI does not repeat");
		Check(Access::Gi(runtime, id, 0), "sparse GI release fits the output state");
		Check(Is(runtime.DrainFeedbackChanges().gi, int(id), 0) &&
			Is(runtime.DrainChangedGI(), int(id), 0) && runtime.GI(int(id)) == 0,
			"feedback drains cannot consume sparse GI releases");
	}
	Check(Access::Gi(runtime, 281, 96), "sparse GI can be active at shutdown");
	runtime.Stop();
	Check(runtime.GI(281) == 0 && runtime.DrainChangedGI().empty() &&
		Empty(runtime.DrainFeedbackChanges()), "stop clears sparse GI state and pending changes");
	Check(Access::Gi(runtime, 281, 96) && Is(runtime.DrainChangedGI(), 281, 96) &&
		Is(runtime.DrainFeedbackChanges().gi, 281, 96), "next session republishes sparse GI");
	runtime.Stop();

	Access::MinPulse(runtime, 30);
	Access::Coil(runtime, 7, 255, 1);
	Access::Coil(runtime, 7, 0);
	Check(runtime.DrainChangedSolenoids().empty() && runtime.DrainFeedbackChanges().coils.empty(),
		"boot self-test filtering agrees for table and feedback");
	for (const int value : {255, 255, 0})
		Access::Coil(runtime, 7, value, value ? 40 : 0);
	const auto tableCoils = runtime.DrainChangedSolenoids();
	feedback = runtime.DrainFeedbackChanges();
	Check(tableCoils.size() == 3 && feedback.coils.size() == 3, "both consumers retain repeated coil impulses");
	for (size_t i = 0; i < tableCoils.size(); ++i)
		Check(tableCoils[i].number == feedback.coils[i].number && tableCoils[i].value == feedback.coils[i].value,
			"coil event order and values agree");
	Access::Coil(runtime, 8, 255);
	Check(Is(runtime.DrainFeedbackChanges().coils, 8, 255) && Is(runtime.DrainChangedSolenoids(), 8, 255),
		"feedback can drain coils first without starving the table");

	runtime.Stop();
	Check(Empty(runtime.DrainFeedbackChanges()), "stop clears pending feedback and snapshots");
	Access::Levels(runtime, 1, 128, 255);
	feedback = runtime.DrainFeedbackChanges();
	Check(Is(feedback.switches, 71, 1) && Is(feedback.lamps, 23, 128) && Is(feedback.gi, 2, 255),
		"next session republishes the same levels");
	Access::Coil(runtime, 8, 255);
	Check(Is(runtime.DrainFeedbackChanges().coils, 8, 255), "next session republishes the same coil");
	runtime.Stop();

	// Stall only the script reader. Its lost release must be recovered even
	// when the independent feedback consumer never misses a tick.
	Access::Coil(runtime, 8, 255);
	runtime.DrainChangedSolenoids();
	for (int i = 0; i < 5000; ++i) {
		Access::Coil(runtime, 7, 255, 40);
		runtime.DrainFeedbackChanges();
	}
	Access::Coil(runtime, 7, 0);
	const auto recovered = runtime.DrainChangedSolenoids();
	Check(!recovered.empty() && recovered.back().number == 7 && recovered.back().value == 0,
		"script overflow recovers final off");
	int releases = 0;
	for (const auto& event : recovered) {
		Check(event.number == 7, "script recovery leaves unrelated held coils alone");
		if (!event.value) ++releases;
	}
	Check(releases == 1 && runtime.DrainChangedSolenoids().empty(), "script recovers once");
	Check(Is(runtime.DrainFeedbackChanges().coils, 7, 0), "independent feedback keeps its release");
	runtime.Stop();
	Check(runtime.DrainChangedSolenoids().empty(), "stop clears the script level snapshot");

	// A stalled main thread must not leave a DOF coil energized after the
	// bounded queue fills. The table continues draining independently here.
	Access::Coil(runtime, 8, 255);
	runtime.DrainFeedbackChanges();
	runtime.DrainChangedSolenoids();
	for (int i = 0; i < 5000; ++i) {
		Access::Coil(runtime, 7, 255, 40);
		runtime.DrainChangedSolenoids();
	}
	Access::Coil(runtime, 7, 0);
	feedback = runtime.DrainFeedbackChanges();
	Check(!feedback.coils.empty() && feedback.coils.back().number == 7 && feedback.coils.back().value == 0,
		"feedback overflow must recover the final coil release");
	Check(Is(runtime.DrainChangedSolenoids(), 7, 0), "feedback overflow leaves table delivery independent");
	Check(Empty(runtime.DrainFeedbackChanges()), "overflow recovery drains once");
	for (const auto& event : feedback.coils)
		Check(event.number != 8, "overflow recovery does not retrigger an unchanged held coil");
	runtime.Stop();
	Check(Empty(runtime.DrainFeedbackChanges()), "stop clears overflow recovery state without phantom releases");
	Access::Coil(runtime, 7, 255);
	Check(Is(runtime.DrainFeedbackChanges().coils, 7, 255), "new session after overflow delivers normally");
	std::puts("Feedback isolation, levels, repeated impulses, filtering, reset and overflow passed");
}
