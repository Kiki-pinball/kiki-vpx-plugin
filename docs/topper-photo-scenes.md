# Topper photo scenes

Set `[Plugin.Kiki] TopperLayout` to a local JSON file and clear `TopperVideo`
(video takes precedence). Enable VPX's Topper window with
`[Topper] TopperOutput = 1`. Photo scenes use the same renderer lifecycle as
version 1 LED layouts; version 1 behavior is unchanged.

```json
{
  "version": 2,
  "image": "closed.jpg",
  "crop": [0.07, 0.2, 0.86, 0.46],
  "width": 2048,
  "transitionMs": 280,
  "closedSwitch": "T3",
  "states": [
    {"image": "treasure.jpg", "switch": "T1",
     "source": [0.35, 0.24, 0.29, 0.34],
     "destination": [0.32, 0.01, 0.36, 0.81]}
  ],
  "letters": [{"lamp": 324, "rect": [0.23, 0.82, 0.035, 0.15]}]
}
```

All rectangles are `[x, y, width, height]` fractions. `crop` is relative to the
base photograph; `source` to each state's photograph; `destination` and letter
`rect` to the cropped output. Images resolve relative to the JSON. The renderer
samples the original photographs without changing them, replaces only each
state's destination patch, feathers its edges, and crossfades with smooth easing.
Output width defaults to 2048 (256–4096); height follows the base crop's aspect
ratio and must not exceed 4096. Transition duration defaults to 280 ms (50–2000).

Exactly one active switch selects its endpoint. No active contact retains the
previous endpoint during travel; conflicting contacts also retain it. Rendering
never creates switch events or drives a mechanism. The table must model its
motor and report the actual endpoint contacts independently of whether the
Topper window is visible. Fitment of an optional node remains a separate runtime
choice (`KIKI_RUNTIME_OPTIONAL_FEATURE_TOPPER=1` for an explicit launch override).

Letters isolate neutral highlights inside their rectangles. Their unlit glyphs
are darkened, while live lamp intensity (0–255) controls a gold glyph and halo.
A rising edge adds a brief highlight. This is a readability treatment for white
letter photographs, not an RGB channel correction or a general recoloring mask.
Use version 1 RGB lamp entries when actual three-channel color must be preserved.

At most 16 additional states and 64 letters are accepted. Invalid or missing
assets fail the layout with one diagnostic; all created textures are released.
No game photographs are included in the plugin package.

`kiki_topper_scene_test` exercises synthetic scenes without external assets.
On Windows it can also render a local layout through WIC and the actual scene
code: `kiki_topper_scene_test layout.json preview.ppm 1 9` selects state 1 and
lights the first nine lamps beginning at 324. Append `sequence` and use an output
directory instead of a PPM path for a 300-frame demonstration. These preview
inputs simulate contacts and lamps; they are not a recorded game session.

## Manual table controls

`Controller.TopperPreviewState` is a read/write integer: `-1` follows the game,
`0` selects the base image, and `1` onward selects the corresponding `states`
entry. A value outside the loaded scene falls back to automatic. Values outside
`-1..16` reset the property to `-1`. The override resets at game end/unload.
It affects only version 2 photo scenes; letters still follow their live lamps.
The real endpoint continues to be tracked during preview, including travel,
and returning to automatic uses the same smooth transition. Preview never
changes switches, motors, game qualification or scoring.

[The D&D table example](examples/dnd-topper-preview.vbs) defaults to
`DNDTopperManualEnabled = False`: normal play consumes no preview keys.
To opt into debugging, set it to `True` and restart the table. The adjacent
`[` (previous) and `]` (next) keys cycle through automatic, closed, treasure,
and mimic, wrapping in both directions. Automatic is included so two keys
cover both preview and returning control to the game. Holding a key does not
repeat. Ctrl/Shift/Alt combinations pass through without changing the preview.

Paste the helper into the table script, call `DNDInitTopperPreview` after
controller startup, and add the documented KeyDown/KeyUp hooks before existing
handlers. Change `DNDTopperPreviousKey` (26) and `DNDTopperNextKey` (27) to rebind
using DirectInput scan codes; `0` leaves an individual binding unassigned.
Configured VPX game/service actions and common reserved keys are protected;
duplicate preview bindings keep only the first assignment. Check additional
table-specific bindings when adapting the example. These are table play-event
handlers, not editor accelerators or global hotkeys. The brackets are unused
in the reviewed VPX keyboard configuration; arbitrary custom mappings and
other table scripts can still assign them. Cabinet buttons may send these keys.

The earlier U/I/O/Y defaults have been removed. In particular, O is VPX's
Debug Balls default, and T is mechanical tilt, so neither is suitable as a
mnemonic preview default.

## Additional lamp regions

Version 2 accepts up to 64 optional `lights` entries. Each has `rect` in cropped
output coordinates and either `lamp` (one ID) or `rgb` (three IDs in red, green,
blue order). IDs must be integers 0–1023. An optional `state` restricts a region
to image 0 (base) or a declared state index; omit it for all images. For example:

```json
"lights": [
  {"lamp":344, "rect":[0.07,0.19,0.068,0.25], "color":[1,0.64,0.12]},
  {"rgb":[307,308,309], "rect":[0.33,0.05,0.114,0.345], "state":2}
]
```

Monochrome `color` is an optional three-component 0–1 halo tint; photographed
detail keeps its own color. RGB entries cannot specify a tint. Highlight masks
and feathered ellipses dim each region while off, restore photographic detail
as its lamp brightens, and add restrained spill on surrounding scenery. RGB
regions neutralize the photograph's tint inside the mask before applying the
three live levels independently. This is a photographic approximation rather
than calibrated light transport. No synthetic flicker or game output writes
are generated. Manual scene selection does not override lamp levels.

Masks are prepared once per image, with an aggregate eight-million-pixel
budget for the detail/halo pairs; partial failures and game end release them.
State-specific light regions crossfade with their photos. Render tests cover
RGB isolation, white, partial brightness, off, mono detail, state gating and
resource cleanup. For a synthetic lighting preview, append `lighting scene`
(or `lighting off`, `red`, `green`, `blue`, `white`) to the Windows preview command.

### Aesthetic tuning without replacing photographs

`lightDarkening` at scene level sets the decorative off-state darkening from
0 (none) to 1 (full), with the original 0.78 as the default. It does not change
the independent letter masks. The D&D review preset uses **0.195**, one-quarter
of the original darkening amount.

Each light accepts `spread` from 1 (original footprint, default) to 4.
Values above 1 extend the illumination around the original center with a smooth,
rounded falloff and zero opacity at the outer edge. The unlit darkening stays
inside the original footprint. D&D uses **2.4** for the chest and lid RGB
regions; flames and eyes render above the reflected RGB spill. RGB detail is
sampled separately for each chest state so a broad glow cannot bring back
features from the closed photograph over the open one.

These are JSON settings: tweak the layout, regenerate a preview, and relaunch
the table to reload it. No image repainting or plugin rebuild is needed for
subsequent adjustments to these values. Shipping new built-in defaults still
requires repackaging their owning application. Missing settings preserve the
original rendering defaults.
