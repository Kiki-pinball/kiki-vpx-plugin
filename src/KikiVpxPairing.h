// license:GPLv3+
#pragma once

#include <kiki_host_catalog.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#endif

namespace Kiki {

// A cached profile lookup also returns LINKED. Only actual pairing operations
// should change the other host's default.
inline bool CompletedVpxPairing(uint32_t action, int32_t status, uint32_t state)
{
	if (status || state != KIKI_IC_LINKED) return false;
	switch (action) {
	case KIKI_IC_CHECK:
	case KIKI_IC_ACCEPT:
#ifdef KIKI_IC_CONNECT
	case KIKI_IC_CONNECT:
#endif
		return true;
	default:
		return false;
	}
}

#ifdef _WIN32
// Gadget can be closed or installed in a different folder. Publish only the
// time of this pairing, never the player, device credential or pairing code.
inline bool RecordVpxPairing(const std::filesystem::path& ini)
{
	if (ini.empty()) return true; // Session-only host.
	std::error_code error;
	std::filesystem::create_directories(ini.parent_path(), error);
	if (error) return false;
	FILETIME now{};
	GetSystemTimeAsFileTime(&now);
	const auto stamp = (static_cast<uint64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
	return WritePrivateProfileStringW(L"IC", L"VpxPairing", std::to_wstring(stamp).c_str(), ini.c_str()) != 0;
}
#endif

} // namespace Kiki
