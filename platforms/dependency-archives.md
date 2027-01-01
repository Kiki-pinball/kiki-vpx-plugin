# Dependency archive integrity

`dependency-archives.json` pins the exact archives used by the four platform
staging scripts. `tools/dependency_archive.py` checks SHA-256 before extraction,
including when an archive is already cached. A missing manifest entry or a
checksum mismatch stops staging. Version-only `cache.txt` markers are ignored.

Verified archives are cached under the platform work directory's `archives/`.
Each staging invocation extracts selected inputs into a fresh directory, then
replaces only that dependency's named directory after successful extraction.
CEF contributes the two libraries and its license file; VPX contributes the
plugin SDK directory and license. Old extracted files therefore cannot survive as trusted input.
Selected traversal paths, symbolic links and hard links are rejected. A failed
hash or extraction leaves the previous dependency directory untouched, but the
script fails before it can copy that directory into the staged package.

## Current VPX archive

`VPINBALL_SHA` in [config.sh](config.sh) selects [VPX 10.9.0, revision 7564](https://github.com/vpinball/vpinball/commit/36d0ac1ab5a093f50f62c1acc082d6099fa3d3f6)
at `36d0ac1ab5a093f50f62c1acc082d6099fa3d3f6`.
The [archive manifest](dependency-archives.json) pins the source archive URL and
SHA-256 `94d3c540a19125a76b3efbd7ecf2e77a8215e4058aa1b24313d8f23c919d99c0`,
measured over the 75,869,893-byte GitHub archive. The Windows binary ZIP has its own digest.
The older VPX observation below applies only to its recorded revision.

## Archive observations from 2026-10-26

The following records describe the manifest at that date.
These establish archive identity, not license compatibility or gameplay.

| Archive | Origin of the pinned checksum |
| --- | --- |
| CEF 150.0.14 Windows x64 minimal | Reused the existing `KIKI_CEF_ANGLE_WINDOWS_X64_SHA256` pin in the adjacent runtime's `tools/dependencies/cef-angle.sh`; no new CEF download |
| CEF 150.0.14 macOS arm64 minimal | Reused the existing `KIKI_CEF_ANGLE_MACOS_ARM64_SHA256` pin in that same helper, then independently downloaded 124572272 bytes from the official URL and confirmed the hash and selected-member layout |
| VPX `6a5c2be94eeea61a676de9b75ebc2253d12e79f3` | Downloaded 86581231 bytes from the pinned official GitHub archive URL in the manifest, redirected to `codeload.github.com`, and computed SHA-256 |

The newly computed hashes are observations of bytes delivered by these official
HTTPS endpoints, not independently signed upstream attestations. Existing
component notices remain required. Updating a configured version or commit also
requires a reviewed manifest entry; no wildcard version trust is accepted.

The VPX SDK/license subtree passed cached verification and selected extraction
with this helper on Windows. The macOS CEF
archive also passed: its framework `Libraries` entry is a directory, and both
selected dylibs are regular files. No symbolic-link policy exception is needed.

## Topper dependencies

Topper playback uses the FFmpeg headers and static `avcodec` and `avutil` archives in the engine SDK. Kiki validates the producing build, stages the notices, headers and libraries, and records their hashes. The plugin checks the SDK inventory before linking. Optional decoder comparisons supply their reference inputs separately.

Asset-free verification:

```sh
python -m unittest discover -s tests -p test_dependency_archive.py
```

No public network or game files are used by that test suite. Native staging and
runtime loading on non-Windows hosts remain separate platform validation work.
