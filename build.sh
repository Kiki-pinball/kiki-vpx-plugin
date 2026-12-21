#!/usr/bin/env bash
# Build and test the plugin against one staged Kiki SDK. No engine sources are used.
#   bash build.sh --local --sdk PATH   preview from this checkout as it is; never promoted
#   bash build.sh --sdk PATH           candidate; PROJECT_HOME names the approved kiki runtime revision
#                                      (python -B kiki/tools/runtime_revision.py --repo kiki)
set -eo pipefail
cd "$(dirname "$0")"
usage() { echo "Usage: bash build.sh [--local] --sdk PATH" >&2; exit 2; }
local_preview=0
sdk=""
while (($#)); do
  case "$1" in
    --local) local_preview=1 ;;
    --sdk) [[ $# -ge 2 ]] || usage; sdk=$2; shift ;;
    *) usage ;;
  esac
  shift
done
[[ -n "$sdk" ]] || usage
if [[ "$local_preview" == 1 ]]; then
  # Previews build this checkout as it is and are never promoted.
  if [[ -n "${CI:-}" || -n "${GITHUB_ACTIONS:-}" ]]; then
    echo "Local previews are forbidden in CI." >&2
    exit 2
  fi
  export KIKI_LOCAL_PREVIEW=1
  build=build/local
else
  # A candidate never inherits a preview from the environment.
  export KIKI_LOCAL_PREVIEW=0
  # The plugin does not pin kiki. The caller names the approved engine revision,
  # and the SDK's own check refuses any other when CMake configures.
  [[ -n "${PROJECT_HOME:-}" ]] || { echo "Candidates require PROJECT_HOME set to the runtime revision of the approved kiki commit (tools/runtime_revision.py in kiki)." >&2; exit 2; }
  build=build
fi
case "$(uname -s)-$(uname -m)" in
  MINGW*-x86_64|MSYS*-x86_64)
    [[ "$MSYSTEM" == UCRT64 ]] || { echo "Use MSYS2 UCRT64." >&2; exit 2; }
    platform=windows-mingw-x64
    py=python
    ;;
  Linux-x86_64) platform=linux-x64; py=python3 ;;
  *) echo "The plugin builds on Linux x86-64 and MSYS2 UCRT64 only." >&2; exit 2 ;;
esac
[[ -f "$sdk/SHA256SUMS" ]] || { echo "--sdk must name a staged Kiki SDK." >&2; exit 2; }
sdk=$(cd "$sdk" && pwd -P)
if [[ "$platform" == windows-* ]]; then sdk=$(cygpath -m "$sdk"); fi
revision=$(git rev-parse --verify HEAD)
changes=$(git status --porcelain --untracked-files=all)
if [[ "$local_preview" == 1 ]]; then
  echo "Local preview of kiki-vpx-plugin $revision with SDK $sdk"
  [[ -z "$changes" ]] || printf '%s\n' "$changes" | sed 's/^/  /'
else
  # The SDK revision and preview marker are checked when CMake configures.
  [[ -z "$changes" ]] || { echo "Unreviewed files in kiki-vpx-plugin. Use a clean checkout or --local." >&2; exit 1; }
fi
jobs="${KIKI_BUILD_JOBS:-4}"
bash "platforms/$platform/external.sh"
configure=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON "-DKIKI_HOST_BUILD_DIR=$sdk")
[[ "$local_preview" == 1 ]] || configure+=("-Dexpected_sdk_revision=$PROJECT_HOME")
cmake -S . -B "$build" "${configure[@]}"
cmake --build "$build" --parallel "$jobs"
KIKI_SDK="$sdk" "$py" -B -m unittest discover -s tests -p 'test_*.py'
ctest --test-dir "$build" --output-on-failure --no-tests=error
