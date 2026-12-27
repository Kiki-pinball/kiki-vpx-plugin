# Source target shared by the two launchers. The consuming project supplies
# exactly one staged SDK root, whose inventory covers every file in it.
set(vpx "${CMAKE_CURRENT_LIST_DIR}/..")
set(sdk_root "${KIKI_HOST_BUILD_DIR}")
set(sdk "${sdk_root}/generated")
set(sdk_include "${sdk_root}/include")
set(KIKI_VPX_INCLUDE_DIR "${vpx}/third-party/include" CACHE PATH "Prepared VPX plugin headers")
# The SDK carries its own check, the one every Kiki host and release tool runs.
# This host says only which runtime and CPU selection it takes; candidates pass
# the approved Kiki commit as -Dexpected_sdk_revision.
# The SDK must not decide its own validity: before the check runs, its bytes
# (without CRs) must equal the trusted checker, either the approved Kiki
# checkout's runtime/cmake/KikiSdk.cmake given as KIKI_TRUSTED_SDK_CHECK or the
# digest this repository pins in cmake/KikiSdk.sha256.
set(sdk_check "${sdk_root}/cmake/KikiSdk.cmake")
if(NOT EXISTS "${sdk_check}")
  message(FATAL_ERROR "KIKI_HOST_BUILD_DIR is not a staged Kiki SDK: ${sdk_root}")
endif()
file(READ "${sdk_check}" text)
string(REPLACE "\r" "" text "${text}")
string(SHA256 found "${text}")
if(KIKI_TRUSTED_SDK_CHECK)
  file(READ "${KIKI_TRUSTED_SDK_CHECK}" text)
  string(REPLACE "\r" "" text "${text}")
  string(SHA256 trusted "${text}")
else()
  file(STRINGS "${vpx}/cmake/KikiSdk.sha256" trusted LIMIT_COUNT 1 REGEX "^[0-9a-f]+$")
endif()
if(NOT found STREQUAL trusted)
  message(FATAL_ERROR "The SDK's check differs from the trusted Kiki SDK check: ${sdk_check}")
endif()
include("${sdk_check}")
kiki_sdk_check("${sdk_root}" "${expected_library}" "${expected_frontends}" "${expected_sdk_revision}")
set(library "${KIKI_SDK_LIBRARY}")
set(digest "${KIKI_SDK_BUILD_ID}")
set(frontends "${KIKI_SDK_FRONTENDS}")
set(runtime "${KIKI_SDK_RUNTIME}")
set(runtime_link "${KIKI_SDK_LINK}")
if(WIN32)
  set(KIKI_PLATFORM windows-mingw-x64)
else()
  set(KIKI_PLATFORM linux-x64)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# FFmpeg comes only from the SDK, covered by the inventory above.
set(KIKI_TOPPER_FFMPEG_DIR "${sdk_root}/ffmpeg")
add_library(kiki_ffmpeg_decoder INTERFACE)
target_include_directories(kiki_ffmpeg_decoder SYSTEM INTERFACE "${KIKI_TOPPER_FFMPEG_DIR}/include")
foreach(component avcodec avutil)
  set(component_archive "${KIKI_TOPPER_FFMPEG_DIR}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}${component}${CMAKE_STATIC_LIBRARY_SUFFIX}")
  if(NOT EXISTS "${component_archive}")
    message(FATAL_ERROR "Staged FFmpeg archive does not match this compiler: ${component_archive}")
  endif()
  target_link_libraries(kiki_ffmpeg_decoder INTERFACE "${component_archive}")
endforeach()
if(WIN32)
  target_link_libraries(kiki_ffmpeg_decoder INTERFACE bcrypt ole32 user32)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(kiki_ffmpeg_decoder INTERFACE Threads::Threads m)
  if(APPLE)
    target_link_libraries(kiki_ffmpeg_decoder INTERFACE
      "-framework VideoToolbox"
      "-framework CoreMedia"
      "-framework CoreVideo"
      "-framework CoreFoundation")
  endif()
endif()
add_library(kiki_vpx STATIC)
target_sources(kiki_vpx PRIVATE
  "${vpx}/src/KikiSetup.cpp" "${vpx}/src/KikiRuntime.cpp" "${vpx}/src/KikiDiagnostics.cpp"
  "${vpx}/src/KikiDisplayRegions.cpp" "${vpx}/src/KikiController.cpp" "${vpx}/src/KikiJson.cpp"
  "${vpx}/src/game_library/GameInstallation.cpp"
  "${vpx}/src/game_library/RomSetArchive.cpp"
  "${vpx}/src/game_library/RomSetNames.cpp" "${edition_source}")
