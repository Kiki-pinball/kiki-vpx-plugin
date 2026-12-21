// license:GPLv3+
void StreamCases()
{
	Kiki::KikiRuntime r;
	Check(!r.CoilEventsEnabled(), "legacy tables do not opt in");
	Access::Event(r, 0, 200, 15);
	Check(r.DrainCoilEvents().empty() && r.DrainChangedSolenoids().empty(), "disabled stream and legacy 30ms filtering");
	r.SetCoilEventsEnabled(true);
	auto events = r.DrainCoilEvents();
	Check(events.size() == 1 && events[0].number == 0 && events[0].value == 200 && events[0].flags == 1,
		"mid-session enable reports raw current level as resync");
	Access::Event(r, 5, 255, 19);
	Access::Event(r, 5, 200, 15);
	r.SetCoilEventsEnabled(true);
	Access::Event(r, 5, 200, 15);
	Access::Event(r, 5, 0);
	events = r.DrainCoilEvents();
	Check(events.size() == 4 && events[0].durationMs == 19 && events[1].durationMs == 15 &&
		events[2].value == 200 && events[3].value == 0 && events[0].flags == 0, "short sling pulses, repeats, durations, off and idempotent enable");
	Check(r.DrainChangedSolenoids().empty() && r.DrainFeedbackChanges().coils.empty(), "raw events do not change legacy or DOF filtering");
	Access::Event(r, 511, 255, UINT32_MAX);
	Access::Event(r, 511, 48);
	Access::Event(r, 511, 0);
	Check(r.DrainFeedbackChanges().coils.size() == 3 && r.DrainChangedSolenoids().size() == 3,
		"independent legacy and feedback queues");
	events = r.DrainCoilEvents();
	Check(events.size() == 3 && events[0].number == 511 && events[0].durationMs == UINT32_MAX &&
		events[1].value == 48 && events[1].durationMs == 0 && events[2].value == 0, "all IDs and explicit kick/hold/off survive other drains");
	Check(r.DrainCoilEvents().empty(), "draining does not replay");
	for (int i = 0; i < 4097; ++i) Access::Event(r, 5, 255, 19);
	Access::Event(r, 5, 0);
	Access::Event(r, 511, 80, 15);
	events = r.DrainCoilEvents();
	Check(r.CoilEventDrops() == 4099 && events.size() == 3, "bounded stream counts discarded records");
	for (const auto& e : events)
		Check(e.flags == 1 && e.durationMs == 0 && (e.number != 5 || e.value == 0) &&
			(e.number != 511 || e.value == 80), "overflow replaces history with raw levels including lost off");
	Access::Event(r, 5, 255, 19);
	Check(r.DrainCoilEvents()[0].flags == 0, "normal pulses resume after recovery");
	Access::Event(r, 5, 255, 19);
	Access::Restart(r);
	Access::Event(r, 5, 200, 15);
	events = r.DrainCoilEvents();
	Check(events.size() == 4 && events[0].flags == 1 && events[1].value == 0 &&
		events[3].flags == 0 && events[3].value == 200 && r.CoilEventDrops() == 0,
		"restart discards pending history, releases old outputs before new events, retains subscription");
	Access::Restart(r);
	for (int i = 0; i < 4097; ++i) Access::Event(r, 5, 200, 15);
	events = r.DrainCoilEvents();
	Check(events.size() == 3 && events[2].number == 511 && events[2].value == 0,
		"overflow immediately after restart still releases old held outputs");
	r.Stop();
	events = r.DrainCoilEvents();
	Check(r.CoilEventsEnabled() && events.size() == 3 && r.CoilEventDrops() == 0, "Stop preserves subscription and emits off resync for Stop/Run");
	for (const auto& e : events)
		Check(e.flags == 1 && e.value == 0, "Stop cannot leave a callback's held mechanism energized");
	Access::Event(r, 5, 200, 15);
	Check(r.DrainCoilEvents().size() == 1, "next session retains opt-in");
	r.SetCoilEventsEnabled(false);
	Access::Event(r, 5, 0);
	Check(r.DrainCoilEvents().empty(), "disable stops collection");
}
