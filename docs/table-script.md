# kikicontroller.vbs — table author guide

`kikicontroller.vbs` is the shared script that connects a VPX table to the Kiki
game runtime. It gives the table a `Kiki.Controller` object (running the real
machine firmware) as the global `Controller`, resolves the cabinet switches
from the machine profile, and provides the keys, init and helper subs a table
needs.

**Connecting a new or existing table to an already supported machine?** Start
with [Create or convert a table](#create-or-convert-a-table), then adapt the
[minimal skeleton](#minimal-skeleton). The workflow and acceptance checks are
the same for a human author and an AI agent. Adding a machine profile is a
separate task; a profile entry alone does not establish a playable VPX table.

For motors, magnets, moving toys and sensors, continue with
[physical table mechanics](table-mechanics.md#motors-magnets-and-sensor-driven-toys).
That guide also provides a [mechanism record and regression checklist](table-mechanics.md#mechanism-record-and-regression-scenarios)
for preserving reusable findings when a table is completed.

For the Dungeons & Dragons 0.069 trial, the
[migration guide](dnd-v069-migration.md) records the exact geometry and script
changes to merge into a newer table, with a complete startup recovery example
and a separately identified Dungeon upper-opto calibration trial.

It plays both roles `controller.vbs` and a machine script (`sam.vbs`,
`sega.vbs`, …) play for VPinMAME tables — so **do not load `controller.vbs`
on a Kiki table**; this file replaces it. A Kiki table has the shape of a
VPinMAME table: `LoadKiki` in place of `LoadVPM`, `KikiInit Me` in place of
`vpmInit Me`, `vpmKeyDown`/`vpmKeyUp`, `SolCallback(n)`, `Controller.Switch(n)`.

## Install

Nothing to copy next to a table: `kikicontroller.vbs` ships in the plugin's
`assets` folder. When the table creates its `Kiki.Controller`, the plugin adds
the script to the running table script, so every table runs the loader that
matches the plugin it is playing on. This needs a VPX build recent enough for
plugins to contribute script.

Keep the same script for a compact VPMU SPIKE 2 ZIP, a full Kiki ZIP or
an extracted game. For modified sets, see [selecting a SPIKE 2 game](installed-systems.md).
The [plugin configuration](../README.md#configuration) defines profile
lookup, image precedence and the separate state folder.

A `kikicontroller.vbs` placed beside the table takes precedence over the
plugin's copy, so you can work on the loader without rebuilding the plugin;
the plugin log names the file it used.

The plugin accepts either the canonical profile-based image folder or, when
that folder is absent, the internal game-directory name and version from the
runtime profile. For `BATMAN_66/1.14.0`, these are `batman_66-1.14.0` and
`batman-1.14.0`. Keep the same `LoadKiki` profile in both cases; no VBScript
folder checks are needed. Saves and Controller identity remain canonical.

The table itself holds **one controller poll timer object: `KikiTimer`, or
an existing `PinMAMETimer`, never both**. It starts itself; it is the poll that
dispatches coils, drives the loader's tick and paces VPM helpers
(`vpmNudge`, `vpmTimer.AddTimer`). No
`PulseTimer` is needed — the loader paces `vpmTimer` from that tick and turns a
template's `PulseTimer` off. A table built from a VPinMAME template keeps its
`PinMAMETimer`; it does the same job under the old name.

## Quick start

Use the [minimal skeleton](#minimal-skeleton) once, replacing its profile
placeholder. The order is: create `Kiki.Controller` to inject the loader;
declare table options; call `LoadKiki`; register mapped callbacks; in the
table's `_Init`, call `KikiInit Me` and `KikiStartGame True`, then initialize and
publish the physical table state. Prefer saved editor balls; never add a second
scripted seed. Forward both key edges and call `KikiExit`
from an existing `_Exit`. The next section explains the required objects and
the changes to merge into an existing script.

## Splitting a display into table projections

The table author can expose cropped or perspective-corrected RGB regions as additional
controller display sources. Call `Controller.ConfigureDisplayRegions` after
`KikiInit Me` and before `KikiStartGame`. The definition belongs in the table
script; it does not add player preferences or calibration controls.

```vbscript
Controller.ConfigureDisplayRegions "{""version"":1,""source"":3,""size"":[848,480],""regions"":[{""id"":100,""rect"":[240,200,360,200]},{""id"":101,""rect"":[20,390,40,50]}]}"
KikiStartGame True
```

These example coordinates illustrate the format, not a calibrated table.
`source` is the existing controller source ID: `1` for the main RGB display or
`3` for the secondary display. `size` is that source's native pixel size, not
the desktop monitor resolution. Each region needs a unique ID from `100` through
`163` and a `rect` of `[x,y,width,height]`, measured from the source's top-left
corner. Rectangles must be positive and contained in the source. A definition
supports up to 64 regions and a total of 4,194,304 output pixels.

Bind each flasher's image source to the corresponding ordinary controller URI,
for example `ctrl://kiki/display?id=100`. Place and size those flashers in table
coordinates. VPX then applies its normal table/view scaling for the player's
display. Several flashers may share a region, and each region receives pixels
from the same incoming source frame. No VPX changes or URL crop parameters are
required. Source IDs `1` and `3` remain available in full.

### Live projection brightness

Successfully configuring display regions exposes the Projection section in the
Kiki add-on page on Paged UI hosts. Clearing regions hides it. This is an author
capability, not a user calibration setting; it resets when leaving a table.

`Controller.ProjectionBrightness` is a read-only integer percentage (0..500,
default 100) supplied by VPX's Kiki add-on slider. Read it from the table's
existing update timer and apply it to light overlays only. Cache the last value
to avoid repeatedly setting every flasher. For an overlay authored at opacity
280, set `overlay.Opacity = 280 * Controller.ProjectionBrightness / 100`.
Keep opaque receiver backings unchanged, and preserve animation-owned
`IntensityScale` values such as spinner-facing attenuation. The setting is a
host presentation preference, with normal VPX global/per-table persistence;
it does not change source pixels or expose crop/placement calibration.

### Optional second-screen overlay

Call `Controller.ConfigureSecondScreen True` from table setup when implementing
the overlay and its controls below. This declares support to the Kiki add-on
page; it does not create an overlay or select a display source. It resets on
table exit. Tables without this declaration do not show the Second screen
section on Paged UI hosts.

`Controller.SecondScreenPreviewEnabled` reads the **Show second screen** toggle
(default false). A supporting table can assign that value to a separate desktop
backdrop flasher's `Visible` property in its existing timer. Use Display mode,
`ctrl://kiki/display?id=3`, opacity 100 and ordinary opaque blending for the full
secondary feed. A table whose supplemental view mirrors its primary playfield
LCD can instead bind `id=1`; choose the source explicitly, not by fallback. Keep this object outside the projection-gain list. It should be
hidden in the saved table so startup cannot flash an unwanted preview. No source
means no image; do not fall back to the main display. Desktop backdrop objects
scale with the viewport and are hidden in VPX cabinet/VR views.

This is independent of `Debug` logging and does not replace or resize ScoreView.

Read `Controller.SecondScreenXPercent` and `Controller.SecondScreenYPercent`
(0..100) in the same timer to implement live positioning. For a preview of width
`w` and height `h` in VPX's 1000x750 desktop backdrop coordinates, set its centre:

```vbscript
preview.X = w / 2 + (1000 - w) * Controller.SecondScreenXPercent / 100
preview.Y = h / 2 + (750 - h) * Controller.SecondScreenYPercent / 100
```

Cache previous percentages and update coordinates only when they change. This
maps the entire slider range to usable space without clipping the preview. VPX
scales the backdrop with the viewport. Position is independent of visibility and
projection intensity; the normal per-table save controls persist the preference.

`Controller.SecondScreenSizeIndex` is 0 (Small), 1 (Medium, default), or 2
(Large). The current VPX flasher script interface has no width/height setter.
Author three desktop backdrop flashers, with the same source and aspect ratio,
and show only the selected size when `SecondScreenPreviewEnabled` is true.
For example, use widths 196, 280 and 392 in backdrop coordinates. Position the
selected flasher with its own width/height in the formulas above, and invalidate
the position cache when size changes. Keep all three hidden in the saved table
and outside the projection-gain list. Only one is rendered at a time. The size
and position controls appear when **Show second screen** is enabled; hiding or
collapsing them does not reset their saved values.

The host's save actions operate on visible page items. Users should save edits
before hiding their controls (collapsing a section or disabling its feature).
Kiki does not silently save edits or override the host's global/per-table choice.

### Region lifecycle

Configuration is rejected while the controller is running. Invalid JSON,
unsupported IDs, and out-of-bounds rectangles report a script error and leave
the previous definition intact. Regions become available when the matching
native RGB source appears. A native size mismatch is logged and does not
advertise the regions. A stop or guest restart clears stale pixels; a guest
restart retains the definition, while leaving the table clears it. Passing
an empty string before starting explicitly clears it too.

For a perspective-warped patch, replace `rect` with `quad` and an output `size`:

```json
{"id":102,"quad":[20,390,59,391,57,440,18,440],"size":[40,50]}
```

The eight values are native source pixel-center coordinates corresponding to
output top-left, top-right, bottom-right, and bottom-left corners, respectively.
They may be fractional and must form a strictly convex perimeter inside the
source. Either winding is supported, allowing authored mirrors. Output width
and height must each be at least 2. The plugin uses a projective transform and
bilinear sampling to straighten the patch; it preserves the source's black
mask. Do not supply both `rect` and `quad` on one region. This mapping is fixed
by the table author, independent of the player's monitor resolution.

Place the resulting display on the intended table surface. Curved surfaces
need multiple authored pieces, and moving surfaces need table animation code;
the plugin does not infer geometry or project light onto arbitrary meshes.

The optional `kiki_display_regions_probe` build target verifies live RGB regions
through the same adapter used by the plugin, without a VPX window. It requires
the exact profile, game executable, image root, an **isolated writable state
copy**, installation ID, region JSON, output directory, and a text file of
service-switch IDs, in that order. Use an empty switch file for attract mode.
The probe boots for 40 seconds, pulses the supplied switches, checks 100 distinct
frames against their full source (exact crops and mapped pixels within 1/255
of an independent perspective oracle), writes PPM captures, and checks
configuration immutability and stop cleanup. It is not a substitute for checking
the final flasher placement and moving geometry in VPX. Game images and live
captures are never included in the test suite or package.

## Create or convert a table

### 1. Record the inputs before editing

- Record the exact game, edition, ROM version and `ProfileId`, using the
  [SPIKE 2 profiles](https://github.com/Kiki-pinball/kiki/tree/main/systems/spike2/src/games/spike2).
  For a modified set, record the profile selected at launch. Do not infer
  identity from a table filename.
- Record the source `.vpx` and optional same-named `.vbs`, their versions and
  hashes, the table object's actual name, and which script VPX will execute.
  Preserve the original; reconcile embedded and sidecar scripts at handoff.
- Inventory editor objects, initialization, keys, timers, callbacks, ball
  creation/destruction and any old controller/bridge. Preserve working physics,
  sounds, artwork and animations, including the helpers they depend on.
- Build a mapping ledger from the exact profile and factory manual. For each
  device record: **family, manual/service ID, physical purpose, VPX object,
  input event or output callback, polarity/units, feedback owner, evidence and
  verification status**. Mark missing geometry and unrepresented outputs.
  Names such as `sw29` are evidence to check, not proof of a mapping.

Do not invent IDs, objects, ball counts or mechanism behavior to fill a gap.
If an input is unavailable, record the missing evidence and continue only with
independent, verified mappings. Keep table-specific records beside the table,
not in this plugin repository.

### 2. Prepare the table and installation

- Enable the plugin in the table's same-named `.ini` (or VPX settings):

  ```ini
  [Plugin.Kiki]
  Enable = 1
  ```

- Stage the matching image as described in [Install](#install) and the
  [plugin README](https://github.com/Kiki-pinball/kiki-vpx-plugin/blob/main/README.md#install). Check for a table-local
  `kikicontroller.vbs` override; it takes precedence over the bundled loader.
- **New table:** create a VPX Timer item named `KikiTimer`. Script alone does
  not create it. Add the physical devices and sensors listed in the ledger.
- **Existing table:** retain its `PinMAMETimer` or use `KikiTimer`; remove or
  disable the duplicate poll path. Inspect custom timer handlers before
  removing them. Keep unrelated animation, sound and physics timers.
- If the table will own lamp/GI/motor output, add or retain one output timer
  and wire the [output reader](#lamps-gi-mechs). Configure display presentation
  separately using the [README](https://github.com/Kiki-pinball/kiki-vpx-plugin/blob/main/README.md#configuration); booting a
  controller does not create a table-specific ScoreView layout.

### 3. Add the script, or merge it into the existing handlers

Do not paste a second `Table1_Init`, key handler, `Controller` declaration or
timer handler into a port. Use the actual table name in place of `Table1`.

| Script location | Required change |
| --- | --- |
| Bootstrap | Create `Kiki.Controller` once, before `LoadKiki`. Remove the old `controller.vbs` / machine-script load, `LoadVPM`, old controller creation and external emulator launch. The injected loader supplies `core.vbs` and `VPMKeys.vbs`. |
| Options and identity | Set `UseSolenoids = 1`; choose one lamp owner (normally `UseLamps = 0`). Put `BallSize`, `BallMass` and other core options before `LoadKiki`, which evaluates them while loading core.vbs. Call `LoadKiki` once with the profile or set name. Preserve `cGameName` if used for table settings; it does not select the Kiki machine. |
| `_Init` | Replace `vpmInit Me` with `KikiInit Me`, replace old `Controller.Run` startup with `KikiStartGame True`, and check `Controller.Running` before machine-dependent setup. Prefer saved balls; initialize physical helpers and explicitly report occupied/rest contacts. Register verified flipper EOS once. |
| `_KeyDown` / `_KeyUp` | Preserve local plunger, nudge and sound behavior; send both edges to `vpmKeyDown` / `vpmKeyUp`. Remove duplicate cabinet-switch writes. Handle explicit reset as described below. |
| Switch events | Translate every old ROM number to the ledger's manual/service ID. Report both edges for held contacts; use `Controller.PulseSwitch` for momentary hits. Replace table calls to `vpmTimer.PulseSw`. |
| Output callbacks | Register each verified driver after `LoadKiki`; preserve the existing physics/sound handler it should drive. Register high drivers with `KikiAddSolenoid`. Add lamp, GI and motor mappings under one owner per queue. |
| `_Exit` | Add `KikiExit` to an existing exit handler, retaining its other cleanup. If there is no handler, `KikiInit` supplies one. |

`LoadKiki` makes VPM helpers available; API familiarity is not proof of physical
ball preservation. Replace virtual-ball storage following
[physical mechanics and lighting](table-mechanics.md). A blank table still needs
a physical trough, serve path, playfield and output mappings before it is playable.

**Inspect inherited hooks.** `KikiInit` only installs `KikiTick` when
`MotorCallback` is empty. If the table already owns that callback, compose its
existing work and `KikiTick` into one callback, calling each once per poll;
do not leave a second timer calling `KikiTick`. Otherwise EOS, high drivers and
`vpmTimer` pacing can silently stop. Existing pause/unpause handlers also survive
`KikiInit`; they must set `Controller.Pause = True` when paused and `False`
when resumed. The default handlers do this automatically. The plugin recognizes
the original pair of empty defaults in an older table-local `kikicontroller.vbs`
and forwards them in memory without editing the file. A custom handler still
owns its work. With `PauseWithVPX` enabled (the default), Spike 2 freezes its
game clocks. Other systems retain their previous behavior.

**Distinguish two restarts.** A firmware-requested reboot replays the plugin's
held-switch mirror. The loader's `KikiRestartGame` (normally F3 / `keyReset`)
instead calls Stop/Run, which clears that mirror and resets `vpmTimer`.
After it returns, the table must republish current trough/lock occupancy,
host-owned contacts and EOS state from its physical model, and rearm any required
scheduled work. For the default key path, do that after `vpmKeyUp keycode` when
`keycode = keyReset` and `Controller.Running` is true. Do not wait for new `Hit`
events or an EOS angle change, and never reseed balls on reset. The loader does
not implement this table-specific state synchronization for you.

### 4. Verify and hand off

Keep static findings separate from observed play. An AI agent must not mark an
unrun check as passed; hand it to the tester with the exact remaining action.

| Check | Required evidence |
| --- | --- |
| Script and objects | Compile-check in the target VPX environment; no duplicate declarations/handlers or missing objects; embedded/sidecar agreement; every mapping has a source. |
| Loaded installation | Record actual VPX/plugin/runtime versions and hashes, selected profile, loader override if any, and the run log. Check startup errors and the resolved cabinet map. |
| Startup and presentation | Controller starts, then the ROM reaches its expected attract/service state. `Running` alone does not prove game initialization. Verify the intended display and a single audio path. |
| Inputs and outputs | Test start/coin/flipper/service keys, one held switch's two edges, a bounded pulse, EOS rest/travel/return and every mapped output family. Confirm one reader per change queue. |
| Physical play and reset | Test serve, jam sensor, shooter lane, natural drain, locks/VUKs and multiball as applicable. Compare ball IDs/count and occupied switches before/after reset; no replacement balls. |
| Exit and reopen | Release inputs, stop cleanly, then reopen without stale state or doubled pollers. |

During interactive verification, foreground VPX and confirm that physics advances
(`GameTime`, ball samples or an unpause log). If it remains paused, move focus
away and back, then verify advancement before diagnosing a stalled mechanism.
Launch interactive tests only when requested. Record static results, service
results, gameplay results, provisional calibration and unresolved gaps separately;
use the [mechanism record](table-mechanics.md#mechanism-record-and-regression-scenarios)
for toys and moving assemblies.

## The numbering contract

**Everything is addressed by the factory manual's reference numbers.** A switch
is its Switch Reference callout, a coil is its Driver Reference number, a lamp
is its Light Reference number — *not* the node address the wiring diagram prints
as `1-SW-16`. Unknown writes are rejected and logged; a wrong but valid ID can
operate the wrong device. Check both the mapping and the log if a switch seems dead.

One spelling per operation:

```vbscript
Controller.Switch(11) = True          ' close switch 11 (manual number)
Controller.Switch(11) = False         ' open it
Controller.PulseSwitch 47             ' momentary hit (standups, spinners, coin chutes)
Controller.PulseSwitch 21, 250        ' momentary with a custom hold, 20..5000 ms
Controller.SetSwitchById "C9", True   ' cabinet switch with no number
Controller.PulseSwitchById "C9"       ' momentary, by string id
```

A pulse is closed and released by the plugin; without a hold argument it uses
`Controller.PulseMs` (60 ms unless the table sets it once after `LoadKiki`).
Never pulse through `vpmTimer.PulseSw` in table code — the hold would depend
on core.vbs's 40 ms tick instead of the plugin's timer.

For example, if the ledger verifies a held contact at ID 29 and a momentary
contact at ID 33, with VPX objects named `sw29` and `sw33`, add:

```vbscript
Sub sw29_Hit   : Controller.Switch(29) = True  : End Sub
Sub sw29_UnHit : Controller.Switch(29) = False : End Sub
Sub sw33_Hit   : Controller.PulseSwitch 33 : End Sub
```

Use the actual object's event (for example `_Spin` for a spinner). Initialize
held contacts from actual occupancy/position after startup; these event handlers
alone cannot report a ball already resting on a switch. True means contact
closed, which is not universally the same as a ball blocking an opto.

## The Controller object

The table's initial `CreateObject` injects the loader. `LoadKiki` then configures
that global `Controller` and resolves its cabinet roles. Beyond the
switch calls above it carries `Run`/`Stop`, `Running`, `GetSwitchById`,
`CabinetSwitch(role)`, the `Changed*` queues, and the bulk `Switches`,
`Lamps`, `Solenoids` and `GIStrings` snapshots a table applies once at start.

A numeric id written as a string (`SetSwitchById "29", True`) is the same
switch as `Switch(29)`; the string form exists for cabinet switches that have
no callout number (`"C9"`). Either way the switch reads back through
`Switch(n)` / `GetSwitchById`, and every switch the table holds closed is
re-applied when the machine restarts itself, so a trough or lock the table
reported stays reported. This does not apply to an explicit Stop/Run restart;
see [restart handling](#3-add-the-script-or-merge-it-into-the-existing-handlers).

`Controller.GetSwitchById("71")` preserves the legacy numeric readback behavior:
it returns the host's last-write mirror, like `Controller.Switch(71)`. Existing
write-then-read table code continues to see its queued value immediately. For
nonnumeric IDs such as `"C9"`, it retains runtime-visible readback.
The numeric mirror is not proof that an ID exists in the selected profile or
that the machine accepted a write. Nonnumeric readback returns `False` when no
runtime is loaded or the ID is unknown.

Temporary node-bus admission refusals retain the switch command for the next
pump cycle. Later commands wait behind it, including complete same-node
batches, so a busy node cannot discard a flipper release or a trough change.
Output polling continues between attempts. A momentary switch's hold duration
starts when its press is accepted; its release is also retried if necessary.
An explicit stop clears pending commands and release timers.

`Controller.GetRuntimeSwitchState("71")` explicitly reads the runtime-visible
physical contact for either numeric or cabinet IDs. Use it to anchor an animation
to runtime-owned mechanism limit switches; the host mirror cannot observe those
contacts. Queued table writes can take a pump/scan cycle to appear here, and the
pump samples each ID read this way about every 10 ms; the first read of a new ID
can return `False` until it has been sampled. This is a
current contact snapshot, not an acknowledgment that the ROM has processed the
transition. It returns `False` if no runtime is loaded or the ID is unknown.

Never write a runtime-owned limit just to make the visible animation agree:
interpolate between its reported departure and arrival, and freeze when power stops.

Lamp, GI and coil outputs are 0..255 levels, never Boolean flags — in the
snapshots, scalar forms (`Lamp(n)`, `Solenoid(n)`, `GIString(n)`) and change
queues alike. Motors have their own value semantics; see
[Lamps, GI, mechs](#lamps-gi-mechs). Lamps and GI follow the fade the machine commands,
ramping to the target level rather than jumping. A coil fired twice at the
same level publishes twice: a repeated pulse is a separate physical impulse.

A table that draws the dots itself can read them from the controller:
`RawDmdWidth`, `RawDmdHeight`, `RawDmdPixels` (0..100 luminance per pixel)
and `RawDmdColoredPixels` carry the values VPinMAME's controller does, so
`core.vbs`'s `UseVPMDMD` path and a table's own DMD routine both work. A
machine without a dot matrix reports them empty, so `core.vbs` skips the DMD
the way it does for a game that has none.

## Read-only startup diagnostics

Three methods expose the runtime's verified, profile-selected diagnostics:
`GetStartDiagnostics()`, `GetProfileProbe(tag)`, and
`GetEventQueueDiagnostics()`. They do not change switches, guest memory,
saved state, or output queues. They require a plugin and runtime containing
these APIs. A profile may support only some of the evidence.

Every result includes an explicit API status: `0` means the runtime query
succeeded; `-2` means no runtime exists. Other negative values are runtime
errors. A successful query still requires diagnostic status `1` (VALID) and
profile-verified `1` before it can support a decision. Do not interpret an
unavailable result as an empty device, an unready probe, or an idle scheduler.
All arrays are zero based, and schema version is currently `1`.

`GetStartDiagnostics()` returns a matrix with 10 columns. Row 0 contains:

| Column | Meaning |
|---|---|
| 0–3 | Schema version, API status, diagnostic status, profile verified |
| 4–6 | Valid-fields mask, returned device count, runtime diagnostic version |
| 7–9 | Failed device index (`-1` if absent), failure stage, reserved (`0`) |

Rows 1 onward contain `[deviceIndex, ballCount, stateAvailable, flags,
lastEvent, auxiliaryByte, 0, 0, 0, 0]`. Find a device by `deviceIndex`, which
need not equal its row number. Flags are the low 16 state bits, lastEvent is
the next byte, and auxiliaryByte is the high byte. They are `-1` when
stateAvailable is `0`. Their interpretation belongs to the exact ROM/profile;
the plugin does not give them universal device-health meanings. The valid-fields
mask must include `4` (BALL_ACCOUNTING) or `8` (BALL_DEVICES) for device rows.
The latter does not prove reconciled total ball accounting. A failed or
unsupported snapshot returns only row 0, never stale device rows.

`GetProfileProbe(tag)` selects an exact, case-sensitive tag from the runtime's
verified profile; it does not accept a memory address. It returns a 12-element
vector:

| Index | Meaning |
|---|---|
| 0–3 | Schema version, API status, diagnostic status, profile verified |
| 4–6 | Tag found (`0/1`), entry status, byte width |
| 7–9 | Value, raw value, probe index |
| 10–11 | Valid probe count, total probe count |

The entry status must be `1` (VALID) before reading its value. A missing tag
has found `0`, entry status `0`, and value/raw value/index `-1`. An unreadable
entry retains its failure status and uses value/raw value `-1`. Overall
diagnostic status `2` means PARTIAL: other entries failed, so a caller using
that result must explicitly check this entry's status. For example, a verified
profile can publish `ball_devices_ready`; a table may use value `1` only after
checking API, profile, snapshot, found, and entry validity. `Running` alone
does not establish native game initialization. Probe values preserve unsigned
32-bit patterns as signed integers, so `-1` can also be a valid all-bits-set
value; availability is always separate.

`GetEventQueueDiagnostics()` returns a matrix with 12 columns. Row 0 contains:

| Column | Meaning |
|---|---|
| 0–3 | Schema version, API status, diagnostic status, profile verified |
| 4–5 | Walk status, returned entry count |
| 6–9 | Current task present, current included in traversal, tail matches traversal, complete |
| 10–11 | Runtime diagnostic version, reserved (`0`) |

Walk status is `0` EMPTY, `1` TERMINATED, `2` TRUNCATED, or `3` CYCLE. Complete
is `1` only for a valid verified EMPTY/TERMINATED walk with a matching tail
and no current task missing from the traversal. A current task outside the
traversal makes the snapshot incomplete even if the head is empty. A bounded
walk may return partial rows, but complete remains `0`; it cannot prove that
a task is absent.

Rows 1 onward contain `[eventId, flags, remainingTicks, isCurrent,
entryAddress, previousAddress, nextAddress, 0, 0, 0, 0, 0]`. Check every row,
including isCurrent rows, when waiting for an exact-profile task to finish.
Do not filter out a task just because its delay is negative. Addresses are
read-only diagnostic identifiers represented as signed 32-bit patterns; they
are not accepted by any setter. A failed query returns only the metadata row
with complete `0`.

Each call copies one coherent runtime snapshot while serialized against
start/stop/restart. Separate calls are separate observations, not one atomic
transaction. Poll from a table timer at a modest rate and reject unavailable
or incomplete evidence. A briefly clear fault flag, a fixed delay, or an
open switch contact does not prove that an asynchronous device operation has
finished. Recovery must preserve the table's real ball positions and use the
native lifecycle validated for that table. These diagnostics never perform
the recovery themselves.

## Simultaneous sensor inputs

`Controller.SetSwitchBatch ids, closed` queues one physically simultaneous
numeric input group. Pass equal nonempty arrays of unique manual IDs and
integer `0`/`1` closure states (at most 128); the runtime requires the group to
belong to one node. Rejected array shapes raise a script error; runtime
rejections are logged without partially applying a group. Readback reflects
the applied input scan and may lag the call.

Use this for a multi-bit absolute sensor instead of independent `Switch(n)`
writes. Each state still means **closed**, not an electrical high. For example,
Bond 60th's raw angle/status word maps to manual IDs 71–82 with
`closed(i) = 1 - ((word \\ (2 ^ i)) And 1)`. Its valid non-weak zero therefore
closes all twelve inputs. Its node firmware owns the threshold notification;
do not create that notification as a host pulse. The host geometry supplies
angle and field magnitude according to the game's configuration outputs.

This API requires a plugin containing `SetSwitchBatch` and the matching
sensor-capable runtime. It does not make an older runtime understand the
magnetic-sensor Nodebus command.

## Cabinet switches

The table never carries cabinet numbers. Each machine profile tags its
cabinet switches with a role, and `LoadKiki` asks the plugin
(`Controller.CabinetSwitch("start")`) for each one and fills the
machine-script names VPinMAME tables know:

For modules with a cabinet inventory, the inventory becomes available after successful
`Controller.Run`. `KikiStartGame` and `KikiRestartGame` then resolve any still-empty
cabinet bindings. Numeric/string overrides and intentionally blank bindings
remain unchanged. A direct `Controller.Run` caller must call
`KikiResolveCabinet` afterward. Native role lookup never loads the Stern backend.

| Name | Role | Name | Role |
| --- | --- | --- | --- |
| `swStartButton` | start button | `swEnter` | service select |
| `swTournament` | tournament button | `swUp` | service plus |
| `swTilt` | tilt pendulum | `swDown` | service minus |
| `swSlamTilt` | slam tilt | `swCancel` | service back |
| `swCoin1`..`swCoin4` | coin chutes (`coin5`/`coin6` exist on the controller) | `swLockbar` | lockdown bar / action button |
| `swLLFlip`, `swLRFlip` | flipper buttons | `swULFlip`, `swURFlip` | upper flipper buttons |

A numbered switch arrives as a number, a cabinet-only switch as its string id
(`"C9"`), a role the profile does not have stays `Empty`: it is not driven and
`vpmKeyDown`/`vpmKeyUp` return `False` for its key, so the table can bind that
key itself. The plugin logs the map it resolved when the machine starts
(`Cabinet start is switch 78 (Start Button)`), so check the log once for a new
profile. To override one, assign it after `LoadKiki`: `swLockbar = 76` binds
a switch the profile did not name, `swSlamTilt = ""` leaves a key deliberately
unbound.

`vpmKeyDown` / `vpmKeyUp` drive them from the VPMKeys bindings: flippers
(including staged upper flippers), start, `keyFront` → tournament,
`LockbarKey`, coin chutes 1–4 (pulsed, playing `SCoin` when the table defines
it), the four coin-door service buttons, slam tilt, `keyBangBack` → mechanical
tilt, `keyShowKeys` → help window, `keyReset` → `KikiRestartGame`,
`keyAddBall`. Call them after local key and sound handling, with any explicit
reset synchronization after `vpmKeyUp`; they return `True` when the key drove a cabinet
switch, which VPinMAME's `If vpmKeyDown(keycode) Then Exit Sub` form can still
use. Flipper keys deliberately return `False` after sending the switch so local
flipper handling can continue. A resolved `sw*` can be numeric, a string or
`Empty`; do not pass it blindly to the numeric `Controller.Switch` property.
Prefer the key helpers; an explicit custom binding must skip an absent role and
select `Switch` or `SetSwitchById` according to the resolved ID.

## API reference

### Lifecycle

| Call | Purpose |
| --- | --- |
| `LoadKiki profileId` | Load core.vbs/VPMKeys.vbs, configure the global `Controller`, resolve cabinet switches. Inferred profiles finish switch lookup after `Run`. Call once after the bootstrap `CreateObject`. |
| `KikiInit table` | `vpmInit` for a Kiki table. Installs `_Paused`/`_UnPaused` handlers that set `Controller.Pause` and an `_Exit` that releases held cabinet switches and stops the machine (a table that defines any of them keeps its own), keeps `UseVPMModSol` working, hooks the loader's per-tick work into the poll timer, and takes over `vpmTimer` pacing from any `PulseTimer`. |
| `KikiStartGame showErrors` | Boot the machine (idempotent). `showErrors=True` pops a message box if the plugin is disabled or the image is missing. Sets `KikiConnected`. |
| `KikiRestartGame` | Stop/Run the machine and reset `vpmTimer` (bound to `keyReset`). The table must republish physical state and rearm scheduled work; see [restart handling](#3-add-the-script-or-merge-it-into-the-existing-handlers). |
| `KikiExit` | Release held cabinet controls and stop the machine. Call from an existing table `_Exit`. |
| `KikiConnected` | Set to True after successful `KikiStartGame`; not a live readiness check and not cleared by every stop/failure path. Use `Controller.Running` for current runtime state. |

### Switches

| Call | Purpose |
| --- | --- |
| `Controller.Switch(n) = closed` | Set a switch by manual number. |
| `Controller.SetSwitchById "C9", closed` | Set a cabinet switch that has no number. |
| `Controller.PulseSwitch n` / `Controller.PulseSwitchById "C9"` | Momentary close/open, held `Controller.PulseMs` (default 60 ms). |
| `Controller.PulseSwitch n, ms` / `Controller.PulseSwitchById "C9", ms` | Momentary with a custom hold (20..5000 ms). |
| `Controller.PulseMs = ms` | Default hold for the one-argument pulses; set once after `LoadKiki`. |
| `KikiAddFlipperEos flipper, swNo` | Register a flipper's normally closed end-of-stroke contact once from `Table1_Init`; the loader reports closed at rest, open within two degrees of the end angle, and closed again on return. |

### Native system contacts (local development)

Modules with a catalog expose `Controller.SystemCatalog` as a JSON string
copied from the verified selected package. It is empty before Run, after Stop,
for a different selected profile, or when the package has no optional catalog.
Its schema and profile must match the table. This interface does not establish
a finished VPX recreation or supply playfield geometry.

`Controller.SetSystemContact(symbol, active)` resolves an exact catalog input
symbol and reports its physical state through the existing switch queue.
`active=True` means that the physical contact is actuated or the beam is broken;
the host applies the catalog's reversal to obtain the electrical open/closed
level. `False` reports the resting state. Unknown, disconnected, disabled or
wrong-profile contacts return False without enqueueing anything. Success means
queued, not that the game has processed the edge. A stopped/failed session
rejects input. There is no automatic pulse duration or forced game event.

For a table trigger representing the physical left-sling contact:

```vb
Sub SlingContact_Hit
    If Not Controller.SetSystemContact("SLING_LEFT", True) Then _
        Err.Raise 5, "Table", "Left sling contact was not accepted"
End Sub
Sub SlingContact_UnHit
    If Not Controller.SetSystemContact("SLING_LEFT", False) Then _
        Err.Raise 5, "Table", "Left sling release was not accepted"
End Sub
```

Publish actual occupied/rest contacts after startup and every Stop/Run restart.
An opto may require an electrically closed resting state; named contacts handle
that conversion. Unconnected placeholders are not physical sensors. The older
numeric `Controller.Switch(n)` interface continues to take electrical levels
for native modules, and must not receive a second polarity conversion.

`CabinetSwitch` reuses the usual roles, translating native `service_up` and
`service_down` to `service_plus` and `service_minus`. Native `action`, `launch`
and `interlock` roles can be requested explicitly when present; no lockbar/action
equivalence is assumed. Absent roles return an empty string. Typed outputs still
require one consumer of `SystemSignals` and explicit table bindings; legacy
`ChangedSolenoids`/lamp callbacks do not replace typed RGB, servo or axis signals.
Mechanisms return measured position/home state through `MotionFeedback`.

### Native output callbacks (local development)

Tables using the typed native stream can bind handlers through the shared tick:
`KikiAddSystemSignal kind, controllerId, number, "HandlerName"`. Register before
starting the game and use the selected package's exact output addresses.
Registration is indexed by all three fields; registering that tuple again
replaces its handler. Different boards, or a servo's target and enable, remain
separate bindings even when their device numbers match.

For example, a module can declare SPEAKER_LEFT1 as
RGB output `(2, 72, 0)`. If the table's corresponding VPX light is named
`SpeakerLeft1`, its binding is:

```vbscript
KikiAddSystemSignal 2, 72, 0, "SpeakerLeft1Output"

Sub SpeakerLeft1Output(kind, controllerId, number, flags, value, speed, acceleration, deceleration, timestampUs)
    Dim color : color = CLng(value)
    SpeakerLeft1.Color = RGB((color \ 65536) And 255, (color \ 256) And 255, color And 255)
    If color = 0 Then SpeakerLeft1.State = 0 Else SpeakerLeft1.State = 1
End Sub
```

Every handler receives all nine original fields, in the order shown. Kinds are
1 = eight-bit PWM mask, 2 = RGB24, 3 = servo target, 4 = servo enable,
5 = duty percent, 6 = axis target. A PWM mask is a repeating bit pattern,
not a linear 0..255 intensity. Duty percentages, angles and axis coordinates
may be fractional. Servo-target flag 1 means degrees (0 means raw 0..255);
axis flags 1/2/4 mean powered/homing/millimetres (otherwise degrees). Axis
speed, acceleration and deceleration retain those units per second(/second).
The module contract and package inventory are the authority for each device.

`KikiTick` reads `Controller.SystemSignals` once when any native handler is
registered, routes bound outputs and discards unbound rows. A custom
`MotorCallback` must call `KikiTick` once per tick. Do not also drain
`SystemSignals` from another timer. Tables with no native bindings never access
that property, including when using an older plugin. Opted-in tables require
the current native API; missing properties and handler failures remain errors.

Delivery preserves repetitions and both pulse edges even when they share one
batch. It does not schedule physics between callbacks, calculate force or
convert typed events into legacy `SolCallback` booleans. An impulse or motion
handler must integrate the event times and calibrated mechanism response;
immediate Boolean on/off calls in one physics tick can lose a short pulse.
Timestamps are microseconds on the session clock. Independent controller
streams may interleave older times; do not sort or compare them globally.
Reset any table-owned timing baseline when restarting the session.

Stop and failure discard pending native impulses and publish off values for
known PWM, RGB, servo-enable and duty outputs. Axes retain their target/units
with powered and homing flags cleared. Servo targets are not moved to zero.
The facade retains known addresses across Stop/Run, as the existing coil path
does, so repeated stop calls cannot erase releases. The shared restart and exit
helpers deliver these final records immediately after Stop; custom lifecycle
code must also drain them before Run or disabling its timer. Bindings persist
across restarts. These helpers do not supply VPX geometry or mechanism calibration.

### Coils

With `Const UseSolenoids = 1`, core.vbs drains `Controller.ChangedSolenoids`
from the poll timer and dispatches `SolCallback(n)` exactly as it does for
VPinMAME: any nonzero level is `True`. Wire callbacks as usual:

```vbscript
Const UseSolenoids = 1
SolCallback(1)  = "SolRelease"      ' manual driver 1 -> your sub
SolCallback(3)  = "SolLFlipper"
```

For a verified flipper on driver 3 and a VPX flipper named `LeftFlipper`, the
basic callback is:

```vbscript
Sub SolLFlipper(enabled)
    If enabled Then LeftFlipper.RotateToEnd Else LeftFlipper.RotateToStart
End Sub
```

In an existing table, retain its calibrated flipper physics/sound handler
instead of replacing it with this basic example. Register
`KikiAddFlipperEos LeftFlipper, <verified EOS manual ID>` once in `_Init`;
do not copy another game's EOS number. Every registered callback, including
`SolRelease` above, must have a corresponding implemented Sub. Eject callbacks
act on the device's existing ball, never a newly created replacement.

Kiki reports coils as PWM levels. `Const UseVPMModSol = 1` additionally hands
the 0..255 level to `SolModCallback(n)` for a flasher or a coil whose strength
matters. The plugin suppresses energized events with a nonzero pulse duration
below `CoilMinPulseMs` (default 30 ms), intended to filter node self-tests.
This is a duration filter, not proof that an event is a self-test: legitimate
short pulses are filtered too. Duration 0 supplies no finite expiry and passes;
explicit kick/hold/off phases can use this form too.
Check the exact machine before changing the threshold; setting it to 0
disables filtering.

`ChangedSolenoids` stops at driver 68 because core.vbs's callback table does.
A driver the manual numbers higher (a topper, say) is registered instead and
followed through `Controller.Solenoid(n)` from the loader's tick; the sub gets
`True`/`False` on each edge exactly like a `SolCallback` sub:

```vbscript
KikiAddSolenoid 286, "SolTopper"     ' illustrative ID; verify in your profile
```

High-driver polling observes Boolean level edges, so it can miss pulses entirely
between polls and does not preserve repeated impulses at an unchanged level.
Likewise, core.vbs's Boolean callbacks suppress unchanged Boolean states; use
the level callback where repeated events or PWM matter, and verify delivery in
the target VPX/core.vbs version.

### Detailed coil events (opt-in)

Existing tables require no changes. `SolCallback`, `SolModCallback`,
`KikiAddSolenoid`, `Solenoid(n)` and the feedback stream retain their current
filtering and dispatch. Authors modifying a table can instead register a
duration-aware callback for each verified driver, after `LoadKiki` and before
`KikiStartGame`:

```vbscript
KikiAddCoil 5, "LeftSlingDrive" ' illustrative ID: verify against this machine

Sub LeftSlingDrive(level, durationMs, isResync)
    If isResync Then Exit Sub ' never replay a missed sling kick
    If level = 0 Then Exit Sub
    Dim driveFraction : driveFraction = level / 255.0
    Debug.Print "Sling drive=" & driveFraction & " durationMs=" & durationMs
    ' Apply the table's calibrated sling response here.
End Sub
```

`level` is commanded drive (0..255, zero is off), not force, current or energy.
`durationMs > 0` supplies the emulated finite pulse duration. Zero supplies no
finite duration; it can be a held output or an explicitly timed phase whose
next event changes the level. Equal positive events remain separate deliveries.
For example, the callback distinguishes a 255/19 ms pulse from a 200/15 ms
pulse and preserves repeated 200/15 ms events. These are illustrative values;
the selected runtime and profile determine the actual sequence. This exposes
the runtime's current model, not a guaranteed complete electrical waveform or a
calibrated VPX impulse. Some board paths still approximate kick/hold timing.

This stream bypasses `CoilMinPulseMs`, including startup test pulses. The table
author must define and test the mechanism's minimum useful pulse and startup
response; duration alone cannot identify a self-test. Do not drive the same
physical mechanism from both this callback and its old `SolCallback`,
`SolModCallback` or `KikiAddSolenoid` handler. Other drivers can keep their old
handlers. For an editor sling that already applies a kick, avoid adding a
second scripted kick. Physics tuning needs calibration on the particular table.

`KikiTick` drains this stream once for all registered callbacks. If the table
owns `MotorCallback`, call `KikiTick` from that callback once per tick. Registering
the same driver again replaces its handler. IDs 0..511 are accepted; use only
drivers present in the selected profile. An older plugin lacking the new API
fails at registration; unchanged tables never access the new properties.

For custom polling, use this interface instead of `KikiAddCoil`:

| Member | Contract |
| --- | --- |
| `Controller.CoilEventsEnabled = True` | Opt in; defaults false for a new controller. Repeating True does not clear events. |
| `Controller.CoilEvents` | Drains rows `[manualId, level, durationMs, flags]` in delivery order; a zero-row matrix when no events. Numeric columns are Doubles so every unsigned 32-bit duration is exact. |
| `Controller.CoilEventDrops` | Non-draining count of records discarded by this plugin queue since enable or session reset. Does not measure upstream runtime loss. |

Give the queue exactly one reader. Reading it does not consume legacy or DOF
events. Raw levels can disagree with the filtered `Solenoid(n)` snapshot.
Normal flags are 0. Bit 0 (mask 1) means **state resynchronization**:
apply the current level to continuous mechanisms, but never fire a new impulse
or interpret its zero duration as a new indefinite hold command. No remaining
pulse duration is implied. `isResync` is that bit in the callback helper.

The queue holds 4096 records. On overflow it discards pending history and counts
discarded records until the next read, which returns current raw levels for
all previously observed drivers, including off levels. This recovers held
state without replaying lost kicks; missed impulses cannot be reconstructed.
Enabling midway through a run also begins with flagged current levels, followed
by new events. Guest restart discards prior history and sends flagged off
levels before new guest events. Stop likewise replaces history with flagged off
levels so Stop/Run cannot leave a mechanism energized; it preserves the opt-in
choice. Session resets clear the loss counter. Disabling clears the queue and
counter. Start a new controller to restore the default disabled choice.

### Lamps, GI, mechs

As on a modern VPinMAME table, `UseLamps` stays 0 and the table drains the
change queues from its own lamp timer; each drains on read, so read each
exactly once per frame:

| Queue | Row contents |
| --- | --- |
| `Controller.ChangedLamps` | Manual lamp ID, 0..255 intensity |
| `Controller.ChangedGIStrings` | Manual GI ID, 0..255 intensity |
| `Controller.ChangedServos` | Manual motor ID, value interpreted for that motor |

Handle each returned matrix before reusing its variable for another queue.
For example, with one VPX timer item named `OutputTimer` (enabled, interval 10 ms)
and a light named `Insert17`, this maps one illustrative lamp:

```vbscript
Sub OutputTimer_Timer
    Dim changes, i
    changes = Controller.ChangedLamps
    If IsArray(changes) Then
        For i = 0 To UBound(changes, 1)
            Select Case changes(i, 0)
                Case 17 : Insert17.State = changes(i, 1) / 255
            End Select
        Next
    End If
End Sub
```

Replace ID 17 and `Insert17` using the ledger; extend this single reader for
all mapped lamps. Apply the same matrix traversal separately to GI and motors.
Rows are accessed as `changes(i, 0)` / `changes(i, 1)`, not `changes(i)(0)`.
Use the bulk `Lamps` and `GIStrings` snapshots for an initial paint, with the
same mappings. Those snapshots are one-dimensional arrays indexed by manual ID;
do not traverse them as change rows. An empty change queue leaves cached output
unchanged. After explicit controller Stop/Run reset, invalidate visual caches,
repaint the snapshots and resume polling independently of physical switch replay.
See [the lighting procedure](table-mechanics.md#initial-paint-updates-and-reset)
for RGB channels, fades and illuminated primitives.

`ChangedServos` and `Controller.Servo(n)` use the motor's manual ID, a separate
space from lamp/coil IDs. Values may represent drive levels or signed positions;
follow the profile's output kind and physical mechanism, not the property's
historical name. Do not divide every motor value by 255 or treat it as Boolean.
An empty queue alone proves neither that the machine has no motor nor that it
has been mapped correctly.

An I2C servo arrives in `ChangedServos` as `(i2c controller << 8) | channel` with its
commanded pulse width in microseconds; `Controller.Servo(n)` returns the same value.
A release adds no row: the mechanism keeps its last command.

Only one reader may own a queue. The loader declares `UseLamps = 0` unless
the table does, so core.vbs's own timer leaves `ChangedLamps` to the table;
a table that wants core.vbs's `vpmMapLights` path instead sets
`Const UseLamps = 1` and must not drain `ChangedLamps` itself.
Also inspect inherited `GICallback` / `GICallback2`: core.vbs reads
`ChangedGIStrings` when either is installed, even with `UseLamps = 0`. Choose
that callback path or the table's GI reader, not both.

The scalar snapshots `Controller.Lamp(n)` and `Controller.Solenoid(n)` return
the same 0..255 level as their bulk `Lamps`/`Solenoids` forms, so test them with
`<> 0` rather than against `True`.

### DOF cabinet feedback

The machine's own switches, lamps, GI and coils reach VPX's DOF plugin without
any script: sampled switch/lamp/GI changes and queued coil transitions are sent
as `W`, `L`, `G` or `S` events numbered by the factory manual. DOF reads its
config from the `kiki_<controller id>` row,
`kiki_mygame_le-1.15.0` for `LoadKiki "MYGAME_LE/1.15.0"` (see the README's DOF
section).

Events the table defines itself go through `KikiDOF` and reach DOF directly as
`E` events, matched against the same `kiki_...` row.

```vbscript
' in coil/event handlers:
KikiDOF 101, DOFOn                       ' on/off event
KikiDOF 107, DOFPulse                    ' momentary event
KikiDOF 102, KikiDOFState(enabled)       ' from a Sol callback's Enabled flag
```

Shared event-number convention across Kiki tables:

```
101 Left Flipper (on/off)    102 Right Flipper (on/off)
103 Left Slingshot (pulse)   104 Right Slingshot (pulse)
105 Pop Bumper (pulse)       107 Trough Release (pulse)
108 Auto Plunger (pulse)     109+ table-specific ejects / mechs
```

### Backglass (.directb2s and .B2SPro)

`LoadKiki` opens `B2S.Server`. Name the backglass after the table or its
folder, for example `mytable.B2SPro` beside `mytable.vpx`. No script changes
are needed. Old calls to `KikiStartBackglass` and definitions of
`B2ScGameName` produce a warning in the VPX log.

For Pro files, install the [B2S Pro plugin](https://github.com/KWildman69/B2S-Pro-Plugin/releases)
in VPX. On Windows, launching a Kiki table with its Pro backglass through
Gadget registers the bridge and selects the renderer for that table.
DirectB2S files can still use the standard VPX B2S renderer.

For setup without Gadget, create `plugins/kikib2s/plugin.cfg` beside the
`kiki` plugin folder. Copy the library filename from the installed Kiki
plugin's `[libraries]` entry, keeping the relative path to that folder.
For example, the Public Windows edition uses

```ini
[configuration]
id = "KikiB2S"
name = "Kiki B2S Pro bridge"

[libraries]
windows.x64 = "../kiki/kiki-plugin.dll"
```

Enable Kiki, KikiB2S and B2SPro for the table. Disable B2S and B2SLegacy
so only one plugin registers `B2S.Server`.

In the Designer, use the Kiki table's device numbers for lamp, solenoid,
GI and switch triggers. The bridge shares the live state of those devices.
It has no ROM name of its own and emits no DOF events. Short pulses between
renderer samples can be missed. Mechanical reel positions and segment
scores are outside these four groups.

### Sound helpers

`SoundFX`, `SoundFXDOF`, `SoundFXDOFALT`, `DOF`, `DOFALT` are the stock
`controller.vbs` helpers, provided here (Kiki tables don't load
`controller.vbs`). `SoundFX(sound, DOF_toy_category)` mutes a mechanical sound
when the user has configured that toy for DOF-only. `DOF` and `DOFALT` both
deliver through `KikiDOF`, so a ported table's
existing `DOFALT 120, DOFPulse` / `SoundFXDOFALT(...)` calls work as they
are. The DOF constants (`DOFContactors`, `DOFShaker`, …,
`DOFOff`/`DOFOn`/`DOFPulse`) are defined by the loader.

## Names the loader owns vs. names you own

The loader declares Kiki-internal globals, the `sw*` cabinet names, plus
the shared VPM/DOF globals that `controller.vbs` would normally provide
(`Controller`, `B2SController`, `B2SOn`, `B2SOnALT`, `DOFeffects`, the `DOF*`
constants). The shared names declared through `KikiDeclare` yield to definitions
the table already has. Keep Kiki-internal names reserved; do not redeclare them.
The table may own these names:

- `Controller` — your table creates it with `CreateObject("Kiki.Controller")`;
  the loader reuses that object.
- `cGameName` — if your table uses it (e.g. for `SaveValue`/`LoadValue` keys).
- any `sw*` name — assign it after `LoadKiki` to override what the profile
  resolves.

## Minimal skeleton

This is a **bootstrap template, not a playable table**. It requires a table
object named `Table1` and one Timer item named `KikiTimer` (or the retained
`PinMAMETimer`). Replace `REPLACE_WITH_EXACT_PROFILE_ID` with the profile you tested or the SPIKE 2 set name.
Add verified devices, callbacks and state synchronization from the workflow
above; the snippets in the API reference use illustrative IDs, not a universal
wiring map. Verify the sample ball size/mass and implement the physical-state
hook, which deliberately raises an error until supplied. Keep only one copy of
each handler in an existing script.

```vbscript
' Bootstrap template for a new table or an existing-table conversion.
' Merge handlers; replace Table1 with the actual table name.
' Requires the Kiki plugin and one KikiTimer or PinMAMETimer editor item.
' Replace the profile, verify ball size/mass, and implement physical-state
' publication before play. This template deliberately stops at that missing hook.
Option Explicit

Const TableProfileId = "REPLACE_WITH_EXACT_PROFILE_ID"
Const BallSize = 50, BallMass = 1
Const UseSolenoids = 1, UseLamps = 0

Dim Controller
Set Controller = CreateObject("Kiki.Controller")
LoadKiki TableProfileId
' Register verified SolCallback / SolModCallback / KikiAddSolenoid handlers here.

Sub Table1_Init
    KikiInit Me
    KikiStartGame True
    If Not Controller.Running Then Exit Sub
    ' Initialize retained physics/mechanism helpers before publishing contacts.
    ' Prefer saved editor balls. Never seed an extra set alongside them.
    PublishTablePhysicalState
    ' Register verified flippers with KikiAddFlipperEos once, here.
End Sub

Sub Table1_KeyDown(ByVal keycode)
    ' Keep local plunger, nudge and sound handling here.
    vpmKeyDown keycode
End Sub

Sub Table1_KeyUp(ByVal keycode)
    ' Keep local key-release handling here.
    vpmKeyUp keycode
    If keycode = keyReset And Controller.Running Then
        PublishTablePhysicalState
        ' Rearm required table work cleared by vpmTimer.Reset; never create balls.
    End If
End Sub

Sub PublishTablePhysicalState
    ' Replace this error with verified occupancy/rest/EOS writes from the table's
    ' physical model. Publish open as well as closed host-owned contacts.
    ' Do not infer occupancy from ball count or write runtime-owned contacts.
    Err.Raise vbObjectError + 513, "PublishTablePhysicalState", _
        "Implement this table's physical switch mapping before play."
End Sub

Sub Table1_Exit
    KikiExit
    ' Keep any other table cleanup here.
End Sub
```

## Display renderer versions

Older VPX builds use the ScoreView plugin and `.scv` layouts. Nixie builds use
`[Plugin.Nixie]` and `.nix` layouts, whose content is nested under a target such
as `- ScoreView`. The output-window settings remain `[ScoreView]`; keep explicit
`ctrl://kiki/display?id=1` main-screen source selection when converting layouts.
See the [installation and display examples](https://github.com/Kiki-pinball/kiki-vpx-plugin/blob/main/README.md) for both formats.

## Optional fast flippers

Set `[Plugin.Kiki] FastFlippers = 1` in the global VPX INI to request immediate
player response. A table INI can set `0` or `1`; remove its key to inherit the
global value. Default: off. Values resolve at player startup. An unmodified
table remains on its normal coil path regardless of this preference.

The current contributed loader provides `KikiFastFlipper`. Tables using the
class need that loader version. Its runtime capability is optional: older
engines and unsupported rule types automatically retain game coil control.
Do not copy the loader beside the table.

`KikiFastFlipper.Init` also calls `Controller.ConfigureFastFlippers True` to
declare table support for the add-on UI. On Paged UI hosts, this reveals the
Fast flippers option; it remains hidden on tables without an initialized adapter.
The declaration resets on table exit, not when a flipper's motion is reset or
its rule is temporarily disarmed. It does not enable the preference or bypass
runtime rule qualification. Existing opted-in tables using the contributed
loader require no table edits. Older plugins without this UI declaration API
continue to use the adapter normally.

```vbscript
' After LoadKiki; replace these IDs with verified profile mappings.
Dim FastLeft : Set FastLeft = New KikiFastFlipper
FastLeft.Init 9, 3, "SolLFlipper"

' In existing KeyDown, after vpmKeyDown keycode:
' If keycode = LeftFlipperKey Then FastLeft.Key True
' In existing KeyUp, after vpmKeyUp keycode:
' If keycode = LeftFlipperKey Then FastLeft.Key False

' Point the existing single coil dispatcher here instead of SolLFlipper:
Sub FastLeftCoil(enabled)
    FastLeft.Coil enabled
End Sub
' With core.vbs ownership: SolCallback(3) = "FastLeftCoil"
' From an existing frequent physics timer: FastLeft.Update
' On pause, controller restart/reset and exit: FastLeft.Reset
```

`Init(switchId, driverId, callbackName)` registers one Boolean physical handler.
`Key(closed)` changes local input; it does not replace `vpmKeyDown`/`vpmKeyUp`
switch delivery. `Coil(enabled)` receives the existing dispatcher output.
`Update` observes permission changes even without an input edge. `Reset` releases
motion and any held button switch. `Active` reports current immediate control,
not merely the requested setting. Keep EOS reporting and calibrated physics,
ball capture, animations, sounds and DOF inside the existing handler. Do not
also invoke it directly from the key or coil dispatcher. Duplicate callbacks
are suppressed. No additional output queue consumer is created. Keep the table's
existing `UseSolenoids` mode; `UseSolenoids = 2` is not this opt-in contract.

`Controller.FastFlippersRequested` is the effective preference.
`Controller.GetSwitchRule(switchId, driverId)` is observational: `1` means the
simple held-button reflex is armed, `0` disarmed, `2` an explicit CPU drive,
and `-1` unavailable/unsupported/busy/stale. The capability supports qualified plain LPC1313 nodes and paired
flippers through the optional system-module permission query. For paired flippers,
use the physical button and power-winding IDs, and feed the combined power/hold
state into `Coil`. Permission requires both windings armed, normal polarity,
a live controller worker and a valid watchdog. Service/CPU drives retain native
ownership; stale or stopped native workers explicitly disarm. The ordinary module
output path retains the game's debounce configuration. Complex/conditional, delayed, staged and
multi-input rules fall back. No game-memory offsets or coil-level inference are
used. The helper observes fresh permission before actuation, uses at most 50 ms
of grace for a busy read, and honors explicit disarm immediately. CPU drives
retain native ownership. Release never waits for emulator confirmation.

Reset before restarting/stopping the controller and on pause; resume requires
fresh player input. Qualification requires rapid presses, simultaneous holds,
release before acknowledgement, tilt/game-over/ball-end disable, service coils,
pause/reset/exit and ordinary fallback tests. Synthetic tests establish the
adapter behavior; they do not establish destination playability or measured
latency. Fast flippers do not fix missing switch edges or drain sensing.

Installed profiles can specify a FastFlippers default. Explicit saved table and global settings take precedence.
