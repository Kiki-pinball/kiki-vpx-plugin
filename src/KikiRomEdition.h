// license:GPLv3+
#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>

namespace Kiki {

// A Gadget launch can select a different ZIP for the matching table.
// Save paths always come from the table's normal VPX configuration.
inline std::string SelectedRomEdition(const std::filesystem::path& table, const std::string& profile)
{
#ifdef _WIN32
	const auto selected = _wgetenv(L"KIKI_EDITION_TABLE");
	if (!selected || table.empty()) return {};
	const auto machine = _wgetenv(L"KIKI_EDITION_PROFILE");
	const auto rom = _wgetenv(L"KIKI_EDITION_ROM");
	std::error_code ec;
	if (!machine || !rom || !*rom ||
	    _wcsicmp(machine, std::wstring(profile.begin(), profile.end()).c_str()) != 0 ||
	    !std::filesystem::equivalent(selected, table, ec)) return {};
	const auto bytes = std::filesystem::path(rom).u8string();
	return {bytes.begin(), bytes.end()};
#else
	(void)table;
	(void)profile;
	return {};
#endif
}

} // namespace Kiki
