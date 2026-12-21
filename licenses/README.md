# License text scope and provenance

Original Kiki code and documentation are licensed under GPL-3.0-or-later.
Third-party terms and attribution remain intact.

## GNU GPL version 3

`GPL-3.0.txt` is the unmodified license text.

- Official source: <https://ftp.gnu.org/gnu/Licenses/gpl-3.0.txt>
- Retrieved: 2026-10-26
- Size: 35,149 bytes
- SHA256: `3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986`

## Cisco OpenH264 binary license

`OPENH264-BINARY-LICENSE.txt` is the complete, unmodified Cisco binary license
text, identified in that text as version 1.0. It is historical documentation
for the retired production dependency, not a current package requirement.
The official URL is mutable; the retrieval
date and checksum identify the exact bytes retained here. This is the general
Cisco binary license, not a newly inferred license revision specific to 2.6.0.

- Official source: <https://www.openh264.org/BINARY_LICENSE.txt>
- Retrieved: 2026-10-26
- Size: 4,612 bytes
- SHA256: `bd9f363c5ea11ef723d0304cddacb5273c43c0e1194097c7a045d05273635418`

Production recipes now use FFmpeg and neither download nor package Cisco's
decoder. Optional developer comparisons require externally supplied OpenH264
inputs. Keeping this authentic text preserves the earlier dependency record;
it does not claim Cisco patent coverage for FFmpeg or resolve release terms.

## ANGLE

`ANGLE-LICENSE.txt` is ANGLE's unmodified license text. The Windows bundle
ships ANGLE's `libEGL.dll` and `libGLESv2.dll`, taken from the pinned CEF
distribution, and this is the notice a binary redistribution of them requires.
It is packaged as `licenses/ANGLE-LICENSE.txt` beside `CEF-LICENSE.txt`. The
distribution's `CREDITS.html`, about 20 MB of notices for all of Chromium, is
not packaged.

- Official source: <https://raw.githubusercontent.com/google/angle/13e691adf3d4d3ebee2f7239731a07d3b9704956/LICENSE>
- Retrieved: 2026-12-20
- Size: 1,643 bytes
- SHA256: `bf4da21bd20bcfb5b60b7ecc67fa864a79be049e21d6178076887f178dd6c71a`

## FFmpeg inventory and IJG attribution

The supported plugin recipes require static FFmpeg. Packaging copies `COPYING.LGPLv2.1` and
`LICENSE.md` verbatim from the source directory recorded by the producing
runtime build. The latter identifies FFmpeg components with additional terms,
including IJG-derived code. The explicit IJG acknowledgment is copied from
that runtime source's `third_party/ffmpeg/IJG-ATTRIBUTION.txt`; the plugin does
not maintain a second version of it.

The package names are `licenses/FFMPEG-COPYING.LGPLv2.1.txt`,
`licenses/FFMPEG-LICENSE.md` and `licenses/FFMPEG-IJG-ATTRIBUTION.txt`. Enabled
media builds require all three; a media-disabled runtime cannot stage the
topper dependency and is rejected by these plugin recipes.
Preserving these notices does not complete the separate source/relinking and
combined-distribution review.

## Package locations

All current platform bundles include `licenses/GPL-3.0.txt`, the three FFmpeg
notices and this scope document as
`licenses/KIKI-VPX-LICENSE-SCOPE.md`. The exact bundle manifest requires them.
The root `LICENSES.txt`, staged as `licenses/KIKI-VPX-LICENSES.txt`, tracks the
remaining project and dependency review items.
