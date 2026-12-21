# Notices come from the selected compiler prefix. MSYS2 split its GCC runtime
# packages in 16.2; both supported layouts retain their exact upstream texts.
# See docs/WINDOWS_COMPILER_NOTICES.md for the verified package inventories.
function(kiki_mingw_notice_layout layout output_paths output_names)
	if(layout STREQUAL "legacy-gcc-libs")
		set(notice_paths gcc-libs/README gcc-libs/COPYING3
			gcc-libs/COPYING.RUNTIME gcc-libs/COPYING.LIB)
		set(notice_names GCC-RUNTIME-README.txt GCC-COPYING3.txt
			GCC-COPYING.RUNTIME.txt GCC-COPYING.LIB.txt)
	elseif(layout STREQUAL "split-gcc")
		# The compiler package owns the static libgcc/libstdc++/libatomic
		# archives and these GPL3/runtime-exception notices after the split.
		set(notice_paths gcc/COPYING3 gcc/COPYING.RUNTIME)
		set(notice_names GCC-COPYING3.txt GCC-COPYING.RUNTIME.txt)
	else()
		message(FATAL_ERROR "Unsupported producing compiler notice layout: ${layout}")
	endif()
	list(APPEND notice_paths crt/COPYING crt/COPYING.MinGW-w64-runtime.txt
		crt/COPYING.MinGW-w64.txt libwinpthread/COPYING)
	list(APPEND notice_names MINGW-CRT-COPYING.txt MINGW-CRT-COPYING.MinGW-w64-runtime.txt
		MINGW-CRT-COPYING.MinGW-w64.txt WINPTHREAD-COPYING.txt)
	set(${output_paths} "${notice_paths}" PARENT_SCOPE)
	set(${output_names} "${notice_names}" PARENT_SCOPE)
endfunction()

function(kiki_find_mingw_notices compiler_path output_sources output_layout)
	if(NOT IS_ABSOLUTE "${compiler_path}" OR NOT EXISTS "${compiler_path}")
		message(FATAL_ERROR "MinGW notices require the configured compiler's absolute path")
	endif()
	file(REAL_PATH "${compiler_path}" compiler_path)
	get_filename_component(compiler_directory "${compiler_path}" DIRECTORY)
	get_filename_component(compiler_prefix "${compiler_directory}" DIRECTORY)
	# Prefer the current compiler package when both directories remain after
	# an upgrade. A partial current layout must not fall back to stale notices.
	if(EXISTS "${compiler_prefix}/share/licenses/gcc")
		set(notice_layout split-gcc)
	elseif(EXISTS "${compiler_prefix}/share/licenses/gcc-libs")
		set(notice_layout legacy-gcc-libs)
	else()
		message(FATAL_ERROR "No supported producing compiler notices under ${compiler_prefix}")
	endif()
	kiki_mingw_notice_layout("${notice_layout}" notice_paths notice_names)
	set(notice_sources)
	foreach(notice_path IN LISTS notice_paths)
		set(source_notice "${compiler_prefix}/share/licenses/${notice_path}")
		if(NOT EXISTS "${source_notice}" OR IS_DIRECTORY "${source_notice}")
			message(FATAL_ERROR "Required producing compiler notice is missing: ${source_notice}")
		endif()
		list(APPEND notice_sources "${source_notice}")
	endforeach()
	set(${output_sources} "${notice_sources}" PARENT_SCOPE)
	set(${output_layout} "${notice_layout}" PARENT_SCOPE)
endfunction()

# The post-build script checks that the installation still matches the layout
# detected at configure time, then preserves each notice without rewriting it.
if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
	if(NOT DEFINED NOTICE_DIRECTORY)
		message(FATAL_ERROR "NOTICE_DIRECTORY is required for compiler notice staging")
	endif()
	kiki_mingw_notice_layout("${KIKI_MINGW_NOTICE_LAYOUT}" notice_paths notice_names)
	kiki_find_mingw_notices("${COMPILER_PATH}" notice_sources detected_layout)
	if(NOT detected_layout STREQUAL KIKI_MINGW_NOTICE_LAYOUT)
		message(FATAL_ERROR "Producing compiler notice layout changed; reconfigure the build")
	endif()
	file(MAKE_DIRECTORY "${NOTICE_DIRECTORY}")
	foreach(source_notice notice_name IN ZIP_LISTS notice_sources notice_names)
		file(COPY_FILE "${source_notice}" "${NOTICE_DIRECTORY}/${notice_name}" ONLY_IF_DIFFERENT)
	endforeach()
endif()