target_include_directories(kiki_vpx PUBLIC "${sdk}" "${vpx}/src" "${sdk_include}"
  "${KIKI_VPX_INCLUDE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(kiki_vpx PUBLIC KIKI_HOST_BUILD_ID="${digest}" KIKI_HOST_LIBRARY_NAME="${library}" KIKI_GENERATED_VERSION)
target_link_libraries(kiki_vpx PUBLIC "${runtime_link}" ${CMAKE_DL_LIBS})
set(stamp "${CMAKE_CURRENT_BINARY_DIR}/generated/KikiBuildVersion.h")
add_custom_target(kiki_plugin_version
  COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${vpx}" "-DOUTPUT=${stamp}" -P "${vpx}/cmake/PluginVersion.cmake"
  BYPRODUCTS "${stamp}" VERBATIM)
add_dependencies(kiki_vpx kiki_plugin_version)
add_library(KikiPlugin MODULE "${vpx}/src/KikiPlugin.cpp" "${vpx}/src/KikiSettingsUI.cpp"
  "${vpx}/src/KikiTopper.cpp" "${vpx}/src/KikiTopperLayout.cpp" "${vpx}/src/KikiTopperScene.cpp"
  "${vpx}/src/KikiTopperVideo.cpp" "${vpx}/src/KikiMp4.cpp" "${vpx}/src/KikiFfmpegH264.cpp")
target_link_libraries(KikiPlugin PRIVATE kiki_vpx kiki_ffmpeg_decoder)
if(WIN32)
  target_link_libraries(KikiPlugin PRIVATE winhttp bcrypt shell32 ole32 uuid)
else()
  find_package(CURL REQUIRED)
  target_link_libraries(KikiPlugin PRIVATE CURL::libcurl)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # FFmpeg's x86 assembly uses PC-relative references to its own constants.
  # Bind those symbols locally instead of exporting them from the VPX module.
  target_link_options(KikiPlugin PRIVATE "LINKER:--exclude-libs,libavcodec.a:libavutil.a")
endif()
set_target_properties(KikiPlugin PROPERTIES PREFIX "" OUTPUT_NAME "${plugin_name}" BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN")
if(WIN32)
  enable_language(RC)
  if(EXISTS "${vpx}/.git" AND library STREQUAL "kiki_runtime")
    include("${CMAKE_CURRENT_LIST_DIR}/BuildIdentity.cmake")
    kiki_embed_build_identity(KikiPlugin "${vpx}" kiki-vpx-plugin API_HEADER "${sdk}/kiki_host_catalog.h")
  endif()
  target_sources(KikiPlugin PRIVATE "${vpx}/src/KikiPlugin.rc" "${vpx}/src/KikiPlugin.def")
  target_link_libraries(kiki_vpx PUBLIC bcrypt version)
  target_link_options(KikiPlugin PRIVATE -static -static-libgcc -static-libstdc++ -Wl,--no-insert-timestamp)
endif()
set(stage "${CMAKE_CURRENT_BINARY_DIR}/stage")
set(support_files "")
if(WIN32)
  set(KIKI_ANGLE_RUNTIME_DIR "${vpx}/third-party/runtime-libs/${KIKI_PLATFORM}" CACHE PATH "Verified ANGLE inputs")
  foreach(item libEGL libGLESv2)
    set(file "${KIKI_ANGLE_RUNTIME_DIR}/${item}.dll")
    file(SHA256 "${file}" actual)
    if((item STREQUAL "libEGL" AND NOT actual STREQUAL "cb32e1fd2d8c5a6aaae976949c5790152521325ee71fd09af5a7172b240fa6d5") OR
       (item STREQUAL "libGLESv2" AND NOT actual STREQUAL "17cac00a22b1a51670d6273aae3fe7d8bd8e497d493317635a6018bb35513b46"))
      message(FATAL_ERROR "Unexpected ANGLE dependency ${item}")
    endif()
    list(APPEND support_files "${file}")
  endforeach()
endif()
add_custom_target(kiki_preview ALL
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${stage}/assets"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:KikiPlugin>" "${runtime}" ${support_files} "${stage}"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${vpx}/assets/kikicontroller.vbs" "${stage}/assets"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${runtime}" "${CMAKE_CURRENT_BINARY_DIR}"
  DEPENDS KikiPlugin VERBATIM)
if(BUILD_TESTING)
  if(WIN32)
    add_executable(plugin_load "${vpx}/tests/KikiPluginLoadTest.cpp" "${vpx}/tests/VpxHostVersion.rc")
    target_compile_definitions(plugin_load PRIVATE KIKI_LEGACY_HOST_TEST)
    target_include_directories(plugin_load PRIVATE "${KIKI_VPX_INCLUDE_DIR}")
    add_test(NAME load_plugin COMMAND plugin_load "${stage}/$<TARGET_FILE_NAME:KikiPlugin>")
    add_executable(settings "${vpx}/tests/KikiSettingsLifecycleTest.cpp" "${vpx}/tests/VpxHostVersion.rc")
    target_include_directories(settings PRIVATE "${sdk}" "${KIKI_VPX_INCLUDE_DIR}")
    target_compile_definitions(settings PRIVATE KIKI_HOST_LIBRARY_NAME="${library}" KIKI_HOST_BUILD_ID="${digest}")
    add_test(NAME settings_lifecycle COMMAND settings "${stage}/$<TARGET_FILE_NAME:KikiPlugin>")
  endif()
  foreach(test RuntimeMotor RuntimeFeedback Diagnostics HostInputs AudioContinuity)
    add_executable(${test} "${vpx}/tests/Kiki${test}Test.cpp")
    target_link_libraries(${test} PRIVATE kiki_vpx)
    target_compile_options(${test} PRIVATE -UNDEBUG)
    add_test(NAME ${test} COMMAND ${test})
  endforeach()
endif()
