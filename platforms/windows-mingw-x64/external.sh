#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../.."
platform=windows-mingw-x64
source platforms/compose.sh
