cmake_minimum_required(VERSION 3.24)

file(READ src/KikiVersion.h version)
string(REGEX MATCH "KIKI_PLUGIN_VERSION_MAJOR[ ]+([0-9]+)" _tmp ${version})
set(VERSION_MAJOR "${CMAKE_MATCH_1}")
string(REGEX MATCH "KIKI_PLUGIN_VERSION_MINOR[ ]+([0-9]+)" _tmp ${version})
set(VERSION_MINOR "${CMAKE_MATCH_1}")
string(REGEX MATCH "KIKI_PLUGIN_VERSION_PATCH[ ]+([0-9]+)" _tmp ${version})
set(VERSION_PATCH "${CMAKE_MATCH_1}")

project(kiki_vpx_plugin VERSION "${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}" LANGUAGES CXX)

include(CTest)
set(expected_library kiki_runtime)
set(expected_frontends A32)
set(plugin_name kiki-plugin)
set(edition_source "${CMAKE_CURRENT_SOURCE_DIR}/src/KikiPublic.cpp")
# The plugin does not pin Kiki. Candidates pass the approved engine revision as
# -Dexpected_sdk_revision (the release checkout or another edition's lock decides it),
# and the SDK's own check (cmake/KikiSdk.cmake in the SDK) rejects an SDK staged from any other revision.
include(cmake/Host.cmake)
if(BUILD_TESTING)
  include(cmake/HostTests.cmake)
endif()
