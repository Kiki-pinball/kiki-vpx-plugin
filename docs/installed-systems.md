# Selecting a SPIKE 2 game

Put the SPIKE 2 ZIP in `pinmame/roms/` beside the table. Existing compact
and full sets in `kiki/images/` also work. To use a shared ROM folder, set `ImagesPath` in `[Plugin.Kiki]`.
Keep the plugin and runtime from the same package together. Both use
the ROM directly, including the system files in the ZIP.

Use one `LoadKiki` call in your table script.

| Call | How the plugin chooses |
| --- | --- |
| `LoadKiki "DEADPOOL_LE/1.16.0"` | Look for the requested installation first, including older extracted layouts. If absent, look for a likely SPIKE 2 set for that machine. |
| `LoadKiki "dpool_116h_music"` | Select `dpool_116h_music.zip` by filename. Use this form to distinguish modified sets. |
| `LoadKiki ""` | Use a single ZIP in the images folder. A host that sets `Controller.GameName` can supply the set name before `Run`. |

Kiki reads a profile-based installation name or samples the executable
inside the ZIP. A short name such as `dpool_116h` supplies a revision hint.
Its prefix does not identify the cabinet. Modified files and unlisted
revisions can run. A nearby profile may
still have different switches or game behavior. For a table you distribute,
record the edition and revision you tested.

Existing tables can keep their profile IDs, [image paths and save
folders](../README.md#configuration). When the table names a profile, a
fallback to a nearby revision keeps that table's save ID. When you select
by set name alone, Kiki derives the ID from the game and version.

## Change the ROM profile

Gadget and VPX share `kiki-profiles.ini` in the ROM folder. In Gadget,
open **Game startup settings**, choose **ROM profile**, and save. In Lite,
use the profile menu in the game details. Select **Automatic** to clear
an override and identify the ROM again on its next launch.

You can also add an `override` line under the ZIP's filename in the INI
file. Leave any `detected` and `modified` lines in place.

```ini
[dpool_116h_music.zip]
override=DEADPOOL_LE/1.16.0
```

Remove the override to use the remembered choice. Remove the section to
detect the game again. These choices apply to every table using that ZIP.
Kiki can play from a read-only folder without storing a choice there.
