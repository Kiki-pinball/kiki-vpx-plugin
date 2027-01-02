# Kiki VPX plugin

[Project home](https://github.com/Kiki-pinball/kiki) | [Get started](https://github.com/Kiki-pinball/kiki/blob/main/GETTING_STARTED.md) | [Report a problem](https://github.com/Kiki-pinball/kiki/issues/new)

The plugin links the Spike runtime directly. Additional systems use
[installed profiles](docs/installed-systems.md). Their packages supply
module bindings, defaults and any system-specific Diagnostics setting.
Existing tables keep their exact profile IDs. Playback uses local files
and requires no account or running management application.

Build against an SDK staged from [Kiki](https://github.com/Kiki-pinball/kiki). The plugin does not pin a Kiki commit: a release's `release.lock.json` in Kiki names the plugin commit, and the build is told which Kiki commit is approved.
See [licensing status](LICENSES.txt) before distribution.

**CPU selection on x86-64 hosts** — Leave `CpuBackend` empty in `[Plugin.Kiki]`.
The launch package uses Dynarmic for SPIKE 2. Clear an unsupported override
before starting the table. This leaves existing saves and table settings intact.

**Upgrading from VPX 10.8.1?** Install Visual Pinball X 10.9 before updating the Kiki plugin. This and future plugin updates require VPX 10.9. Review your input, display and nudging settings after the upgrade.

The Windows package pairs the Visual Pinball X 10.9 plugin with its matching
`kiki_runtime` shared library. The game firmware runs
inside VPX's address space and publishes its display, lamps, GI, coils,
switches and audio on VPX's message bus (the generic CTLPI "Controller"
contract, so PUP / DOF / renderers consume them unmodified). Tables get a
`Kiki.Controller` script object.

## Install

The Windows ZIP contains the plugin, the matching runtime, supporting
libraries and notices in `kiki/`, plus the table author guide in `docs/`.
Close VPX, back up your existing configuration and copy the complete
`kiki/` folder into the active VPX installation's `plugins/` directory.
Check that `plugins/kiki/kiki-plugin.dll` and
`plugins/kiki/kiki_runtime.dll` are side by side. No separate
application is required.

Follow the [game preparation guide](https://github.com/Kiki-pinball/kiki/blob/main/GETTING_STARTED.md#3-prepare-the-game)
for the table-relative layout. See [Configuration](#configuration) for
profile lookup and folder overrides. Enable the plugin in the table INI.

```ini
[Plugin.Kiki]
Enable = 1
```

## Configuration

**Pause with VPX** defaults to on. Set `PauseWithVPX = 0` under
`[Plugin.Kiki]` globally or in a table's INI to keep the Spike 2 game running
when VPX pauses. The setting applies on the next pause request. Resume still
works if you disable it while paused. Both P and focus changes rely on VPX
sending table events and the table forwarding them through `Controller.Pause`.
Use the matching plugin, loader and runtime package. Older runtimes may lack
the pause export.

`ShowStartupMessages` under `[Plugin.Kiki]` controls the initialization message
on the main LCD. The plugin defaults to `1`. Set it to `0` in the table's own
`.ini` or use the plugin's Game settings. Restart the table to apply changes.
A launcher may supply a per-game preference through the same setting.

**Initializing - Please wait** appears only for a valid INITIALIZING sample
on a supported profile. COMPLETE clears it. Missing,
malformed, unsupported and uncertain observations also leave the frame clear
and confer no readiness. After 90 seconds in one generation the message
expires. A new initialization generation can display it again. The indicator
never changes guest pixels or blocks, retries or grants Start. Older runtimes and profiles
without this optional capability keep their existing display behavior.
Coverage depends on the exact runtime profile and game version. The plugin
never infers readiness from attract animation or elapsed time.

An empty `CpuBackend` in `[Plugin.Kiki]` selects `dynarmic` for SPIKE 2.
Automatic selection and an explicit
`dynarmic` setting use normal saves, score eligibility and Insider Connected
settings.

Use the exact lowercase name in the table's own `.ini`. Restart the table
after a change. The plugin checks the selected CPU before loading the ROM
and checks the active CPU and platform before starting play. It stops if
the selection is unavailable or mismatched. Clear old `unicorn` and `portable-c`
overrides to return to automatic selection.

On Linux, `KIKI_CPU_BACKEND` can select a backend when the table setting is
empty. The same session rules apply to explicit environment overrides.

An existing table can keep its `ProfileId`. For SPIKE 2 the table can also
[select a ROM by name](docs/installed-systems.md). A typical script uses

```vbscript
LoadKiki "DEADPOOL_LE/1.16.0"
```

The installation ID is the lowercase profile with the slash replaced by a
dash. For SPIKE 2, Kiki finds ZIPs in `pinmame/roms` beside the table.
Existing images stay in `kiki/images`. By default the plugin shares saved
progress with other Kiki hosts. On Windows the folder is
`%LOCALAPPDATA%\Kiki\Saves\<installation-id>`. The first launch brings over
existing table saves. Use `ImagesPath` and `StatesPath` to change either parent
folder. If neither is set, an existing table-relative `kiki/root` installation
keeps its legacy layout.

For profiles that support ROM sets, the plugin checks the following paths
in order. It uses the first match and reports a broken installation instead
of silently switching to another copy.

1. The installation ID plus `.zip`, for example `images/deadpool_le-1.16.0.zip`.
2. The extracted folder named for the installation ID.
3. The extracted folder named for the internal game directory and exact
   version. For instance, `BATMAN_66/1.14.0` accepts `images/batman-1.14.0/`
   when `images/batman_66-1.14.0/` is absent.
4. For SPIKE 2, another ZIP for the same cabinet, identified from the
   game inside. Kiki uses the closest revision. Specify the filename
   when several files are equally likely.

Keep compact VPMU SPIKE 2 sets zipped. A stored, unencrypted archive has
`game` and assets at the top level, system libraries in `root/` and the
kernel in `boot/zImage`. Kiki supplies the media and graphics interfaces.
Full Kiki ZIPs and extracted installations still work. Gadget can prepare
a compact set from a raw card. If Kiki picks the wrong profile, [change the
ROM association](docs/installed-systems.md#change-the-rom-profile) for that ZIP.

Saves follow the installation ID, for example `states/deadpool_le-1.16.0/`.
Let Kiki create the save directory on first launch.

Other VPX plugins see the controller as `kiki::<installation id>`. Serum keys
its colorization on the id part: `serum/game_le-1.15.0/game_le-1.15.0.cROMc`
beside the table. DOF reads its table configuration from a
`kiki_game_le-1.15.0` row (see [DOF](#dof)). PUP looks for
`pupvideos/kiki/game_le-1.15.0/`, then `pupvideos/game_le-1.15.0/`, and its
triggers see the same `W`/`L`/`G`/`S` events DOF does.

Everything else in `[Plugin.Kiki]` is optional:

```ini
ImagesPath = ...          ; override the versioned image root (absolute, or relative to the table)
StatesPath = ...          ; override the versioned state root (absolute, or relative to the table)
NodeLcdBankPath = bank    ; numbered P6 PPM folder (absolute, or relative to the table)
PlayerUuid = ...          ; canonical Insider Connected player UUID for new sessions
Control = 1               ; run the debug control server (default off)
ControlPort = 47800       ; control server TCP port (default 47800)
ControlBindAddress = ...  ; listener address (default 127.0.0.1)
Debug = 1                 ; enable verbose Nodebus capture and console diagnostics (default off)
DebugPath = ...           ; folder where debug run logs are stored (absolute, or
                          ; relative to the preferences folder; defaults to <prefs>/kiki)
CoilMinPulseMs = 30       ; legacy duration filter; also hides legitimate short pulses
                          ; (0 disables it). Opt-in CoilEvents bypasses this filter.
IcOnline = 0              ; local Insider Connected off by default; managed launches can override
CpuBackend =              ; Automatic. SPIKE 2 uses dynarmic
TopperImage = ...         ; image of the machine's topper for VPX's Topper window (PNG, JPG or
                          ; WebP; absolute, or relative to the table); empty = no Kiki topper
TopperScreenRect = x,y,w,h ; the topper's own screen inside that image, in image pixels
                          ; (empty: a centred box 40% of the image height)
TopperScreenRotation = 90 ; degrees the machine's second display is turned clockwise before it
                          ; is drawn there (0, 90, 180 or 270; default 90)
TopperLayout = ...        ; Kiki topper layout JSON (artwork plus live LED positions;
                          ; absolute, or relative to the table); empty = none
TopperVideo = ...         ; looping topper video (non-fragmented MP4, H.264 without
                          ; B-frames; absolute, or relative to the table); empty = none
```

`NodeLcdBankPath` supplies external stored-frame media for profiles with a
node LCD, such as Batman '66 Villain Vision. Set it in the active table's
same-named `.ini`, under `[Plugin.Kiki]`; `bank` selects a folder next to that
table. It requires a runtime exporting `kiki_runtime_set_node_lcd_bank_path`.
The plugin configures that runtime instance before loading the ROM. A bad path
or unsupported profile fails startup with a configuration error; an empty
setting leaves the runtime default (including the legacy environment option).
Keep this setting per table, so another game cannot pick up Batman's artwork.
The bank is preloaded once; restart the table after editing its files.

For Batman '66 1.14.0, select the extracted folder with `0.ppm` through
`3324.ppm` for the full flash set. Use the full set rather than the legacy stand-ins.

### Session diagnostics

For optional systems, `run_root` is the parent of each session's new run directory.
Automatic [installed system selection](docs/installed-systems.md) uses a fresh
run directory under the configured state root. The linked Spike runtime has
priority for its exact profiles.

Each Stern session reserves a new `<DebugPath>/run/<profile>/<timestamp>` directory,
including when `Debug=0`; the default base is `<preferences>/kiki`. The profile
uses underscores for path separators. Rapid starts reserve distinct directories
atomically. Existing `<base>/run` logs are preserved.

`host-session.txt` identifies the profile, paths, debug setting, requested CPU
backend (`default` when `CpuBackend` is empty), plugin revision, process ID and
start time. Ordinary launches record `not_computed_at_launch` in the hash fields.
On Windows, `Debug=1` also hashes the host, plugin, runtime, table, INI, SCV,
NIX, DirectB2S and B2S Pro files. Missing files then report `unavailable`.
Basic runtime diagnostic history is independent of verbose
Nodebus recording. MinGW builds retain source-line symbols in the optimized
plugin. Keep the exact binaries when retaining a crash dump; a source revision
alone does not identify an uncommitted local build.

With any topper source set, the plugin offers VPX a "Kiki topper" renderer for
the Topper window (`[Topper] TopperOutput` in `VPinballX.ini`). One source is
drawn, `TopperVideo` over `TopperLayout` over `TopperImage`; a failing higher
source logs once and renders nothing rather than falling through, so a
misconfigured table stays visible. Without any source the plugin offers no
topper renderer.

- `TopperImage`: the image is drawn whole, and the runtime's second display (a
  machine's topper LCD, published as `ctrl://kiki/display?id=3`) is composited
  into `TopperScreenRect` once the game publishes it.
- `TopperLayout`: a JSON layout file — `{"version": 1,
  "image": "topper.png", "lamps": [{"lamp": 225, "x": 0.1, "y": 0.2,
  "radius": 0.03, "color": "#FF9000"}, {"r": 810, "g": 811, "b": 812,
  "x": 0.6, "y": 0.1}]}` — the artwork drawn with a glow per LED at its live
  output level. Lamp numbers are the factory manual's; RGB packages name
  their three channel lamps. `x`/`y`/`radius` are fractions of the artwork
  (`x` and `radius` of its width, `y` of its height); `radius` defaults to
  0.03 and `color` (mono lamps only) to a warm white. Unknown keys are
  ignored; versions above 2 draw the artwork only. Version 2 supports cropped
  photographs, switch-selected chest states and individually illuminated
  letters; see [photo scenes](docs/topper-photo-scenes.md).
- `TopperVideo`: the file loops in the window, paced by the wall clock and
  always silent. Accepted: a non-fragmented MP4/MOV with one H.264 (`avc1`)
  track, yuv420p, without B-frames. The pinned FFmpeg decoder preserves this
  playback contract and the existing RGB conversion. Failures name the file
  in the log.

`IcOnline` selects what the in-process Insider Connected service answers. It is
off by default for a direct VPX launch. Set `IcOnline = 1` to opt in explicitly,
or supply an explicit environment override when launching VPX. An existing saved
`IcOnline = 1` remains an explicit opt-in; changing the default does not rewrite
VPX settings. Neither value contacts Stern.

VPX can inherit `KIKI_RUNTIME_FLAG_IC_ONLINE` from its launch environment.
An explicit IC environment value overrides
`IcOnline`, including an explicit `0`.
These choices apply when the runtime starts; changing the launch environment
afterward does not change an already running session.

In VPX 10.9, open **Plugin Settings → Kiki → Players & Login**.
Open **Login settings** and turn on **Enable player login** on a supported
table. Restart the table if needed. You can always play without signing in.
The game assigns each scan to a position. Player keys are shortcuts, so
their numbers do not reserve positions in a game.

- For your connected Kiki IC profile, choose **Set login key** under
  **Players & Login**. Release the controls and press an unused key or
  Windows controller button. It saves immediately. Esc cancels.
- To manage all four shortcuts, open **Player keys**. Select an existing
  player or choose **Create player**, then capture a key or enter a key
  name and save. VPX can still act on the same key, so choose an unused one.
- Open **Login settings** and choose **Create local player** for a private
  record on this computer.
  The first player becomes the default. Under **Local players**, select
  another player to log in, edit their details, change the default or
  view their results. Logging in a friend leaves the default unchanged.
- Choose **Player highlights** for the last player reported by the loaded
  game. The scores and achievements shown in VPX come from this PC.
- On SPIKE 2, choose **Connect a profile** and enable Kiki IC. Choose **Connect cabinet**,
  then enter the four-character code under **Account → Connect cabinet** at
  ic.kiki-pinball.com within two minutes. **Connect with approval** adds a
  confirmation on the cabinet. Both hosts and editions share a cabinet
  identity for the same operating system user. Pairing never logs in a player.
- Use **Log in as** for the selected default or cabinet owner, or tap
  **Log in** on the website. The game chooses the slot and decides how long
  the login lasts. Local and online players can play together. Only results
  for authenticated Kiki IC players can sync. Local history stays local.
- While a connected table is running, open **Invite players** and choose
  **Start inviting**. Friends enter the code under **Account → Join as a guest**.
  Access lasts for the table session unless you grant permanent access.
  Removing access blocks new logins. The game handles existing players.
- **Player Login on Add Credit 2** is off by default. Enabling it replaces
  that credit action during Kiki games. With the optional invite shortcut,
  tap for login or hold for one second and release to start inviting.

On Windows, Gadget and the plugin share the four player shortcuts in
`kiki/player-keys.ini` under the selected VPX preferences folder. Switch back
to the other app to pick up changes. A previously saved VPX shortcut takes
priority over a Gadget shortcut in the same slot. The plugin still reads
`player-keys.txt` for slots without an INI entry.

Pairing in Gadget enables player login in VPX. Pairing in VPX enables
Gadget's **Enable Insider Connected by default** setting the next time it
opens or regains focus. Per-game overrides still apply. You can turn login
off again without losing your pairing.

Gadget is optional. The runtime manages the roster. A configured player
store takes priority over the standalone player settings. Local play works
offline. An already paired owner can use the cached profile in Kiki IC mode.
Reports can sync when the cabinet next connects during eligible table play.
Machine high scores and game save files stay on the cabinet.

Kiki publishes the machine's display on the message bus and draws nothing
itself, the same way PinMAME does. Any renderer, DMD device or colorizer that
speaks the generic display contract consumes it, and ScoreView's stock layouts
present it. What is published depends on the panel the machine actually has:

| Machine | Published as | Presented by |
| --- | --- | --- |
| Standard SPIKE 2 LCD | 1376x774 sRGB888 at native resolution, or 1920x1080 with upscaling | ScoreView's `lay16x9-lcd` layout |
| DMD machine | 128x32 luminance with a 4-bitplane identify frame, LED hardware | ScoreView's `lay4x1-dmd128x32` layout |

Nixie matches the source aspect ratio exactly. The plugin centers the native
1360x768 panel inside a 16:9 frame with eight black pixels on each side and
three above and below. Display regions still use the original panel coordinates.

A DMD is never offered as a colour or LCD source. The identify frame is what
Serum, VNI and PUP need to recognize a frame, and libdmdutil needs to drive real
DMD hardware.

Enable the renderer provided by your VPX installation and give the ScoreView
window an output. Older VPX builds use the ScoreView plugin:

```ini
[Plugin.ScoreView]
Enable = 1

[ScoreView]
ScoreViewOutput = 2   ; 2 = composited into playfield (or 1 = floating)
```

VPX development builds from 2026-10-15 rename the renderer to **Nixie**
(`plugins/nixie`, `plugin-nixie64.dll` on Windows x64). With those builds,
use `[Plugin.Nixie]` in place of `[Plugin.ScoreView]`. The `[ScoreView]`
window section and `ScoreViewOutput` remain unchanged. Keep only the intended
renderer active when updating; move the retired ScoreView plugin outside the
active `plugins` directory and preserve it for rollback.

**Pin the source when anything else publishes a display too.** ScoreView's stock
layouts resolve `ctrl://default/display`, which picks the largest source by
pixel count -- there is no per-plugin priority setting, so a second display
silently outranks the machine's own. Two cases hit this: a machine with an
insert (a 160x128 LCD insert beats the 128x32 DMD, and no stock layout matches
an insert, so the window goes blank once the game loads it), and another
plugin such as FlexDMD or B2S publishing its own source alongside Kiki.

Both are fixed the same way. Ship a `<table>.scv` beside the table -- ScoreView
prefers it over its own defaults -- naming the display explicitly:

```
Width: 128
Height: 32
Fit: Contain

Visuals:
	- DMD:
		Rect:  [0,0,128,32]
		Src:   ctrl://kiki/display?id=1
		Style: Red LED
		Size:  [128, 32]
```

For Nixie, use `<table>.nix` instead. Renaming the file alone is insufficient:
add the target line and indent the complete old content by one extra level:

```
- ScoreView
  Width: 128
  Height: 32
  Fit: Contain
  Visuals:
    - DMD:
      Rect: [0,0,128,32]
      Src: ctrl://kiki/display?id=1
      Style: Red LED
      Size: [128,32]
```

Keep the original `.scv` for older VPX installations. Nixie searches the table
stem's `.nix`, the full parent-folder name plus `.nix`, its configured layout
folder, then bundled layouts. A folder such as `Table v1.2` uses `Table v1.2.nix`.
Nixie does not automatically read legacy SCVs. Convert layouts in a custom
`LayoutFolder` too, preserving relative image files beside them. A malformed
Nixie file contributes no layouts; fallback proceeds for the requested window.

The schema accepts ScoreView, Backglass and Topper targets, but VPX revision
`ca81f4cf` advertises the Nixie renderer only for ScoreView. Do not infer routing
support from the schema alone. This presentation change does not change the
plugin's Controller display publication or runtime ABI.

`id=1` is the machine's main display and `id=3` its insert. Pinning a source
does not lock out colorization: a plugin that publishes an improved variant of a
display, as Serum does, marks it as an override and the resolver follows that
chain, so the Serum frames still win. Glass images in a layout resolve relative
to the layout file, so copy one from the ScoreView plugin's `layouts/` folder
before referencing it.

Kiki reports lamps, GI and coils as 0..255 levels, the range VPinMAME's
controller reports, so a table carried over from it needs no rescaling. The
plugin's CTLPI state sources publish the same outputs as `CTLPI_STATE_FORMAT_FLOAT`
values normalized to 0..1.

## B2S Pro

The optional [B2S Pro bridge](docs/table-script.md#backglass-directb2s-and-b2spro)
exposes Kiki's live switch, lamp, GI and coil states to the stock VPX
B2S Pro renderer. It uses a second endpoint in the same plugin module.
The main controller keeps its Kiki game ID.

## DOF

The plugin feeds VPX's DOF plugin directly, the way PinMAME does through B2S:
switch, lamp and GI states are sampled at 60 Hz and their changes go out as
`W`, `L` and `G` events; coil transitions are queued as `S` events, including
repeated pulses. Events are numbered by the factory manual, with lamp, GI
and coil values as 0..255 levels
(DOF treats any non-zero level as on unless a setting asks for the raw level).
Table-defined events from `KikiDOF`/`DOF` arrive as `E` events.
Transitions entirely between state samples can be missed. If the bounded
coil queue overflows, a warning is logged and the next feedback tick restores
the current coil levels; lost intermediate impulses cannot be recovered.

DOF picks its configuration by rom name: the controller id with `kiki_` in
front, so `LoadKiki "GAME_LE/1.15.0"` reads the `kiki_game_le-1.15.0` row of
`directoutputconfig*.ini`, one row per supported code version as with Serum.
Without that row DOF falls back to the bare `game_le-1.15.0`, which libdof
matches against PinMAME rows by prefix (`game_`), so it can bind an unrelated
PinMAME game's config.

Keep Kiki configuration rows in your local DOF files. Do not submit them to
the public DOF Config Tool or include them in public configuration uploads.

## Debug control server

The pinned runtime also publishes original switch-event timestamps and sequence
numbers through its additive `switch_history` control capability. Observers can
record ordered holds/releases without taking input ownership. Timed input replay
still requires the existing explicit switch-control handoff.

`Control` is off by default. Set `Control = 1` for a debugging session.
The runtime listens on `127.0.0.1` and `ControlPort` (default 47800) and
accepts one local client at a time. The client can observe switches, lamps
and coils and send switch input. It must negotiate support for diagnostics,
Insider Connected events and QR input.

The protocol has no authentication. Use `ControlBindAddress = 0.0.0.0` only
when deliberately allowing other machines on a trusted development network.
Existing explicit addresses still apply. Leave `Control` off for normal play.

## Table script

`assets/kikicontroller.vbs` wires a table to the controller the way
`controller.vbs` and a machine script do for VPinMAME. It ships in the
plugin's `assets` folder and is added to the table script when the table
creates its controller, so there is nothing to copy next to a table.
[`docs/table-mechanics.md`](docs/table-mechanics.md) covers physical troughs,
VUKs, ball lifetime, motors, magnets, sensors, mechanism evidence records and Kiki
lighting reference practices.
[`docs/table-script.md`](docs/table-script.md) is the table author guide: the table
layout, the numbering contract, the cabinet switches, keys, coils, lamps, DOF
and a minimal skeleton. Start with
[Create or convert a table](docs/table-script.md#create-or-convert-a-table)
for the ordered script edits, required editor objects, migration checklist and
verification evidence when the machine profile already exists. Humans and AI
agents use the same workflow; a booting controller is only the first milestone.

`QueueQrScan(payload)` explicitly sends one QR-reader payload to the running
machine. The runtime rejects a second scan until the guest consumes the first;
the plugin never scans automatically. Pair a player's QR/login code with the
same account named by `PlayerUuid` when testing Insider Connected.

## Building

Building the runtime on Linux requires the libcurl development headers
(`libcurl4-openssl-dev` on Ubuntu).

Use the [project build guide](https://github.com/Kiki-pinball/kiki#build-locally). The plugin builds against one staged Kiki SDK and reads no engine sources. Use MSYS2 UCRT64 on Windows or Linux x64 with Ninja. From the parent of the `kiki` and `kiki-vpx-plugin` checkouts, run

```sh
bash kiki/build.sh --local
bash kiki-vpx-plugin/build.sh --local --sdk "$PWD/kiki/build/local/sdk"
```

`--local` builds this checkout as it is into `build/local/` and is never promoted. Without it, `build.sh` requires a clean checkout and builds into `build/`. A candidate also needs `PROJECT_HOME` set to the runtime revision of the approved `kiki` commit (the newest commit that changed a runtime input, which the SDK records; `python -B kiki/tools/runtime_revision.py --repo kiki` prints it), which `build.sh` passes to CMake as `expected_sdk_revision`. Configure then rejects an SDK with a preview marker or one staged from any other revision. These rules are the SDK's own: `cmake/Host.cmake` includes `cmake/KikiSdk.cmake` from the SDK folder and names only the runtime library and CPU selection this plugin takes, and `tools/compose_bundle.py` runs the same file when it packages. Neither runs it unless its SHA-256, with CRs removed, equals the digest pinned in `cmake/KikiSdk.sha256` (or the file named by `-DKIKI_TRUSTED_SDK_CHECK`, the approved Kiki checkout's `runtime/cmake/KikiSdk.cmake`).

The plugin consumes the SDK's generated catalog, headers, runtime and FFmpeg, plus its own VPX headers and ANGLE libraries. Inspect `build/local/stage/` for the test pair. To create a package from the plugin directory, choose a new output directory and run

```sh
KIKI_LOCAL_PREVIEW=1 python -B tools/compose_bundle.py build/local ../kiki/build/local/sdk build/local/payload windows-mingw-x64
```

Package a local preview with `KIKI_LOCAL_PREVIEW=1` set. Preview packages cannot enter the release feed. Keep development output
separate from installed files. ARM64 supports CPU policy diagnostics only.

## Dependencies and licensing

[LICENSES.txt](LICENSES.txt)
inventories the runtime, VPX SDK, CEF/ANGLE, SoftFloat, libwebp, MOPS,
Dynarmic, static FFmpeg and compiler-runtime notice requirements.

The full x86-64 build requires both frontends from the pinned
`Kiki-pinball/dynarmic` fork. CPU staging copies the license and the notices
for its configured fmt, mcl, robin-map, Xbyak, Zycore and Zydis sources.
Configure verifies their recorded hashes. Bundle verification requires the
complete set and rejects stale engine files. Verify the selected CPU on both
platforms when upgrading, especially when reusing a build directory.

OpenH264 is retained only as an optional developer-supplied comparison oracle
under `tests/reference/`. Required decoder and playback tests use original
synthetic media and frozen reference hashes; they need no Cisco binary or
headers. For optional live comparisons, configure
`KIKI_TOPPER_OPENH264_DIRECTORY` to the binary directory and
`KIKI_TOPPER_OPENH264_INCLUDE_DIR` to a matching header root containing
`openh264/wels/codec_api.h`. These inputs are never packaged.

See [software decoder qualification](docs/SOFTWARE_VIDEO_QUALIFICATION.md).
Runtime notices must exist in the pinned local source; staging fails if they
are missing. See [source delivery](docs/SOURCE_DELIVERY.md) for matching sources and rebuild materials.

## Known gaps

- Topper photo scenes crossfade between switch-selected endpoints. Continuous
  mechanical animation is not provided; the table still owns movement and
  contact feedback from `Servo`/`ChangedServos`.
- Capacities (256 switches / 1024 lamps / 1024 GI / 512 coils) are prototype
  bounds sized to the manual numbering of the current profiles; an id past a
  bound is dropped with a one-shot warn log.
- `ChangedSolenoids` stops at driver 68, the size of core.vbs's `SolCallback`
  table. `KikiAddSolenoid` preserves Boolean polling for higher drivers.
  The opt-in `KikiAddCoil` helper delivers level, pulse duration and recovery
  status for every supported driver ID, including short and repeated pulses;
  see [detailed coil events](docs/table-script.md#detailed-coil-events-opt-in).
- Desktop only; iOS/Android would need a static build plus a JIT entitlement
  for the Kiki emulator's dynamic recompiler.

## Design

[TARGET.md](TARGET.md) describes how Kiki maps onto the VPX plugin model and
the constraints that mapping pins down.

## Editor saves and score eligibility

Editor play writes to the same saves as regular play. Adjustments and game
progress persist when you close the editor. A modified ZIP selected in Gadget
also uses the table's configured save location for the same machine and
version. Renaming the ZIP does not change that location.

SPIKE sessions can open the same save directory at the same time. Changes
from one session can overwrite changes from another.

Kiki IC accepts normal VPX play, including frontend launches, the table
picker and bare table paths. No particular play switch is required.
Explicit editor launches (`-Edit`, `-WinEdit`, `-LiveEdit`, `-PovEdit` or their
slash forms) and Gadget Run ROM are for testing. They cannot sign in a Kiki IC
player or sync results. VPX does not expose editor origin to plugins, so
F5 in an editor opened without an editor switch can still record scores.

VPX's table lock is not currently part of this decision. The staged VPX API
exposes the table path and dimensions, but no live lock state. Reading a saved
table's lock bit would not establish the state of the running table. Using
the live lock as another eligibility signal requires a host API extension.

ROM high-score resets should use the ROM's own operator menu. Do not delete
whole NVRAM files to implement a score-only reset.

## Windows runtime package

Keep `kiki_runtime.dll` beside `kiki-plugin.dll` with the graphics libraries
and assets from the same package. The generated catalog identity must match.

## Organized add-on settings

On hosts providing VPX's Paged UI API, open **Kiki** and choose **Players &
Login**, **Game settings**, **Displays**, **Diagnostics** or **Advanced**.
Projection and Second screen appear under Displays when the table supports
them. Enabling **Show second screen** reveals its size and position options.
File locations are under Advanced. Diagnostics includes the optional control
server for Gadget. Older hosts retain the legacy flat settings page.

Hidden controls retain their existing `[Plugin.Kiki]` keys. Save edited
values before turning off the feature that reveals them. Hiding a control
keeps its current live value without saving it.

## Projection brightness

VPX's Kiki add-on settings include **Projection brightness (%)**, from 0 to
500 (default 100). Supporting tables apply changes live to their projected
light. 100 preserves the table author's chosen brightness; 0 turns off only
the projected light, leaving receiving surfaces visible. VPX provides its usual
global/per-table persistence through `[Plugin.Kiki] ProjectionBrightness`.
This does not alter the main display, crop geometry, or room lighting. Tables
must opt in through `Controller.ProjectionBrightness`; see the table author guide.

## Second-screen preview

**Show second screen** in VPX's Kiki add-on settings is an independent toggle,
off by default. Supporting tables show the full secondary source in a separate
desktop overlay while keeping ScoreView unchanged. It is independent of Debug
Logs and Projection brightness. The preference is `[Plugin.Kiki]
`SecondScreenPreview`, with normal VPX global/per-table persistence.

Move a supporting table's preview live with **Second screen horizontal position
(%)** and **Second screen vertical position (%)**. Each slider covers the space
available around the preview: 0 is left/top, 100 is right/bottom. The full preview
stays on screen. Defaults are 1 horizontally and 58 vertically, below the usual
ScoreView area. Save with VPX's per-table settings controls; the keys are
`SecondScreenX` and `SecondScreenY` in `[Plugin.Kiki]`.

**Second screen size** offers Small, Medium (default), and Large on supporting
tables. `SecondScreenSize` stores 0, 1, or 2 respectively. The table retains the
display's aspect ratio and adjusts the available movement range for its size.

## Fast flippers

Optional immediate player response is available through `[Plugin.Kiki]
`FastFlippers = 1`, with normal VPX global/table inheritance (default off).
On Paged UI hosts, the **Fast flippers** control appears in the Game section
only after the table initializes a `KikiFastFlipper` adapter. The adapter declares
support automatically; enabling the saved preference alone does not expose the
control on unsupported tables. Hiding it does not change that preference.
Tables opt in through the loader's `KikiFastFlipper` adapter; unsupported tables
and runtime rules retain ordinary game outputs. See
[the table-side contract](docs/table-script.md#optional-fast-flippers).

## License

Copyright (C) 2026 Kiki Project contributors.

Original Kiki code and documentation are licensed under the
[GNU General Public License](licenses/GPL-3.0.txt), version 3 or any later version
(GPL-3.0-or-later), without warranty. Existing third-party terms and notices
remain in effect. This grant excludes branding, artwork and game data.
