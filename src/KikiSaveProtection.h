// license:GPLv3+
#pragma once
#include "KikiHost.h"
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace Kiki {
inline constexpr const char* kProtectedPreparedLaunchError =
	"Kiki cannot protect saves for this machine from the editor; start the table for play instead";

// Editor launches ask Kiki to keep the installed state untouched.
inline bool EditorSaveProtectionRequested(bool scoreEligible)
{
	const char* value = std::getenv("KIKI_PROTECT_EDITOR_SAVES");
	return !scoreEligible && value && std::strcmp(value, "1") == 0;
}

// Prepared machines play against their installed state and have no practice copy, so a protected request stops before selection looks up or writes anything.
inline bool SelectPreparedLaunch(bool protectEditorSaves, const kiki_host_profile& profile,
	const std::filesystem::path& table, const char* images, const char* states,
	KikiRuntimeConfig& config, std::string* error)
{
	if (protectEditorSaves) {
		if (error) *error = kProtectedPreparedLaunchError;
		return false;
	}
	return SelectPreparedGame(profile, table, images, states, config, error);
}
}
