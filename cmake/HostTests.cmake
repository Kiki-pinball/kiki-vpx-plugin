  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  get_filename_component(abi_library "${runtime}" NAME)
  add_test(NAME runtime_abi_load_release COMMAND "${Python3_EXECUTABLE}" -B
    "${sdk_root}/tests/host_abi.py" "${stage}/${abi_library}" "${sdk}")
  # Exercise the exact game library compiled into the plugin.
  foreach(pair IN ITEMS "game_installation:GameInstallation" "rom_set_archive:RomSetArchive" "rom_set_names:RomSetNames")
    string(REPLACE ":" ";" fields "${pair}")
    list(GET fields 0 name)
    list(GET fields 1 fixture)
    add_executable(${name} "tests/${fixture}Test.cpp")
    target_link_libraries(${name} PRIVATE kiki_vpx)
    target_compile_features(${name} PRIVATE cxx_std_20)
    add_test(NAME ${name} COMMAND ${name})
  endforeach()
  add_executable(kiki_settings_ui_test tests/KikiSettingsUITest.cpp src/KikiSettingsUI.cpp src/KikiPlayersUI.cpp src/KikiPlayerKeysUI.cpp)
  target_include_directories(kiki_settings_ui_test PRIVATE "${sdk}" src "${KIKI_VPX_INCLUDE_DIR}")
  target_link_libraries(kiki_settings_ui_test PRIVATE ${CMAKE_DL_LIBS})
  add_test(NAME kiki_settings_ui COMMAND kiki_settings_ui_test)
  add_executable(kiki_player_data_test tests/KikiPlayerDataTest.cpp)
  target_include_directories(kiki_player_data_test PRIVATE src)
  add_test(NAME kiki_player_data COMMAND kiki_player_data_test)
  add_executable(kiki_local_player_test tests/KikiLocalPlayerTest.cpp src/KikiJson.cpp)
  target_include_directories(kiki_local_player_test PRIVATE src)
  add_test(NAME kiki_local_player COMMAND kiki_local_player_test)
  # Another edition's runtime under this edition's file name loads, since every
  # edition exports the same functions, and is refused by its identity.
  set(KIKI_OTHER_EDITION_RUNTIME "" CACHE FILEPATH "Runtime of another edition for the refusal test")
  if(KIKI_OTHER_EDITION_RUNTIME)
    get_filename_component(runtime_file "${runtime}" NAME)
    set(other_edition "${CMAKE_CURRENT_BINARY_DIR}/other-edition")
    add_executable(kiki_other_edition_test tests/KikiOtherEditionTest.cpp)
    target_link_libraries(kiki_other_edition_test PRIVATE kiki_vpx)
    set_target_properties(kiki_other_edition_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${other_edition}"
      BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN")
    add_test(NAME other_edition_setup COMMAND "${CMAKE_COMMAND}" -E copy
      "${KIKI_OTHER_EDITION_RUNTIME}" "${other_edition}/${runtime_file}")
    add_test(NAME other_edition_refused COMMAND kiki_other_edition_test)
    set_tests_properties(other_edition_setup PROPERTIES FIXTURES_SETUP other_edition)
    set_tests_properties(other_edition_refused PROPERTIES FIXTURES_REQUIRED other_edition)
  endif()
  add_executable(kiki_display_regions_test tests/KikiDisplayRegionsTest.cpp)
  target_link_libraries(kiki_display_regions_test PRIVATE kiki_vpx)
  add_test(NAME kiki_display_regions COMMAND kiki_display_regions_test)
  set(KIKI_TOPPER_OPENH264_DIRECTORY "" CACHE PATH "Optional externally supplied OpenH264 test binary directory")
  set(KIKI_TOPPER_OPENH264_INCLUDE_DIR "" CACHE PATH "Optional reference headers root containing openh264/wels/codec_api.h")
  if(KIKI_TOPPER_OPENH264_DIRECTORY)
    if(NOT IS_DIRECTORY "${KIKI_TOPPER_OPENH264_DIRECTORY}" OR
       NOT EXISTS "${KIKI_TOPPER_OPENH264_INCLUDE_DIR}/openh264/wels/codec_api.h")
      message(FATAL_ERROR "OpenH264 comparison requires an external binary directory and matching reference headers")
    endif()
    foreach(test_name decoder_parity playback)
      if(test_name STREQUAL "decoder_parity")
        set(test_source tests/KikiTopperDecoderParityTest.cpp)
      else()
        set(test_source tests/KikiTopperPlaybackTest.cpp)
      endif()
      add_executable(kiki_topper_${test_name}_test ${test_source}
        src/KikiTopperVideo.cpp src/KikiMp4.cpp tests/reference/KikiOpenH264.cpp src/KikiFfmpegH264.cpp)
      target_include_directories(kiki_topper_${test_name}_test PRIVATE src "${KIKI_VPX_INCLUDE_DIR}"
        tests/reference "${KIKI_TOPPER_OPENH264_INCLUDE_DIR}")
      target_compile_definitions(kiki_topper_${test_name}_test PRIVATE KIKI_TEST_OPENH264_REFERENCE=1)
      target_link_libraries(kiki_topper_${test_name}_test PRIVATE kiki_ffmpeg_decoder ${CMAKE_DL_LIBS})
    endforeach()
    add_test(NAME kiki_topper_reference_parity COMMAND kiki_topper_decoder_parity_test "${KIKI_TOPPER_OPENH264_DIRECTORY}")
    add_test(NAME kiki_topper_reference_damage COMMAND kiki_topper_decoder_parity_test --damage-reference "${KIKI_TOPPER_OPENH264_DIRECTORY}")
    add_test(NAME kiki_topper_reference_playback COMMAND kiki_topper_playback_test "${KIKI_TOPPER_OPENH264_DIRECTORY}")
  endif()
  add_executable(kiki_topper_decoder_test tests/KikiTopperDecoderParityTest.cpp
    src/KikiTopperVideo.cpp src/KikiMp4.cpp src/KikiFfmpegH264.cpp)
  add_executable(kiki_topper_playback_required_test tests/KikiTopperPlaybackTest.cpp
    src/KikiTopperVideo.cpp src/KikiMp4.cpp src/KikiFfmpegH264.cpp)
  foreach(test_target kiki_topper_decoder_test kiki_topper_playback_required_test)
    target_include_directories(${test_target} PRIVATE src "${KIKI_VPX_INCLUDE_DIR}")
    target_link_libraries(${test_target} PRIVATE kiki_ffmpeg_decoder)
  endforeach()
  add_test(NAME kiki_topper_decoder COMMAND kiki_topper_decoder_test --fixture)
  add_test(NAME kiki_topper_playback COMMAND kiki_topper_playback_required_test --ffmpeg)
  add_test(NAME kiki_topper_frame_lifetime COMMAND kiki_topper_playback_required_test --ring)
	add_executable(kiki_startup_indicator_test tests/KikiStartupIndicatorTest.cpp)
	target_include_directories(kiki_startup_indicator_test PRIVATE src "${sdk_include}" "${KIKI_VPX_INCLUDE_DIR}")
	target_compile_options(kiki_startup_indicator_test PRIVATE -UNDEBUG)
	add_test(NAME kiki_startup_indicator COMMAND kiki_startup_indicator_test)
	# CPU policy against the staged runtime header only, without the runtime library.
	add_executable(kiki_cpu_policy_test tests/KikiCpuBackendTest.cpp)
	target_include_directories(kiki_cpu_policy_test PRIVATE src "${sdk_include}")
	target_compile_options(kiki_cpu_policy_test PRIVATE -UNDEBUG)
	add_test(NAME kiki_cpu_policy COMMAND kiki_cpu_policy_test)
	add_executable(kiki_score_eligibility_test tests/KikiScoreEligibilityTest.cpp)
	target_include_directories(kiki_score_eligibility_test PRIVATE src)
	target_compile_options(kiki_score_eligibility_test PRIVATE -UNDEBUG)
	add_test(NAME kiki_score_eligibility COMMAND kiki_score_eligibility_test)
	add_executable(kiki_practice_state_test tests/KikiPracticeStateTest.cpp)
	target_include_directories(kiki_practice_state_test PRIVATE src)
	target_compile_options(kiki_practice_state_test PRIVATE -UNDEBUG)
	add_test(NAME kiki_practice_state COMMAND kiki_practice_state_test)
	if(WIN32)
		find_program(KIKI_CSCRIPT cscript)
		if(KIKI_CSCRIPT)
			add_test(NAME kiki_system_signals_script COMMAND "${KIKI_CSCRIPT}" //nologo
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/KikiSystemSignalsTest.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/assets/kikicontroller.vbs")
			add_test(NAME kiki_native_cabinet_script COMMAND "${KIKI_CSCRIPT}" //nologo
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/KikiNativeCabinetTest.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/assets/kikicontroller.vbs")
			add_test(NAME kiki_fast_flipper_script COMMAND "${KIKI_CSCRIPT}" //nologo
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/KikiFastFlipperTest.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/assets/kikicontroller.vbs")
			add_test(NAME kiki_flipper_eos_script COMMAND "${KIKI_CSCRIPT}" //nologo
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/KikiFlipperEosTest.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/assets/kikicontroller.vbs")
			add_test(NAME dnd_startup_script COMMAND "${KIKI_CSCRIPT}" //nologo
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/DndStartupScriptTest.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/docs/examples/dnd-startup-recovery.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/docs/examples/dnd-startup-launch-callbacks.vbs")
			foreach(mode default disabled remapped collision unbound)
				add_test(NAME dnd_topper_preview_${mode} COMMAND "${KIKI_CSCRIPT}" //nologo
					"${CMAKE_CURRENT_SOURCE_DIR}/tests/DndTopperPreviewTest.vbs"
					"${CMAKE_CURRENT_SOURCE_DIR}/docs/examples/dnd-topper-preview.vbs" "${mode}")
			endforeach()
			add_test(NAME kiki_coil_script COMMAND "${KIKI_CSCRIPT}" //nologo
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/KikiCoilTest.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/assets/kikicontroller.vbs")
			add_test(NAME kiki_feedback_script COMMAND "${KIKI_CSCRIPT}" //nologo
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/KikiFeedbackTest.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/assets/kikicontroller.vbs")
			add_test(NAME kiki_pause_script COMMAND "${KIKI_CSCRIPT}" //nologo
				"${CMAKE_CURRENT_SOURCE_DIR}/tests/KikiPauseTest.vbs"
				"${CMAKE_CURRENT_SOURCE_DIR}/assets/kikicontroller.vbs")
		endif()
	endif()
	add_executable(kiki_run_directory_test tests/KikiRunDirectoryTest.cpp)
	target_include_directories(kiki_run_directory_test PRIVATE src)
	if(WIN32)
		target_link_libraries(kiki_run_directory_test PRIVATE bcrypt)
	endif()
	add_test(NAME kiki_run_directory COMMAND kiki_run_directory_test)
	add_executable(kiki_public_selection_test tests/KikiPublicSelectionTest.cpp)
	target_link_libraries(kiki_public_selection_test PRIVATE kiki_vpx)
	add_test(NAME kiki_public_selection COMMAND kiki_public_selection_test)
	add_executable(kiki_save_protection_test tests/KikiSaveProtectionTest.cpp)
	target_include_directories(kiki_save_protection_test PRIVATE src "${sdk}")
	target_compile_definitions(kiki_save_protection_test PRIVATE KIKI_HOST_BUILD_ID="${digest}" KIKI_HOST_LIBRARY_NAME="${library}")
	target_compile_features(kiki_save_protection_test PRIVATE cxx_std_20)
	add_test(NAME kiki_save_protection COMMAND kiki_save_protection_test)
	# The runtime's own sources against a stand-in host that answers BUSY the way
	# the runtime's lanes do; KIKI_HOST_BUILD binds the host calls to the test's
	# definitions instead of the runtime library's imports.
	add_executable(kiki_runtime_lanes_test tests/KikiRuntimeLanesTest.cpp
		src/KikiRuntime.cpp src/KikiPublic.cpp src/KikiDiagnostics.cpp src/KikiDisplayRegions.cpp
		src/KikiJson.cpp src/KikiSetup.cpp src/game_library/GameInstallation.cpp src/game_library/RomSetArchive.cpp
		src/game_library/RomSetNames.cpp)
	target_include_directories(kiki_runtime_lanes_test PRIVATE src "${sdk}" "${sdk_include}"
		"${KIKI_VPX_INCLUDE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated")
	target_compile_definitions(kiki_runtime_lanes_test PRIVATE KIKI_HOST_BUILD
		KIKI_HOST_BUILD_ID="${digest}" KIKI_HOST_LIBRARY_NAME="${library}" KIKI_GENERATED_VERSION)
	target_compile_options(kiki_runtime_lanes_test PRIVATE -UNDEBUG)
	add_dependencies(kiki_runtime_lanes_test kiki_plugin_version)
	if(WIN32)
		target_link_libraries(kiki_runtime_lanes_test PRIVATE bcrypt)
	else()
		find_package(Threads REQUIRED)
		target_link_libraries(kiki_runtime_lanes_test PRIVATE Threads::Threads)
	endif()
	add_test(NAME kiki_runtime_lanes COMMAND kiki_runtime_lanes_test)
	
		
	add_executable(kiki_topper_test tests/KikiTopperTest.cpp src/KikiTopper.cpp
		src/KikiTopperLayout.cpp src/KikiTopperScene.cpp src/KikiTopperVideo.cpp src/KikiJson.cpp
		src/KikiMp4.cpp src/KikiFfmpegH264.cpp)
	target_link_libraries(kiki_topper_test PRIVATE kiki_vpx kiki_ffmpeg_decoder)
	add_test(NAME kiki_topper_unload COMMAND kiki_topper_test unload)
	add_test(NAME kiki_topper_image_cache COMMAND kiki_topper_test image-cache)
	add_test(NAME kiki_topper_sources COMMAND kiki_topper_test sources)
	add_executable(kiki_json_test tests/KikiJsonTest.cpp src/KikiJson.cpp)
	target_include_directories(kiki_json_test PRIVATE src)
	add_test(NAME kiki_json COMMAND kiki_json_test)
	add_executable(kiki_topper_layout_test tests/KikiTopperLayoutTest.cpp
		src/KikiTopperLayout.cpp src/KikiTopperScene.cpp src/KikiJson.cpp)
	target_include_directories(kiki_topper_layout_test PRIVATE src "${KIKI_VPX_INCLUDE_DIR}")
	add_test(NAME kiki_topper_layout COMMAND kiki_topper_layout_test)
	add_executable(kiki_topper_scene_test tests/KikiTopperSceneTest.cpp src/KikiTopperScene.cpp src/KikiJson.cpp)
	target_include_directories(kiki_topper_scene_test PRIVATE src "${KIKI_VPX_INCLUDE_DIR}")
	if(WIN32)
		target_link_libraries(kiki_topper_scene_test PRIVATE windowscodecs ole32)
	endif()
	add_test(NAME kiki_topper_scene COMMAND kiki_topper_scene_test)
	add_executable(kiki_mp4_test tests/KikiMp4Test.cpp src/KikiMp4.cpp)
	target_include_directories(kiki_mp4_test PRIVATE src)
	add_test(NAME kiki_mp4 COMMAND kiki_mp4_test)
	add_executable(kiki_topper_video_test tests/KikiTopperVideoTest.cpp
		src/KikiTopperVideo.cpp src/KikiMp4.cpp src/KikiFfmpegH264.cpp)
	target_link_libraries(kiki_topper_video_test PRIVATE kiki_ffmpeg_decoder)
	target_include_directories(kiki_topper_video_test PRIVATE src "${KIKI_VPX_INCLUDE_DIR}")
	add_test(NAME kiki_topper_video COMMAND kiki_topper_video_test)

add_executable(kiki_image_alias_test tests/KikiImageAliasTest.cpp)
target_link_libraries(kiki_image_alias_test PRIVATE kiki_vpx)
add_test(NAME kiki_image_alias COMMAND kiki_image_alias_test)
