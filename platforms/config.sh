#!/bin/bash

set -e

CEF_VERSION=150.0.14+g7c1aa68+chromium-150.0.7871.129
VPINBALL_SHA=36d0ac1ab5a093f50f62c1acc082d6099fa3d3f6

if [ -z "${BUILD_TYPE}" ]; then
   BUILD_TYPE="Release"
fi

echo "Build type: ${BUILD_TYPE}"
echo ""
