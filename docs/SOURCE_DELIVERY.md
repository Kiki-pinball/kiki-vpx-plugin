# Source and rebuild materials

The [release tools](https://github.com/Kiki-pinball/kiki/tree/main/tools)
record the exact plugin and runtime revisions. Each release links those
revisions and provides the dependency archive and rebuild instructions.
The VPX SDK contribution consists of the headers used by the plugin and
their license.

Keep the component notices with the binaries. The Windows release workflow
includes the FFmpeg source and configuration, patched emulator build inputs
and both [Windows relink kits](WINDOWS_RELINK.md) in the
[developer archive](https://github.com/Kiki-pinball/kiki/releases/tag/developer-files)
named `kiki-developer-sources-<tag>.zip`.
Check the matching emulator's [third-party review](https://github.com/Kiki-pinball/kiki/blob/main/runtime/THIRD_PARTY_COMPONENTS.md)
and resolve all outstanding redistribution questions before publishing.

The local source collector verifies build inputs and creates an engineering
archive. It includes checkout-specific information. Keep it outside releases.
