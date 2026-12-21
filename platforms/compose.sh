#!/usr/bin/env bash
# Run from the plugin root, after selecting the platform. Prepares the VPX
# and CEF inputs only; the engine SDK is staged by Kiki and passed to CMake.
set -eo pipefail
source platforms/config.sh
work="external/$platform"
libs="third-party/runtime-libs/$platform"
mkdir -p "$libs" third-party/include/plugins
py=python3
if [[ "$platform" == windows-mingw-x64 ]]; then
  py=python
  cef="cef_binary_${CEF_VERSION}_windows64_minimal"
  "$py" tools/dependency_archive.py --archive "$cef.tar.bz2" --work-dir "$work" --destination cef \
    --member "$cef/Release/libEGL.dll" --member "$cef/Release/libGLESv2.dll" \
    --member "$cef/LICENSE.txt"
  for file in libEGL.dll libGLESv2.dll; do
    cp "$work/cef/$cef/Release/$file" "$libs/"
  done
  cp "$work/cef/$cef/LICENSE.txt" "$libs/CEF-LICENSE.txt"
fi
vpx="vpinball-$VPINBALL_SHA"
"$py" tools/dependency_archive.py --archive "$vpx.tar.gz" --work-dir "$work" --destination vpinball \
  --member "$vpx/plugins/plugins" --member "$vpx/LICENSE"
cp "$work/vpinball/$vpx/plugins/plugins/"*.h third-party/include/plugins/
cp "$work/vpinball/$vpx/LICENSE" "$libs/VPX-SDK-LICENSE.txt"
