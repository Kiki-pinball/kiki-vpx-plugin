#!/usr/bin/env bash
set -eo pipefail
cd "$(dirname "$0")/../.."
platform=linux-x64
source platforms/compose.sh
