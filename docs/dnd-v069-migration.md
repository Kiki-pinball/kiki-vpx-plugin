# Dungeons & Dragons 0.069 changes to carry into the next table

This is the complete migration specification for the local 0.069 Dragon
trial, its subsequent startup recovery, and the Dungeon upper-opto calibration
trial, intended for the next available table checkout, such as 0.070. It
applies to **Dungeons & Dragons: The Tyrant's Eye LE**, with exact profile
**`DUNGEONS_AND_DRAGONS_LE/1.10.0`**.
Apply changes by object and routine name to the recipient's current table;
do not replace a newer table or its whole script with an older 0.069 copy.

The changes have separate purposes:

1. Lower and aim the existing diverter walls, reshape the feed scoop, and
   shorten the hold-queue timer so real balls can replenish the Dragon.
2. Recover the known saved Dragon Lock fault during table initialization,
   using actual table occupancy and explicit native acknowledgment.
3. Trial a separately adjustable Dungeon upper-beam height at the center of
   a ball resting on the raised carriage. This is a physical calibration
   trial; native capture with real table motion remains unverified.

The full authored startup module is supplied as
[examples/dnd-startup-recovery.vbs](examples/dnd-startup-recovery.vbs).
The two launch callbacks are supplied in
[examples/dnd-startup-launch-callbacks.vbs](examples/dnd-startup-launch-callbacks.vbs).
This guide and those files contain everything needed to port these table
changes; no investigator scratch folder, proprietary table, ROM, or saved
state is included or required as a patch payload. Obtain the current table
and matching game image through the recipient's normal authorized source.

## Scope and prerequisites

- Preserve **eight circulating balls**, initially five main-trough balls and
  three Dragon balls. `Ball001` is an additional captive ball, not part of
  that eight. Do not change the installed-ball adjustment to six in response
  to the cascading Dragon alert.
