# Physical table mechanics and lighting

Use this guide when converting a table or reviewing an existing integration.
For the ordered script changes for a new or existing table, begin with
[Create or convert a table](table-script.md#create-or-convert-a-table).
The factory manual and exact machine profile define device identity. The current
[controller guide](table-script.md) defines Kiki's API. Modern VPW examples define
the preferred physical implementation; they do not supply another game's switch
numbers, coil numbers, or Kiki startup and lighting code.

Humans and AI should record the targeted plugin/loader revision, table and
profile identity, required objects/assets, mapping and event owners before
editing. Finish each changed subsystem with a concrete result and evidence:
static checks, observed service behavior, observed gameplay, or unrun tests.
Do not promote an example, source inspection or an old user report into a fresh
playtest. Keep table-specific measurements and missing dependencies beside the table.

## Reference selection

Inspect the actual source, not just a filename or quoted conversation:

- **VPW ROM Example Table:** use the newest author-supplied/current example for
  mechanical construction, physics, sound and animation patterns. Read `ZINI`
  (initialization), `ZDRN` (physical trough) and `ZVUK` (VUKs/kickers), plus the
  physics sections relevant to the source table. The reviewed v1.7
  `ROM_example_table.vbs` has SHA-256
  `b28b01816736ef89862a50bdf4d4a20909410aa566f2d95ed118c66e4777edcd`.
  It seeds six trough balls and a captive ball once, advances occupied kickers
  into vacancies, and retains each VUK's `ActiveBall` for ejection. This identifies
  the reviewed reference, not a permanent pin on the newest example.
- **Kiki non-VLM lighting:** inspect the newest available King Kong Kiki table,
  record its version/hash, and extract its embedded script. The reviewed local
  `King-Kong-v1.81.vpx` uses one reader per output queue, cached channel levels,
  dirty updates, `State = level / 255` and associated primitive illumination.
  Treat its device mapping and gains as table-specific. Do not transplant its
  error suppression, unused prototype routines or missing art/mechs as a general
  requirement. Availability of a newer reference must be checked each time.

Keep author-owned reference tables/scripts outside the repository. Record exact
versions, hashes, sections and paths in the local port notes; do not package their
payloads. If a requested reference is unavailable, report that gap and continue
only with explicitly identified evidence. A banner or attachment excerpt is not
the complete implementation.

## Physics and sound package integration

Preserve an existing coherent package before considering replacement. Record its
source/version/hash, reuse terms, classes/math helpers, initialization order,
flipper/trigger geometry, collection flags, timer rates and sound asset names.
Missing classes, calibration curves or recordings are concrete dependencies;
neither this plugin nor a callback example supplies a full physics/audio package.

The ROM owns flipper and powered-mechanism actuation. Forward cabinet keys through
the loader and call the selected physics activation/release helpers from the
verified coil owner. Do not also move a flipper directly from a key handler.
Retain polarity/live-catch/collision processing, one velocity tracker and the
package's rolling/ramp updates. Ball enumeration indices, persistent ball IDs and
allocated ramp-occupancy slots are different indexing contracts; size each from
the actual installed population, including captive balls where applicable.

Merge collection and individual handlers deliberately. Each physical contact
should reach its switch, damping, animation and audio owners once; suppressing
individual events can remove scoring, while overlapping handlers can double
damping or sound. Keep `ActiveBall` use inside ball events; delayed work needs
its own valid ball reference or static sound anchor.

Keep mechanical samples separate from ROM music/callouts. Inspect `SoundFX` and
DOF routing inside helpers before adding explicit feedback for the same actuation.
Verify all literal and generated sample names, positional anchors, loop stop
conditions and reset/exit cleanup. Test empty/occupied devices, low/high impact,
held/released flippers and multiball. Mock callback tests do not validate assets,
physical calibration or audible results.

## Ball lifetime: saved balls, preserved through play

Prefer Ball objects placed and saved in the VPX editor, including separate
captive balls. Verify the selected VPX build and editing tools preserve them.
When saved balls cannot be used, document why and create the installed set once
in cold table initialization as a compatibility fallback. Never seed duplicates
alongside saved balls. Keep their objects alive for the table session. Normal
drains, serves, ball saves, locks, VUKs, scoops, subways, multiball and machine
restarts must neither destroy a ball nor create a replacement. Eject the actual
occupied ball only when its mapped firmware coil fires. An empty device can
produce a mechanical sound, but must not conjure a ball or switch occupancy.

Do not use virtual-ball helpers such as `cvpmTrough`, `cvpmBallStack` or a
`cvpmSaucer` implementation that destroys and recreates balls for new conversions.
Inspect helper semantics rather than assuming a familiar VPM API preserves ball
identity. Existing ports using them need an explicit migration finding. Retain
unrelated physics/animation helpers that do preserve the ball objects.

Ball creation in cold table initialization is only that documented fallback.
Creation inside a Start, drain, coil, timer, restart or recovery handler is a
review finding. Any author-requested diagnostic exception must remain separate
from gameplay and be disclosed. Do not add a hidden 'repair ball count' path.

## Troughs and drains

1. Inspect the actual walls, slopes, entrance, six/eight/etc. physical positions,
   exit path, jam opto and shooter lane. Record both installed ball count and
   separate captive-ball count. Object numbering alone is not the physical order.
2. Place saved balls in their physical starting positions; if using the documented
   compatibility fallback, seed them in cold table initialization only.
   Drive each switch from its kicker's `Hit`/`UnHit` or verified occupancy;
   on an explicit controller Stop/Run restart, resend that current state without
   reseeding balls. See the controller guide's
   [restart distinction](table-script.md#3-add-the-script-or-merge-it-into-the-existing-handlers).
3. Use a real timer item for staged progression. Before a transfer, require an
   occupied source and empty destination; use `.Kick` to advance the existing
   ball along the modeled trough. The VPW/King Kong 300 ms timer and kick values
   are starting points, not universal constants. Preserve event rearming, avoid
   two balls targeting the same vacancy while a transfer is in flight, and check
   that the timer cannot deadlock the last drain ball.
4. Map the trough coil to the exit-nearest occupied kicker. Let the ball traverse
   a real jam sensor and enter the shooter lane. Do not synthesize a jam pulse
   just because the coil fired. Distinguish a non-catching trigger from an exit
   kicker; a sensor must not accidentally trap a served ball.
5. Draining balls fall or roll into the physical entrance and advance toward the
   available position. Add missing geometry/sensors with `vpxtool` or the editor.
   Do not replace missing geometry with delete/create or position teleportation.

## VUKs, scoops, locks and subways

Model the real entrance/hole, floor, walls and exit elevation so the ball actually
falls into the device. In `Hit`, retain `ActiveBall` and assert the associated
switch; clear the reference and switch when the ball leaves. Keep one reference
per independently occupied device. A multiball lock needs actual storage capacity
and an ordered release path, not a counter plus a replacement-ball factory.

On the mapped coil edge, kick the captured ball or apply the calibrated horizontal
and vertical velocity to the retained ball. The VPW `ZVUK` example uses a small
clearance lift and `VelX`, `VelY`, `VelZ`; its lift clears collision geometry and
is not permission to teleport a ball to a distant exit. Verify capture/frozen-ball
semantics for the chosen kicker before using velocity-only ejection. Retain
physical switch occupancy until the ball leaves; a coil command is not proof of
ejection. Magnets retain/release existing balls on their actual energized state.

Record provisional travel times, directions, switch polarity and limits for motor
mechanisms. Never present timed synthetic feedback as verified physical behavior.
Do not inject runtime-owned virtual completion switches from the table.

## Targets, bumpers and spinners

Start with the device ledger and actual editor objects, including hit flags and
collection event delivery. Distinguish physical contact from actuation: a switch
reports the ball or target state, while the ROM output drives an active mechanism.
Use one handler chain per event, retaining physics, scoring contact, animation
and mechanical audio. The following are integration contracts, not calibrated
geometry or a bundled target-physics package.

| Device | Contact and actuation contract | Acceptance |
| --- | --- | --- |
| Momentary standup or rollover | Report the verified hit with `Controller.PulseSwitch`; preserve its contact physics and one sound owner. Use a held contact instead when the real switch stays closed. | Service sees a hit and release, including rapid repeat hits; no duplicate scoring contact from a collection. |
| Drop target / bank | Drive the switch from actual target down/up state with verified polarity. Reset through the mapped ROM coil and existing target reset helper; publish the reset contact state when the target physically resets. | Individual drops, full bank, reset while down, partial/interrupted reset and startup with a down target. |
| Bumper / active sling | Preserve switch sensing separately from the coil-driven impulse and sound. Inspect native force plus any scripted force so actuation is not applied twice. | Contact with output disabled, energized actuation, held/repeated commands, grazing contacts and one sound per intended event. |
| Spinner | Report each real `_Spin` event using the mapped momentary contact. Preserve direction/animation and one sound per valid spin. | Slow single turns and fast bursts; compare physical events with service response without adding timer-generated hits. |
| Passive gate | Ball contact and passive collision supply movement; a visual animation is not a coil output. | Passage and rollback with unchanged ball identity. |
| Powered gate / diverter | Apply the verified output semantics to one mechanism state. A pulse is not automatically a toggle; obtain the latch/hold contract first. | Rest, energized, intermediate travel, release/reset and balls approaching from each valid route. |

For simultaneous balls in a held sensor, do not unconditionally clear its switch
on the first `UnHit`. Recompute physical occupancy (for example `BallCntOver > 0`
where that object supports it) or use a verified per-ball contact registry. Check
the event timing in the targeted VPX build. Report both open and closed host-owned
contacts after startup settling and an explicit controller Stop/Run reset; a
retained target or ball may not generate a new Hit. Keep runtime-owned feedback
out of that replay. Do not use elapsed time or a coil command as proof of arrival.

## Motors, magnets and sensor-driven toys

Reuse verified hardware behavior by default when the controller family and command
protocol match. The new table supplies wiring, polarity, limits and geometry; do
not repeat firmware analysis solely because the title changed. Establish a concrete
missing contract before adding an emulator exception or table-specific workaround.

Hardware behavior belongs in the [SPIKE 2 implementation](https://github.com/Kiki-pinball/kiki/tree/main/systems/spike2). Do not copy wire-protocol descriptions into this guide or table scripts.
The [controller guide](table-script.md) owns plugin APIs, including
[simultaneous sensor inputs](table-script.md#simultaneous-sensor-inputs).

| Physical family | Table-author responsibility |
| --- | --- |
| Pulse/hold linkage | Apply commands to jaw, finger, gate or kicker geometry; report host-owned arrival/contact when it occurs. Preserve hold/release/flick sequences and repeated impulses. |
| Magnet | Use level-sensitive callbacks where force depends on PWM; act on real nearby balls and release on de-energization. A DOF event is not ball physics. |
| Continuous cam | Follow full homing revolutions and endpoint dwell. A refresh does not imply a direction change. X-Men exposed the failure of clamping at the first endpoint. |
| Stepper / encoder / servo | Preserve signed position and output family. Map coordinates to measured or explicitly provisional geometry. Verify home, intermediate travel and limits. |
| Paired AC motor | Follow the runtime's envelope; two active motor channels need not mean H-bridge braking. The verified Beatles command enables rotation but does not specify RPM. |
| Passive angle sensor | Derive angle from physical rotation; send coherent samples with the batch API and follow configuration outputs. The node owns its threshold notification. |

Choose one feedback owner. If the runtime supplies cam or stepper contacts, do not
send competing table switches. If physical feedback is required, verify that the
adapter exposes the required external-ownership contract first. Another host having
a node-board API does not establish its availability to VBScript. Do not assume
`Controller.Switch(n)` reads runtime-generated contacts: verify the readback path
rather than basing animation on a host input mirror.

Keep motion, collisions, contacts and art coupled to one physical state where
practical. Moving a primitive or assigning a ramp's render height does not prove
that live collision geometry follows. Test balls against closed, open and
intermediate poses. X-Men's mouth enclosure and resting finger both blocked shots
despite plausible artwork. Keep disc physics and visual rotation consistent, and
do not mistake a helper's speed parameter for RPM.

Preserve known-good behavior while documenting it. User-confirmed working behavior
is historical evidence, not an unimplemented feature or a fresh automated test.
Physical calibration remains a separate claim.

## Mechanism record and regression scenarios

Store exact table versions and evidence beside the author-owned table, outside
this repository. Use one record per independently controlled mechanism:

```text
Title / edition / ROM / manual revision:
Table version + hash; embedded/sidecar script equality:
Loaded runtime and plugin revisions + hashes:
Mechanism family and existing reusable implementation:
Outputs: family, manual IDs, wires, units:
Inputs: IDs, wires, polarity, rest/home/intermediate states:
Feedback owner and startup procedure:
New runtime / profile / adapter / table work (separately):
Physics, collision and presentation model:
Service/gameplay scenarios, dates and evidence paths:
Previously working behavior confirmed by the user:
Measured calibration versus provisional parameters:
Known gaps and one concrete next test:
Documentation owners; local/integrated/distributed status:
```

Preserve scenarios for cold start/full homing, service motion, gameplay activation,
real ball passage/capture/release, and controller restart. Include repeated commands,
PWM refresh, overrun, interruption and frame-rate variation where relevant. Check
teardown releases magnets and leaves no stale occupancy. Compare ball identities
and counts as described above. Use isolated machine states for investigations;
retain failed runs and their explanation.

Record protocol support, mapping, adapter exposure, physical implementation, service
verification, gameplay verification and calibration separately. A profile entry or
passing service screen does not prove collision correctness. At completion, update
the mechanism record and owning documentation rather than leaving the only reusable
finding in conversation history.

## Kiki lighting and preserved table systems

Use the VPW example for modern physics, flipper corrections, target handling,
mechanical audio and animation. Preserve those source blocks and their required
objects/declarations when present. A blank source lacking samples/meshes is a
visible limitation, not permission to claim those systems were implemented.

Choose lighting for the table's actual construction. King Kong is a non-VLM
reference; do not impose its approach on a VLM table. For non-VLM Kiki lighting:

- Give each destructive `ChangedLamps`, `ChangedGIStrings` and `ChangedServos`
  queue one owner. Use `UseLamps = 0` when the table owns lamps; the VPW example's
  VPinMAME `UseLamps = 1` / PWM setup is not a drop-in Kiki configuration.
- Keep 0..255 levels, normalize once for `Light.State` (0..1), and preserve
  calibrated intensity/gain. Do not accidentally scale the same level twice.
  Choose the VPX fader deliberately; avoid stacking independent software fades
  over firmware fades without checking the result.
- Cache RGB component levels, update the complete color when a channel changes,
  and retain an explicit mapping for every channel. Update affected lights and
  primitives together; keep primitive illumination gain table-specific.
- Cache dirty state so a timer need not rewrite every lamp each tick. Preserve
  GI groups, flashers, lamp aliases and relevant fades. Missing artwork or optional
  cabinet/topper objects should be recorded as unrepresented outputs.
- Motor-kind output IDs and lamp IDs can share numerals. Follow the profile's
  output kind; do not interpret an LP-driven motor channel as a cabinet lamp.

### Initial paint, updates and reset

1. Record each visual device's output family, manual ID(s), channel order,
   destination objects, gain/fader and queue owner. Separate optional absent art
   from an unmapped required device. Motor IDs are a separate namespace.
2. For table-owned lamps use `UseLamps = 0`. Inspect `GICallback` and `GICallback2`
   independently: either can make core.vbs consume GI even when lamps are
   table-owned. Keep `ChangedSolenoids` with core.vbs when `UseSolenoids = 1`.
3. After the controller starts, paint from the one-dimensional `Lamps` and
   `GIStrings` arrays indexed by manual ID. Then let one active timer/callback
   consume each corresponding change queue. Guard `IsArray`; change rows use
   `(row, 0)` for ID and `(row, 1)` for level. An empty queue means no changes,
   not all outputs off. Render only mapped IDs; log unknown IDs for the ledger.
4. Keep persistent channel values for RGB. Update the changed channel, assemble
   the complete RGB value, and update every mapped alias/primitive from that same
   state. Normalize lamp/GI intensity once. Do not clear unchanged channels or
   apply lamp scaling to signed motor positions.
5. After explicit controller reset, invalidate cached visual values and repaint
   the snapshots, then continue polling. A held output may need repainting even
   when no new physical event occurs. Keep physical-state replay separate from
   visual repaint; neither creates balls nor invents switches.

Verify off, intermediate and full lamp/GI levels; independent RGB channels and
mixed colors; aliases; empty change queues; and reset while an output is lit.
Compare service output with the corresponding objects and check the first runtime
script error. Record VLM support separately: these non-VLM practices do not supply
a VLM bake/update pipeline or authorize changes to protected baked objects.

## Review and validation

Audit the script for virtual-ball helpers and ball-lifetime calls, retaining line
evidence. These are static review findings, not a full call-graph or ball-count
proof. Initialization wrappers and dynamically generated code need human review;
absence of a warning does not establish physical correctness.

Before handoff: compile-check, inspect the device/item ledger, verify the VPX
structure and embedded/sidecar equality, and record unresolved geometry and
mechanical assumptions. Preserve the original source and the author's chosen
versioning policy; when they authorize one version increase, revise that same
output version throughout the review.

Interactive tests require the user's request. Do not launch VPX just because a
conversion is ready. Give the tester a checklist covering occupied rest state,
serve/jam/shooter, natural drains, empty-coil firings, VUK entry/ejection, locks,
multiball returns and controller restart with held balls. Compare physical ball
IDs/count before and after these transactions; only a table reload should create
the initial set again. Report static checks separately from observed gameplay.

For an authorized live test, foreground the player and verify advancing GameTime
or ball samples before diagnosing a timeout. Recheck after focus changes; if
paused, move focus away and back and verify advancement. Record the table/script
and loaded binary hashes, scenario, expected contact/output sequence, observed
result and evidence path. Preserve failed results and mark unrun checks clearly.
