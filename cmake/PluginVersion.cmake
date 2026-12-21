# The numeric revision is also the fourth WORD in the Windows version resource.
cmake_minimum_required(VERSION 3.24)
execute_process(COMMAND git -C "${SOURCE}" rev-parse --short HEAD
	OUTPUT_VARIABLE sha OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE sha_status ERROR_QUIET)
execute_process(COMMAND git -C "${SOURCE}" rev-list --count HEAD
	OUTPUT_VARIABLE revision OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE count_status ERROR_QUIET)
if(NOT EXISTS "${SOURCE}/.git" OR NOT sha_status EQUAL 0 OR NOT count_status EQUAL 0 OR
		NOT sha MATCHES "^[0-9a-f]+$" OR NOT revision MATCHES "^[0-9]+$")
	if(DEFINED ENV{GITHUB_ACTIONS})
		message(FATAL_ERROR "Unable to identify the plugin checkout")
	endif()
	# Local source archives can retain their original version resource.
	# The outer package inventory authenticates the metadata and its sources.
	if(NOT EXISTS "${SOURCE}/.git" AND EXISTS "${SOURCE}/source-revision.json")
		file(READ "${SOURCE}/source-revision.json" stamp)
		string(JSON commit GET "${stamp}" commit)
		string(JSON revision GET "${stamp}" revision)
		string(JSON sha GET "${stamp}" abbreviation)
		string(LENGTH "${commit}" length)
		string(LENGTH "${sha}" short_length)
		if(NOT length EQUAL 40 OR short_length LESS 7 OR NOT commit MATCHES "^[0-9a-f]+$"
				OR NOT sha MATCHES "^[0-9a-f]+$" OR NOT commit MATCHES "^${sha}"
				OR NOT revision MATCHES "^[0-9]+$")
			message(FATAL_ERROR "Invalid archived plugin version")
		endif()
	else()
		set(sha "unknown")
		set(revision 9999)
	endif()
endif()
if(revision GREATER 65535)
	message(FATAL_ERROR "The plugin revision does not fit the Windows version resource")
endif()
file(CONFIGURE OUTPUT "${OUTPUT}" CONTENT
	"#define KIKI_PLUGIN_REVISION @revision@\n#define KIKI_PLUGIN_SHA \"@sha@\"\n" @ONLY)