- Use VPX 10.8.x with `Kiki.Controller`, `kikicontroller.vbs`, and the exact
  profile above. Keep the table beside its normal `kiki/images` and
  `kiki/states` directories, or use the explicit paths described in the
  [installation guide](https://github.com/Kiki-pinball/kiki-vpx-plugin/blob/main/README.md#install). Moving a test VPX into a new
  subfolder without its configuration can produce a missing-profile error.
- The plugin must provide `GetStartDiagnostics()`, `GetProfileProbe(tag)`,
  `GetEventQueueDiagnostics()`, `SetSwitchBatch(ids, closed)`, and the
  existing scalar `Solenoid(id)` getter. The
  [controller guide](table-script.md) owns their script contracts.
- Use the compatible runtime packaged with this plugin, including
  its D&D 1.10.0 startup probes/queue metadata and the corrected diverter
  rule support. An older runtime cannot be made compatible by copying only
  the table. The [Kiki runtime](https://github.com/Kiki-pinball/kiki/tree/main/runtime)
  owns runtime implementation and exact-profile provenance.
- The table must retain real captured-ball references, `BallCntOver`,
  `LastCapturedBall.ID`, `GetBalls`, and `DestroyBall()` returning the number
  removed. Review equivalents explicitly if the next table changes its ball
  management. This module is not a general recovery framework for arbitrary
  tables or game versions.

The startup unload/recreate operation is an explicitly requested, visible
initialization exception to the [normal ball-lifetime rule](table-mechanics.md#ball-lifetime-saved-balls-preserved-through-play).
It runs once before Start is enabled, and only for the three identified
startup Dragon balls. It must never become a drain, multiball, coil, restart,
or later-gameplay replacement path. Normal play continues to move existing
balls through real kickers, sensors, and collisions.

## 1. Exact geometry delta

All three changed objects already exist and are VPX **Wall** items. Preserve
their names, object types, point order, point count, and every property not
listed as changed. Coordinates below are VPX table units. The original
decimal values are the exported 0.069 float values; compare with normal
float tolerance rather than demanding a particular editor display precision.
If the new checkout already has a target value, leave it in place. If it
matches neither baseline nor target, reconcile the author's change instead
of blindly overwriting it.

### `DiverterCollider` and `DiverterVisual`

Apply the following identical geometry changes to **each** wall:

| Field | Original 0.069 | Target |
| --- | ---: | ---: |
| Bottom height / `height_bottom` | 106.453094 | 0 |
| Top height / `height_top` | 161.4531 | 55 |
| Number of control points | 4 | 4, unchanged |

| Point, in order | Original X | Original Y | Target X | Target Y |
| --- | ---: | ---: | ---: | ---: |
| 1 | 137 | 274 | 132 | 350 |
| 2 | 171 | 298 | 178 | 265 |
| 3 | 177 | 292 | 184 | 268 |
| 4 | 143 | 268 | 138 | 353 |

All four points retain **Z=0** and **Smooth=false**. Keep the saved wall
settings: droppable=true, collidable=false, top/bottom visible=false,
side visible=false. These are the existing inactive settings, not permission
to leave the actuator permanently disabled. Preserve its runtime mapping:

```vbscript
SolCallback(13) = "DNDSolDiverter"

Sub DNDSolDiverter(ByVal enabled)
    DiverterCollider.Collidable = enabled
    DiverterVisual.Visible = enabled
    DiverterVisual.SideVisible = enabled
End Sub
```

Keep the existing initialization that applies the actual output state.
Do not force the diverter on, create a ball-capture trigger in its place, or
redirect balls through a scripted velocity change. The tested orbit ball
was near center Z=25; the old blade's bottom was above it. Lowering the blade
alone produced unreliable tip contact, which is why the angle also changes.
For electrical acceptance, observe the physical **switch 80 opening** and
the actual **coil 13** output in a firmware-qualified orbit. Switch 79 was
not an additional prerequisite in the observed diverter rule; do not add a
fabricated 79/80 sequence or a table-side replacement for the firmware rule.

### `Wall010`: replace the obstructing polygon with the feed scoop

Keep **bottom=0, top=50, collidable=true, droppable=false**, and its existing
top/bottom and side visibility. Replace its 16 control points in this exact
order; set every point's **Smooth=false**. Every point has Z=0 before and
after. No point is added or removed.

| Point | Original X | Original Y | Original Smooth | Target X | Target Y | Target Smooth |
| --- | ---: | ---: | --- | ---: | ---: | --- |
| 1 | 138.48483 | 352.9889 | true | 118 | 345 | false |
| 2 | 133.31987 | 358.53748 | false | 118 | 400 | false |
| 3 | 103.96946 | 408.2146 | false | 118 | 415 | false |
| 4 | 132.85129 | 423.2711 | false | 142 | 415 | false |
| 5 | 103.96946 | 408.2146 | false | 165 | 415 | false |
| 6 | 102.8405 | 410.1254 | false | 190 | 415 | false |
| 7 | 98.80685 | 434.06223 | true | 215 | 415 | false |
| 8 | 117.71684 | 455.3682 | true | 215 | 375 | false |
| 9 | 148.82477 | 454.19693 | true | 215 | 345 | false |
| 10 | 165.41508 | 435.79935 | false | 209 | 345 | false |
| 11 | 194.11192 | 381.40717 | true | 209 | 409 | false |
| 12 | 232.2333 | 340.71887 | true | 190 | 409 | false |
| 13 | 274.58026 | 315.82596 | false | 165 | 409 | false |
| 14 | 276.93115 | 309.05408 | false | 142 | 409 | false |
| 15 | 271.42184 | 306.06458 | false | 124 | 409 | false |
| 16 | 145.70032 | 349.14984 | false | 124 | 345 | false |

This is a thin U-shaped physical scoop, open upstream, with a backstop that
slows the ball over the existing hole. Keep the playfield hole and `Ramp001`
subway unchanged. Simply disabling `Wall010` was insufficient: a moving ball
could skim the opening and rebound from the far edge. These are dimensions
validated against this VPX model, not surveyed real-machine dimensions or
final Dragon artwork.

### Properties intentionally outside the geometry patch

For all three walls retain materials, textures, physics coefficients,
slingshot properties, timer settings, lighting/reflection settings, editor
layer/group, point texture coordinates, point locking, and point slingshot
flags. Do not change other walls, ramps, sensors, kickers, artwork, images,
sounds, or the author's shield/apron edits. In the tested 0.069 file, only
these three object streams changed; stream numbers are not portable to the
next table and must not be used as object identity.

## 2. Hold-queue timing delta

Make exactly these two changes in the embedded script:

```diff
 Sub Table1_Init()
-    JPPhysicsTimer.Interval = 180
+    JPPhysicsTimer.Interval = 40
     JPPhysicsTimer.Enabled = False

 Sub JPPhysicsTimer_Timer()
     ' ... existing movement and reservation logic ...
     If DNDHoldPendingTo <> 0 Then
-        DNDHoldPendingTicks = 10
+        DNDHoldPendingTicks = 45
         Me.Enabled = True
     End If
```

`JPPhysicsTimer` is the existing **Timer** item that advances the Dragon
hold queue; this does not change VPX's global physics step. Keep the event
rearming, destination reservation, Hit/UnHit handling, and `Wall013` gate
logic. In this implementation it moves Hold2→Hold1, Hold3→Hold2, or
Hold4→Hold3 using the existing `Kick 180, 8`, only into an empty destination.
`DNDMarkHoldArrival` clears the reservation after the actual arrival. A
stalled reservation remains reserved; its diagnostic watchdog must not
manufacture an arrival or free the slot automatically.

The watchdog's nominal duration stays 1.8 seconds: `180 × 10 = 40 × 45`.
The faster queue tick addresses the observed case where a native third VUK
request arrived with Hold1 empty, 76 ms before the physical ball arrived.
The callback correctly declined that empty kick; it did not prove that the
driver failed to fire.

## 3. Startup module integration

Copy the full contents of
[dnd-startup-recovery.vbs](examples/dnd-startup-recovery.vbs) into the
embedded table script **once**, at global scope, after the existing ball
seeding routine or another global routine boundary. Do not wrap it inside
`Table1_Init`, add a second `Option Explicit`, or replace the existing script.
The example is authored fix code only; it does not contain the table script
or any assets. Embedding avoids introducing a sidecar search-path dependency.

### Required existing objects and script state

| Name | Kind / meaning | Startup role |
| --- | --- | --- |
| `sw20`, `sw19`, `sw18`, `sw17`, `sw16` | Existing trough Kickers | Hold the five retained trough balls, in that array order |
| `sw15` | Existing sixth trough Kicker | Must be empty for staging |
| `DragonHold1`, `DragonHold2`, `DragonHold3` | Existing Dragon Kickers | Initially hold the three owned Dragon balls; contacts 44, 45, 46 |
| `DragonHold4` | Existing Dragon entrance Kicker | Must be empty; contact 47 |
| `sw48` | Existing stack/jam Trigger | Must be empty; contact 48 |
| `Ball001` | Existing captive Ball item | Retained; excluded from installed eight-ball accounting |
| `JPOutputTimer` | Existing Timer, 20 ms in 0.069 | Calls the recovery tick while connected |
| `JPPhysicsTimer` | Existing Dragon hold Timer | Retains the 40 ms correction above |
| `DNDInstalledBalls(0..7)` | Existing array of ball objects | Establishes ownership by captured-ball ID |
| `DNDDragonEjectPending`, `DNDDragonExitReady` | Existing VUK transfer state | Both must be false before staging |
| `DNDHoldPendingTo`, `DNDTroughPendingTo` | Existing destination reservations | Both must be zero before staging |
| `Controller`, `KikiConnected`, `GameTime` | Controller, connection flag, VPX time | Diagnostics and progress clock |

Preserve the eight-ball seed and its object references:

| Array index | Initial catcher |
| --- | --- |
| 0 | `sw20` |
| 1 | `sw19` |
| 2 | `sw18` |
| 3 | `sw17` |
| 4 | `sw16` |
| 5 | `DragonHold1` |
| 6 | `DragonHold2` |
| 7 | `DragonHold3` |

The module calls the existing `CreateBall`/`DestroyBall` API only for indices
5–7. The five trough references and captive ball remain intact. All checks
use real `BallCntOver` and `LastCapturedBall.ID`; a counter or an arbitrary
replacement object is not equivalent. Preserve the original physical
switch handlers and resynchronization routine.

### Initialization, input, and launch hooks

Insert initialization after real ball creation and initial contact resync,
before enabling `JPOutputTimer`:

```diff
     DNDSeedInstalledBalls
     DNDResyncDeviceSwitches
+    DNDStartupInit
     DNDSyncLightingSnapshot
```

Add the tick to the existing output timer after its connection check:

```diff
 Sub JPOutputTimer_Timer()
     DNDUpdateLiftRamp
     If Not KikiConnected Then Exit Sub
+    DNDStartupTick
     DNDUpdateLighting
     DNDUpdateServoPositions
     DNDDragonSetTargets
 End Sub
```

Gate **only Start among keyboard inputs**, before forwarding either edge. Keep service buttons,
coins, flippers, and unrelated key behavior available:

```diff
 Sub Table1_KeyDown(ByVal keycode)
+    If keycode = StartGameKey And DNDStartupState <> 3 Then Exit Sub
     If keycode = PlungerKey Then Plunger.PullBack
     vpmKeyDown keycode
 End Sub

 Sub Table1_KeyUp(ByVal keycode)
+    If keycode = StartGameKey And DNDStartupState <> 3 Then Exit Sub
     If keycode = PlungerKey Then Plunger.Fire
     vpmKeyUp keycode
 End Sub
```

Add the following guard to **both existing physical launch callbacks**, after
their OFF-edge check and before any DOF, kick, or plunger action:

```diff
 Sub DNDSolTrough(ByVal enabled)
     If Not enabled Then Exit Sub
+    If DNDStartupHoldLaunch(1) Then Exit Sub
     KikiDOF 107, DOFPulse
     If sw20.BallCntOver > 0 Then sw20.Kick 68, 20
 End Sub

 Sub DNDSolAutoPlunger(ByVal enabled)
     If Not enabled Then Exit Sub
+    If DNDStartupHoldLaunch(2) Then Exit Sub
     KikiDOF 108, DOFPulse
     ' A full-stroke ROM launch, without a virtual ball factory.
     Plunger.AutoPlunger = True
     Plunger.Fire
     Plunger.AutoPlunger = False
 End Sub
```

Use the full supplied [callback example](examples/dnd-startup-launch-callbacks.vbs)
to verify the installed routines. Keep the existing `SolCallback(1)` and
`SolCallback(2)` mappings. The guard holds physical launches while state is
anything other than 3, including failed state 4. It discards each held ON
request, logs its coil/phase, and resets the final stable window. It never
replays a held request. After state 3, a fresh ON follows the original
callback immediately; OFF behavior is unchanged. Do not add a second
`ChangedSolenoids` consumer or an ignore-next-pulse latch.

This is required even in attract mode. The user's earlier live run reached
the empty phase, then the ROM's Dragon loader fired coil 1 and moved a
retained trough ball. The module correctly stopped on changed inventory,
but Start remained blocked. Holding launch actions during initialization
preserves the five real trough balls while the native loader settles. The
switches continue to describe actual occupancy throughout.

Do not reset `DNDStartupState` from a Start handler, drain, later coil event,
or `KikiRestartGame`. It is a table-load state machine. If the new table has
another Start-input path, route that path through the same initialization
gate rather than leaving a way to serve a ball during staging.

## 4. Native gates and failure behavior

The module uses three explicitly valid read-only Controller snapshots. It
does not read ROM addresses, write guest memory, change an adjustment, clear
an audit, send a service command, or fabricate a Dungeon opto pulse.

| Snapshot | Required information |
| --- | --- |
| `GetProfileProbe("ball_devices_ready")` | Exact named probe available, valid, one byte, value 1 |
| `GetProfileProbe("dragon_lock_accounted")` | Exact named probe available, valid, one-byte native accounted count |
| `GetStartDiagnostics()` | Valid ball-device records; device 5 provides observed count and available flags/target; final release also requires available devices 1 (Trough) and 2 (AutoPlunger) |
| `GetEventQueueDiagnostics()` | Valid and complete native task walk, including any current task |

The two probe requests are separate named queries through the same getter.
The module checks script schema 1, API success, verified metadata and valid
snapshot/entry statuses. Its row/column usage is part of the supplied code;
do not replace availability tests with a default numeric zero. A partial or
unreadable snapshot is not evidence of an empty, healthy device.

For this exact profile, native boot reconciliation is task `0x32` and the
Dragon Lock manager is task `0x3a`; both must be absent, including a currently
executing entry. A complete queue requires a terminated/empty bounded walk,
matching tail, and a reachable current entry if current is nonnull. Task
`0x3d` is the title's loader, which may wait in attract; its continued
presence must not block physical refill or be forcibly canceled. After
refill, however, it and managers `0x36` (Trough) and `0x37` (AutoPlunger)
must be absent before physical launches are enabled. The native Dragon
arrival path cancels its loader once the Dragon is full. Pending launch
work must finish without moving a retained trough ball before handoff.

Device flag bit `0x01` is the fault; bit `0x10` is pending. Pending clear
alone does not establish manager inactivity. A dormant target of zero is
permitted on the untouched healthy path, but cannot acknowledge the newly
performed refill. The final gate also requires native Trough count 5 and
AutoPlunger count 0, with fault/pending bits clear on both records, coil 1
and 2 scalar output levels low, and no held ON callback for at least one
second. The current exact-profile headless fault fixture reached all these
conditions. Apply these stronger launch conditions only in state 2: an
otherwise healthy initial boot may have a dormant loader and AutoPlunger
pending bit set and does not need the empty/refill procedure.

| State | Required result before advancing | Action |
| --- | --- | --- |
| 0: initial gate | Ready; observed=3; accounted=3; pending clear; boot/Dragon tasks absent; stable for one second; complete physical ownership/inventory | If fault clear, finish without replacing any ball. If fault set, remove only the three startup Dragon balls and submit measured empty occupancy |
| 1: empty acknowledgment | Ready; observed=0; accounted=0; fault/pending clear; boot/Dragon tasks absent; stable for one second | Confirm retained inventory and exactly three removals, create exactly three replacement startup balls, then submit measured occupancy |
| 2: refill acknowledgment | Ready; observed=3; accounted=3; target=3; Dragon fault/pending clear; native Trough=5 and AutoPlunger=0 with fault/pending clear; tasks 0x32/0x36/0x37/0x3a/0x3d absent; launch coils low; no held ON for one second; all gates stable for one second | Confirm actual restored inventory, then enable Start and physical launch callbacks |
| 3: complete | Terminal for this table session | No later automatic recovery |
| 4: failed | Terminal for this table session | Keep Start and physical launches blocked, display the failure reason (including the failed physical inventory check when available), and retain truthful current occupancy |

The two contact batches cover manual switch IDs **44–48**, all on the same
node. Values come directly from the current Kickers/Trigger, not the desired
phase. After removal, all five are open; after successful replacement, only
44/45/46 are closed. `SetSwitchBatch` queuing or switch readback is not native
acknowledgment: the device/task gates above decide progress.

The code polls every **500 ms**, requires **1000 ms** of stable gates, and
has a **120000 ms timeout per phase**, all in advancing VPX `GameTime`.
Every held ON resets the stability timestamp, including a callback delivered
just before a long frame. Scalar output levels alone do not drain a buffered
callback; the normal output consumer must continue running during startup.
Errors, missing methods, changed ownership, incorrect inventory, or a partial
CreateBall/DestroyBall operation stop progression. The error wrapper tries
to resubmit measured occupancy, then reports failure; it does not retry ball
creation or conceal the partial inventory. The user closes and reloads after
correcting the reported problem. If the connection cannot start, the existing
`KikiStartGame True` error remains the initial failure report.

Starting with Dragon contacts empty before the first ROM scan was an
explicit negative control: it left the saved fault/pending state and all six
alerts. The required sequence starts from normal five-plus-three occupancy,
waits for native readiness, and then performs a real empty transition.
Replacing this protocol with a fixed delay or empty-on-boot shortcut loses
that guarantee.

## 5. Tech Alerts and acceptance boundaries

The startup recovery targets these four related alerts from the saved
Dragon Lock fault:

- Dragon trough optos appear broken.
- Dragon or diverter is disabled or broken.
- Install 6 balls and set adjustment accordingly.
- Device Malfunction: Dragon Lock.

The additional **Check Switch #56: Dungeon Opto-Upper** and **#57:
Dungeon Opto-Lower** alerts are separate persisted switch-activity warnings.
The startup module never touches them. Correct their actual feedback path
and verify a real accepted ball passage; do not pulse them at startup or
clear their saved audits merely to obtain an empty alert list. The appearance
of six alerts was independently reproduced in an older standalone runtime,
so the two Dungeon warnings were not established as a table-patch regression.
The [upper-opto calibration trial](#dungeon-upper-opto-calibration-trial-2026-09-28)
below addresses a narrow sensing-geometry issue. It does not establish that
either warning, or a complete native Dungeon cycle, is fixed.

### What was verified

| Area | Evidence and result | Limit |
| --- | --- | --- |
| Earlier geometry and 40 ms hold queue | Instrumented live VPX run: three native VUK deliveries, three physical orbit→subway→stack→Hold4 refills, and two subsequent native re-ejections; no reported I/O loss | Harness repositioned the same balls at the orbit entrance; this was not unassisted flipper play or broad trajectory coverage |
| Live end inventory | 3 initial Dragon balls − 5 mouth deliveries + 3 refills = 1 remaining; native observed/target=1, fault clear | Original runner incorrectly demanded final stock 3 and retained its `success:false`; the corrected accounting was recorded separately |
| Startup native protocol | Headless original six-alert state recovered to two Dungeon warnings without Dungeon input; cabinet-equivalent four-alert fixture recovered to zero; five trough plus three Dragon balls remained accounted | The four-alert fixture had a modeled Dungeon passage before its recovery baseline, not hidden in the recovery itself |
| Cold reboot | Separate headless reboot retained zero alerts and eight-ball resting topology without recovery inputs | Does not exercise VPX ball-object creation or focus behavior |
| Runtime and plugin | 114/114 runtime CTests and, after adding the startup regression, 18/18 plugin CTests passed on the tested Windows builds; plugin tests included actual Controller registration/marshalling and DLL loading | Other host builds were not run in this local acceptance |
| Startup script | Actual VBScript with occupancy/diagnostic mocks covered healthy bypass, stale accounting, active/current tasks, incomplete queues, identity, timeout, partial creation/destruction, paused time, and no later retry | Mocks do not establish VPX physical behavior |
| Live startup failure and correction | User's running-physics VPX log proved the first startup module stopped after native loader coil 1 moved a retained trough ball; the added guards hold coil 1/2 physical actions until completion | The original passing mock suite omitted native loader callbacks and was insufficient |
| Corrected launch handoff | Current native headless fault fixture reached Trough=5, AutoPlunger=0, Dragon observed/accounted/target=3, all three flags=0, complete queue without 0x32/0x36/0x37/0x3a/0x3d, launch outputs low and quiet, then stable for one second | This models truthful retained physical trough occupancy while launch callbacks are held |
| Corrected script regression | Standalone CScript fixture executes the actual module and launch callbacks: loader ON pulses during empty, delayed ON near completion, a long frame, native task/output gates, failed-state hold, healthy inventory validation, and immediate fresh gameplay ON all pass; it also passes with the corrected candidate's extracted embedded script as its callback source | The corrected combined VPX still needs a running-physics playtest |
| Regression negative control | Supplying the predecessor's unguarded callbacks fails at `native loader requests cannot move retained trough balls` | Confirms the regression covers the actual missing callback guards rather than merely executing the new module |
| Fresh normal Start after recovery | Native Start93 produced a new trough ON sequence24 after the held loader sequence18; truthful trough/jam/shooter feedback was accepted, then the game reached Player1 selection and Ball1. A fresh native service counter reported zero alerts in the four-alert fixture | This establishes native recovery and normal serving, not VPX physical play |
| Table artifact | Embedded-script round-trip, `vpxtool` verification, and complete OLE stream comparison passed | Static file integrity is not a gameplay test |

The earlier live VPX evidence tracked these same physical ball IDs:

| Ball | Mouth delivery, GameTime ms | Orbit 80 opens | Stack 48 hit | Hold4 hit |
| --- | ---: | ---: | ---: | ---: |
| 5 | 54430 | 67440 | 68605 | 68706 |
| 6 | 54590 | 71460 | 72633 | 72734 |
| 7 | 55010 | 75440 | 76613 | 76714 |

Returned balls 5 and 6 were fired again at 74110 and 77270 ms. The harness
placed the already-existing balls at `(885,470,25)` with velocity `(0,-35,0)`;
the subsequent sensor, diverter, scoop, and hold behavior was physical.

**The corrected launch-interlock version has not been tested by launching
VPX.** The user's real VPX run exposed the failure in its predecessor; the
correction has native headless, actual VBScript, static VPX API, and artifact
evidence. Do not turn those results into a claim that the final
combined table, Dragon head aim/range, or complete Dragon multiball is proven.
Future VPX tests must first verify advancing `GameTime` or ball samples. On
the investigation machine the visible Player could remain paused until focus
was moved away and Alt-Tabbed back; visibility alone was insufficient.

Head alignment, range, and mouth strength were not changed. The existing
strength control is **`Const DNDDragonEjectSpeed = 30`**. Its mouth velocity
calculation is distinct from the existing catcher release
`DragonHold1.KickZ 180, 26, 78, 18`. Tune flight in a separate measured test;
do not change the ROM output value merely to compensate for table geometry.

## Dungeon upper-opto calibration trial (2026-09-28)

This follow-up changes only the scripted height of the **upper** optical
beam. It is a physical calibration trial, **not a factory measurement**.
Its baseline is the corrected startup 0.069 table with SHA-256
`7aab319ba63824b6737c148101f906849faf923861cd3d3f7337c73db9faeeaf`.
The calibration candidate VPX has SHA-256
`47e42a986026c992a97e962a3380f9b4d178729261ff5db96cb2b9fecf98f0bc`;
its extracted embedded-script file has SHA-256
`e73e4431743032adaf2d2c2c84542bec60966d7b9dd05fac6f95e1c44db29862`.
These identify local artifacts; port the two edits below into the recipient's
current script rather than replacing that script wholesale.

### Reason and exact delta

In this model the raised floor is at Z=2. A radius-25 ball resting on it has
center Z=27. The previous upper beam at Z=5 was 22 units below that center,
so its geometric detection span along Y was about
`2 * sqrt(25^2 - 22^2) = 23.75` units. A beam at center height spans the
ball's full 50-unit diameter. This calculation describes the sphere/beam
intersection; it does not measure a real machine or guarantee how long a
moving ball will block the beam.

Add the constant immediately after `DNDDungeonTravelMs`, then replace the
upper call's final literal argument in `DNDUpdateDungeon` (called by
`DNDDungeonTimer_Timer`):

```diff
 Const DNDDungeonStroke = 112
 Const DNDDungeonTravelMs = 400
+' Upper beam is centered on a resting ball above the raised floor (2 + 25).
+' This is a physical calibration trial, not a factory-measured coordinate.
+' Report actual occupancy; the game rechecks the level after a delay.
+Const DNDDungeonUpperBeamZ = 27
 Dim DNDDungeonHeight, DNDDungeonTarget, DNDDungeonLastTime

         ' Sample and sweep real sphere motion through the existing optical beams.
-        If DNDDungeonBeamHit(ball,previous,oldHeight,DNDDungeonY-10,5) Then upper=True
+        If DNDDungeonBeamHit(ball,previous,oldHeight,DNDDungeonY-10,DNDDungeonUpperBeamZ) Then upper=True
         If DNDDungeonBeamHit(ball,previous,oldHeight,DNDDungeonY+DNDDungeonHalfDepth-25,-85) Then lower=True
```

Leave the beam's X span and Y coordinate, lower beam, ball-object tracking,
swept-sphere helper, carriage travel, native raised collider, coil16 callback,
and startup launch interlock unchanged. There is no added pulse stretcher,
mode-driven switch closure, or empty-carriage endpoint signal. Both switches
must continue to represent actual ball obstruction. No object geometry,
runtime, plugin, saved state, or installed-ball adjustment change is part of
this calibration delta.

The earlier Dungeon carriage/collision records describe a 0.009 predecessor;
their geometry and isolated physics tests are historical evidence, not
validation of this 0.069 trial. Before porting, confirm the recipient has the
rounded carriage with floor Z=2 at its raised stop, radius-25 balls, the native
raised collider, and the existing `DNDDungeonBeamHit` implementation. If those
assumptions differ, calculate and validate the height against that table's
actual geometry instead of applying 27 blindly.

### Native acceptance remains required

Static analysis of the exact D&D LE 1.10.0 executable shows the Dungeon
handler waits **40 scheduler ticks**, nominally about **666.7 ms** at 60 Hz,
then reads the selected input's current level. Both edges reschedule the
check. This is a native level check, not a table instruction to hold a switch
closed for that duration. The generic switch-activity audit can register a
shorter transition without the Dungeon handler accepting a capture.

Increasing the sensing span alone therefore does **not** guarantee enough
physical dwell for native capture. Full native capture, descent, lower hold,
and release with actual table motion remain unverified. Acceptance must
record real beam levels/durations, actual coil16 output and native capture
decisions, and preservation of the same ball through the full cycle. An empty
raise/lower cycle must leave both inputs inactive; a real ball may leave both
inactive while between beams. Do not manually command descent immediately
after the first upper edge in an acceptance fixture: that bypasses the native
check being tested. Zero Tech Alerts alone is insufficient evidence.

For a script-only port, extract and compare the final script, verify the VPX
container, and check that only the embedded script and required MAC changed.
Physical acceptance still needs running physics when VPX testing is authorized.
Do not describe a syntax, headless, or artifact-integrity check as proof of
physical capture.

The candidate's actual VBScript passed 21 focused contact checks; the old
Z=5 implementation failed three expected negative-control cases. VPX file
audits of baseline and candidate matched: zero errors, 39 warnings,
12 suggestions and six informational findings. These are script-contact and
artifact checks, not a completed VPX physical capture cycle.

An isolated native Dungeon service test with the current runtime used
explicitly modeled input contacts. A 210 ms upper closure reloaded the switch
activity audit to 60 but caused no Dungeon-state or coil16 change. Holding
upper closed for 1.106 seconds caused native state1 to become state2 and
coil16 to turn off about 704 ms after closure. Holding lower closed for
1.306 seconds produced a fresh native coil16 release pulse about 754 ms
after closure. Inputs were reset and the run reported no I/O drops.
This confirms the native short-pulse/held-level distinction; modeled
contacts do not prove that the candidate's ball motion supplies that dwell.

Carry this delta into 0.070 as an accepted change **only if the real native
physical cycle passes**. Until then retain it as an optional, clearly labeled
calibration trial with the exact patch ready for evaluation.

To revert only this calibration trial, replace the upper call's final
`DNDDungeonUpperBeamZ` argument with `5`, then remove the added constant and
its three comments. Preserve all other Dungeon and startup code. Re-extract
and verify the reverted script and table; do not restore an older whole table
over newer unrelated edits or restore saved game state as part of rollback.

## 6. Apply, verify, and roll back on the next checkout

1. Record the current table, embedded script, plugin/runtime revisions and
   hashes. Preserve copies outside active plugin discovery and outside the
   file you will edit. Keep saved game state separate; do not package or
   replace the recipient's ROM/state as part of this migration.
2. Inspect any same-name `.vbs` sidecar before editing: a sidecar can shadow
   the embedded script. Reconcile the actual script VPX will load. Retain
   the table's normal installation/profile path.
3. Create a working copy of the new table. Apply the three named wall
   changes and two timing edits above. Preserve all unrelated newer work.
   Include the Dungeon calibration as an accepted change only after its real
   native physical cycle passes. For an explicitly retained trial, apply its
   two named script edits after checking the geometry assumptions and keep
   its trial status visible.
4. Embed the supplied module, preserve its eight-ball ownership dependencies,
   and add all initialization, Start, timer, and launch-callback hooks above.
   If routine names or mechanisms have
   changed, adapt the references deliberately and revalidate the same gates.
5. Install/build the compatible current plugin/runtime using the repository
   instructions. Do not use the historical acceptance hashes below as a
   reason to downgrade a newer compatible build.
6. Extract the candidate script again and compare it with the intended text.
   With `vpxtool` available, the observed command forms are:

   ```text
   vpxtool script extract working-copy.vpx before.vbs
   vpxtool script import working-copy.vpx edited.vbs
   vpxtool script extract working-copy.vpx verified.vbs
   vpxtool verify working-copy.vpx
   ```

   Geometry edits must already be in the working copy before import. Compare
   named object data and all container streams: only the three selected wall
   objects, embedded script (`GameStg/GameData`), and required `GameStg/MAC`
   may differ because of this migration. In a table already carrying the
   geometry/timing fix, startup integration changes only script and MAC.
7. Test native startup with a disposable state copy first: healthy boot must
   preserve original ball IDs; the known saved fault must undergo one bounded
   empty/refill cycle; missing diagnostics, moved balls, incomplete snapshots,
   and a failed operation must leave Start and physical launches blocked.
   Inject real native loader output requests while retaining truthful trough
   occupancy; confirm they are held during recovery, never replayed, and a
   fresh normal Start request launches immediately after completion. Run the
   portable script regression from the plugin repository root:

   ```text
   cscript //nologo tests/DndStartupScriptTest.vbs docs/examples/dnd-startup-recovery.vbs docs/examples/dnd-startup-launch-callbacks.vbs
   ```

   The second source argument may instead be the candidate's full extracted
   table script, which verifies its actual installed callback hooks. Verify all eight balls,
   native counts, a complete Tech Alert count, and a healthy cold restart.
8. When authorized to play the new VPX revision, verify running physics,
   observe actual startup, then exercise native VUK firing and real diverter
   replenishment. Check zero Tech Alerts before broader multiball work. Track
   ball identities and net inventory, including concurrent refills/re-ejects.
   Broaden to natural flipper shots and varied orbit speeds. An unarmed orbit
   alone is not a diverter failure; firmware determines when it is armed.
   Validate the Dungeon calibration separately against its native acceptance
   requirements above; warning clearance alone does not prove capture.

For rollback, close processes using the table/plugin/runtime. Restore the
matched files from the recipient's own pre-change backup only after comparing
current hashes so newer edits are not overwritten. If rolling back by hand,
remove the startup module and all initialization, Start, timer, and launch
callback hooks together, restore the two timer
values, and reverse the three wall deltas as appropriate for the desired
baseline. Do not leave Start or launch callback guards behind after removing
their module.
Restoring files does not rewind native saved-state changes from subsequent
normal gameplay or recovery; never silently restore an old NVRAM snapshot.

## Provenance of the local 0.069 trial

The companion runtime changes are Kiki commits `5178419c` (same-driver
idle conditions in coil programs) and
`af58d62ca808c374da42d0f949f6cfa05614daec` (verified D&D startup diagnostics).
The tested plugin pinned the latter revision in `platforms/config.sh`.
No public runtime ABI version change was required.

These hashes identify the historical tested files, not a required install
location, current version recommendation, or whole-file replacement patch:

| Artifact | SHA-256 |
| --- | --- |
| Original pre-geometry 0.069 table | `1f37a72186f590a13145cf74792869757a65a5ad0ef154dc8a2de0c4e9ac8d9f` |
| Geometry/timing trial, before startup recovery | `fc6d6846d2d84d1de6fb56a9742a931ee9ebb86398c8bce18ddc84305f61c430` |
| Earlier startup trial table, before launch interlock | `fccfd8b7ddc02e50a7b13cdd8f10900e379677626ab98a3b9222cdedce4e8f6b` |
| Corrected startup trial table, with launch interlock | `7aab319ba63824b6737c148101f906849faf923861cd3d3f7337c73db9faeeaf` |
| Exact D&D LE 1.10.0 game ELF | `1027ea20da4dec15c22e0898368f0818dda9536d5875c7e22b0b216972da174e` |
| Earlier startup module bytes, before launch interlock | `71d9e28f60e907a7fedd7b18a9d6fc59b98ae7bb5042e664b419e2ba256c6ca4` |
| Corrected startup module bytes, LF, with launch interlock | `efd02f2f168c00b291f8035cc92c6a31f0c53fad37ac5233a013ad8bae0c8650` |
| Earlier native-acceptance runtime DLL | `c942e7f03e9f74ca248952242c774d3d168d378bde01abd44e4186a91029f0f7` |
| Earlier plugin DLL | `08a8de8fb093edbf6346bcf5e9fe6e58ba4dcda9409afe052a8f23c9e5478cad` |
| Current primary-build runtime DLL, Kiki af58d62c | `3aa100980025a5f8bf791c4f6ae12f5b60f1c057a2d140f2a4715e6354509b05` |
| Current primary-build plugin DLL | `91689061ea7f519d99a070960e6b12c56d4d3ee2a0df88497b8e3e680b529b15` |

The module's byte hash can change under a Git checkout's line-ending
conversion; compare normalized text as well. Geometry acceptance and startup
acceptance were recorded on 2026-09-28. Original saved-state files were verified
unchanged by the preparation, installation, and disposable headless tests.
No table, plugin, or runtime version bump was part of those local trials.
