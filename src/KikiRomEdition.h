// license:GPLv3+
#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>

namespace Kiki {

// A Gadget launch can select a different ZIP for the matching table.
// Save paths always come from the table's normal VPX configuration.
inline std::string SelectedRomEdition(const std::filesystem::path& table, const std::string& profile,
                                     bool spike2 = false, std::string* installed = nullptr)
{
#ifdef _WIN32
	const auto selected = _wgetenv(L"KIKI_EDITION_TABLE");
	if (!selected || table.empty()) return {};
	const auto machine = _wgetenv(L"KIKI_EDITION_PROFILE");
	const auto rom = _wgetenv(L"KIKI_EDITION_ROM");
	std::error_code ec;
	if (!rom || !*rom || !machine || !std::filesystem::equivalent(selected, table, ec)) return {};
	const std::wstring requested(profile.begin(), profile.end());
	const std::wstring chosen(machine);
	if (_wcsicmp(chosen.c_str(), requested.c_str()) != 0) {
		if (!spike2) return {};
		if (requested.find(L'/') != std::wstring::npos &&
		    _wcsicmp(chosen.substr(0, chosen.find(L'/')).c_str(),
		             requested.substr(0, requested.find(L'/')).c_str()) != 0) return {};
	}
	if (installed) installed->assign(chosen.begin(), chosen.end());
	const auto bytes = std::filesystem::path(rom).u8string();
	return {bytes.begin(), bytes.end()};
#else
	(void)table;
	(void)profile;
	(void)spike2;
	(void)installed;
	return {};
#endif
}

} // namespace Kiki
