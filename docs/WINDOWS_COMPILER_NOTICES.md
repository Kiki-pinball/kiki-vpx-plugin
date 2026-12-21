# Windows compiler runtime notices

Recorded 2026-10-27 for the local MSYS2 UCRT64 package. This closes the missing
Windows compiler notice copies for this producing toolchain; it does not settle
project terms, corresponding-source delivery or other platforms' inventories.

## What the package preserves

The legacy Windows build copies these files unchanged from `share/licenses/` beneath
the configured C++ compiler's installation. It never searches a second compiler
on `PATH`. A missing source notice fails configure/build, and the exact package
allowlist rejects any missing packaged notice. Changes to a source notice cause
the package to be rebuilt.

| Producing toolchain file | Packaged name under `licenses/` |
| --- | --- |
| `gcc-libs/README` | `GCC-RUNTIME-README.txt` |
| `gcc-libs/COPYING3` | `GCC-COPYING3.txt` |
| `gcc-libs/COPYING.RUNTIME` | `GCC-COPYING.RUNTIME.txt` |
| `gcc-libs/COPYING.LIB` | `GCC-COPYING.LIB.txt` |
| `crt/COPYING` | `MINGW-CRT-COPYING.txt` |
| `crt/COPYING.MinGW-w64-runtime.txt` | `MINGW-CRT-COPYING.MinGW-w64-runtime.txt` |
| `crt/COPYING.MinGW-w64.txt` | `MINGW-CRT-COPYING.MinGW-w64.txt` |
| `libwinpthread/COPYING` | `WINPTHREAD-COPYING.txt` |

The legacy GCC package's README and full accompanying notice set remain together,
including its LGPL text. That inventory mentions libraries which this package
does not necessarily use; including the notice is not evidence of linkage.
No downloaded compiler binaries or replacement license grants are committed.

## MSYS2 GCC 16.2 split layout

Configure now detects an explicit producing layout and passes it to both notice
staging and bundle verification. `legacy-gcc-libs` retains the eight files above.
`split-gcc` requires `gcc/COPYING3` and `gcc/COPYING.RUNTIME` plus the same four
CRT/pthread files, for six compiler notices. Missing files, unknown layouts and
unexpected packaged files fail. Deleting the legacy README and LGPL notice
cannot select the smaller list; a changed installation requires reconfiguration.

The official [MSYS2 GCC recipe](https://github.com/msys2/MINGW-packages/blob/master/mingw-w64-gcc/PKGBUILD)
now splits dynamic runtime libraries into separate packages. At 16.2.0-6,
[`gcc-libs`](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-gcc-libs)
and [`cc-libs`](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-cc-libs)
are empty metapackages. Installing them cannot restore their retired README or
LGPL text. The [`gcc`](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-gcc)
package still owns the static libgcc, libstdc++ and libatomic archives used here
and supplies GPL3/runtime-exception notices under `share/licenses/gcc/`.
The split layout preserves those authentic texts without creating replacements
for the retired metapackage files.

On 2026-10-27, the exact official 16.2.0-6 archives were downloaded and checked
against the SHA-256 values published by MSYS2:

| Package | Archive SHA-256 |
| --- | --- |
| gcc | `0290e91f5a9a8a3699bcea6221a899403bb9bd5d6f7dbd98c883d74e2ef36338` |
| libgcc | `80b2497f019977dd9528b1abc8621b1328a0115ab1f724047ccbb56bf323f11d` |
| libstdc++ | `33c5e58a85a538cf843a8672991cce591f0231d66da3b66a57629712d64be17f` |
| cc-libs | `d8fff9e62443168bcda8ce746697243519c4f090ea607357ce94feac0bd10a50` |
| gcc-libs | `20b4df1cc16e5c5d38d6510b4fb586a96922b7817d455c0d30c3c1257a88cc9c` |

The GPL3 and exception texts in gcc, libgcc and libstdc++ match the installed
16.1.0-5 copies byte for byte:

- `COPYING3`: `8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903`
- `COPYING.RUNTIME`: `9d6b43ce4d8de0c878bf16b54d8e7a10d9bd42b75178153e3af6a815bdc90f74`

The regression fixture covers both layouts, each missing source and packaged
notice, partial legacy sets, stale legacy directories beside a current
installation, and unknown or mismatched layout declarations. Package inventory
verification does not establish a successful build with the newer compiler.

## Observed legacy producing toolchain and linkage

Both the plugin and runtime CMake caches selected `bin/c++.exe` from the same
MSYS2 UCRT64 installation; the runtime selected `bin/cc.exe` from that prefix.
The package database reported:

| UCRT64 package | Version |
| --- | --- |
| GCC and GCC libraries | `16.1.0-5` |
| MinGW CRT and headers | `14.0.0.r92.g818fa6510-1` |
| winpthreads | `14.0.0.r92.g818fa6510-1` |

The generated plugin and emulator link commands contained `-static
-static-libgcc -static-libstdc++`. `nm` found defined `__gxx_personality_seh0` and `pthread_create`
symbols in the plugin and emulator. Their PE import tables contained no
`libgcc`, `libstdc++` or `libwinpthread` DLL imports. This combines actual build
and binary evidence rather than inferring linkage from installed packages.

The recorded inspection covers an earlier package. Verify the current plugin
imports `kiki_runtime.dll` and check both project modules for unexpected
runtime dependencies on every release. CEF/ANGLE remains covered by its separate staged source
inventory and credits. Runtime-loaded system libraries are not enumerated by a
PE import table.

The automatic helper follows the **plugin** compiler. The runtime/compiler
match above was checked for this particular pair; it is not a cross-toolchain
guarantee. A package built with different runtime or compiler inputs must repeat
the producing-toolchain comparison and retain any additional notice set before
distribution. Linux and macOS compiler inventories remain open.

## Initial legacy validation

The package contains 35 payload files plus `SHA256SUMS`. All eight compiler
notice hashes matched their installed source files exactly. The manifest records
their actual hashes alongside the binary hashes. The regression fixture checks
byte preservation, missing compiler/source files, and removal of each required
compiler notice from an otherwise complete Windows package. The existing four
platform bundle fixtures still pass.

The plugin was rebuilt and passed all 32 configured CTests (29 required plus
three optional OpenH264 reference comparisons), and all 19 Python tests.
This is local packaging evidence; no package was installed and no live VPX
session was performed in this notice pass.

Recheck the producing caches, generated link commands, package manifest and
`objdump -p` / `nm` output for each final release pair. Preserve exact toolchain
package versions with that release's build record; do not treat this dated
record as evidence for a later rebuild.
