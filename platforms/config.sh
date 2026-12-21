#!/bin/bash

set -e

CEF_VERSION=150.0.14+g7c1aa68+chromium-150.0.7871.129
VPINBALL_SHA=01908a0fbcfed59c40bb37f69bade2c36c857fe0

if [ -z "${BUILD_TYPE}" ]; then
   BUILD_TYPE="Release"
fi

echo "Build type: ${BUILD_TYPE}"
echo ""
