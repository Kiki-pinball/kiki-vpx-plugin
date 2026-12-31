// license:GPLv3+
#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>

namespace Kiki {

struct RomEdition {
	std::string rom, state;
};

// Only a Gadget-launched table with the matching machine profile uses the
// override. Another table opened in the same editor keeps its own paths.
inline RomEdition SelectedRomEdition(const std::filesystem::path& table, const std::string& profile)
{
#ifdef _WIN32
	const auto selected = _wgetenv(L"KIKI_EDITION_TABLE");
	if (!selected || table.empty()) return {};
	const auto machine = _wgetenv(L"KIKI_EDITION_PROFILE");
	const auto rom = _wgetenv(L"KIKI_EDITION_ROM");
	const auto state = _wgetenv(L"KIKI_EDITION_STATE");
	std::error_code ec;
	if (!machine || !rom || !state || !*rom || !*state ||
	    _wcsicmp(machine, std::wstring(profile.begin(), profile.end()).c_str()) != 0 ||
	    !std::filesystem::equivalent(selected, table, ec)) return {};
	const auto utf8 = [](const std::filesystem::path& path) {
		const auto bytes = path.u8string();
		return std::string(bytes.begin(), bytes.end());
	};
	return {utf8(rom), utf8(state)};
#else
	(void)table;
	(void)profile;
	return {};
#endif
}

} // namespace Kiki
