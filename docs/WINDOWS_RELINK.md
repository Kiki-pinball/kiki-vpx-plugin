# Windows relink materials

`tools/windows_relink.py` exports the existing runtime and plugin link inputs
without recompiling Kiki. Each kit works after relocation and can substitute
matching FFmpeg static archives. This is the Windows x64 MinGW GCC / Ninja
Release path; other generators, compilers and unrecognized link options fail
explicitly.

For a coordinated Windows build, extract the matching developer archive
linked from the release notes (`kiki-developer-sources-<tag>.zip`) and open
its `relink/` directory. It contains `runtime/` and `plugin/`. Skip to
[Relink after moving a kit](#relink-after-moving-a-kit). Use the exact
revisions recorded in the release when rebuilding from source.

## Produce the two kits

First complete the normal pinned-source runtime and plugin builds and their
tests. Keep their sources and dependency builds unchanged during export.
Tracked source modifications are rejected. Ignored build output and unrelated
untracked files are not treated as source changes. A clean checkout alone does
not establish that an old build matches its current revision: the producer must
retain the matching build record. The manifest records the source revision and
original DLL hash separately. For the runtime, this hash identifies the
unstripped link output and matches `unstripped_sha256` in `runtime-source.json`.
The shipped DLL hash under `files` identifies the stripped `release/` copy.

From the plugin repository, with Python 3.11 or newer:

```powershell
python tools/windows_relink.py export --build ../kiki/build/composed --target kiki_runtime.dll --destination ../relink-materials/runtime
python tools/windows_relink.py export --build build --target kiki-plugin.dll --destination ../relink-materials/plugin
```

Use the actual completed build directories when their names differ. Export
refuses to overwrite a destination. It queries Ninja for the target's link rule
and expands its response file through `ninja -t compdb -x`. Only explicit
`.obj`, `.a` and `.def` link inputs are copied. Thin archives, which refer to
external object files, are rejected. Archive order, including repeated
archives, is preserved. The generated manifest contains relative input paths,
SHA-256 hashes, output names and the producing compiler's identity and target.

The captured `cmd.exe` wrapper and post-build steps are never executed or saved
as an executable command. The relinker accepts a narrow set of known linker
options and invokes the supplied compiler directly with an argument array.
Package staging, copying dependencies and rewriting bundle metadata remain
separate operations.

## Relink after moving a kit

Copy or move each kit to its intended location. Supply the complete matching
MinGW toolchain; the compiler executable's hash, version, banner and target
must match the manifest. The executable path may differ. The toolchain must
still supply its standard startup objects and system libraries selected by
the retained `-l` options; those implicit inputs are not part of the kit.
The relinker prepends the supplied compiler's directory to its child process's
`PATH`, so that compiler helpers can find their accompanying DLLs.

```powershell
python runtime/relink.py relink --compiler C:/msys64/ucrt64/bin/c++.exe
python plugin/relink.py relink --compiler C:/msys64/ucrt64/bin/c++.exe
```

The script locates its own kit by default. No original source or build path is
needed. Every copied input is verified before linking. Results go under that
kit's `output/`, including a hash record in `relink-result.json`. An existing
output directory is rejected; use a fresh kit copy for each comparison.

To use modified FFmpeg, supply the directory containing its matching static
archives. Use the same FFmpeg version, configuration, headers and compatible
toolchain as the producing build, with the desired modifications. The runtime
needs `libavformat.a`, `libavcodec.a`, `libswscale.a` and `libavutil.a`; the plugin
needs `libavcodec.a` and `libavutil.a`.

```powershell
python runtime/relink.py relink --compiler C:/msys64/ucrt64/bin/c++.exe --ffmpeg-directory C:/modified-ffmpeg/install/lib
python plugin/relink.py relink --compiler C:/msys64/ucrt64/bin/c++.exe --ffmpeg-directory C:/modified-ffmpeg/install/lib
```

All required replacements must exist. They are copied into the kit's output
directory, hashed and substituted without changing the other input order.
The compiler receives only kit-relative object, archive and output paths.
Successful linking does not prove that arbitrary FFmpeg changes preserve its
ABI or behavior: repeat decoder tests and the package's structural load tests.

## Release boundary

These kits are relinking materials, not installable plugin packages. The
runtime keeps its build name, `kiki_runtime.dll`, in the plugin package. Do not overwrite a package DLL without
regenerating and verifying its source identity and bundle hashes. The kits do
not include games, the compiler installation, runtime-loaded dependencies or
the complete corresponding source. Those sources, patches, build recipes,
notices and matching source are required for distribution.

Run the asset-free tool regressions with:

```powershell
python -m unittest discover -s tests -p test_windows_relink.py -v
```
