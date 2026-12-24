#pragma once

#include <array>
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace Kiki {

inline std::string DiagnosticFileHash(const std::filesystem::path& path)
{
#ifdef _WIN32
	std::ifstream input(path, std::ios::binary);
	if (!input) return "unavailable";
	BCRYPT_ALG_HANDLE algorithm = nullptr;
	BCRYPT_HASH_HANDLE hash = nullptr;
	NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
	if (status >= 0) status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
	std::array<char, 65536> buffer{};
	while (status >= 0 && input) {
		input.read(buffer.data(), buffer.size());
		if (input.gcount()) status = BCryptHashData(hash,
			reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(input.gcount()), 0);
	}
	std::array<unsigned char, 32> digest{};
	if (status >= 0 && input.eof()) status = BCryptFinishHash(hash, digest.data(), digest.size(), 0);
	else status = -1;
	if (hash) BCryptDestroyHash(hash);
	if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
	if (status < 0) return "unavailable";
	const char* hex = "0123456789abcdef";
	std::string result;
	for (const auto byte : digest) { result += hex[byte >> 4]; result += hex[byte & 15]; }
	return result;
#else
	(void)path;
	return "unavailable";
#endif
}

inline void WriteDiagnosticFileIdentity(std::ostream& output, const char* label,
	const std::filesystem::path& path, bool debug)
{
	const auto utf8 = path.u8string();
	output << label << "_path=" << std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size())
		<< '\n' << label << "_sha256=" << (debug ? DiagnosticFileHash(path) : "not_computed_at_launch") << '\n';
}

inline void WriteDiagnosticModuleIdentity(std::ostream& output, const char* label,
	const void* address, bool debug)
{
#ifdef _WIN32
	HMODULE module = nullptr;
	if (address && !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
	    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(address), &module)) {
		output << label << "_path=unavailable\n";
		return;
	}
	std::array<wchar_t, 32768> path{};
	const auto length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
	if (length && length < path.size()) WriteDiagnosticFileIdentity(output, label, path.data(), debug);
#else
	(void)address;
	(void)debug;
	output << label << "_path=unavailable\n";
#endif
}

} // namespace Kiki
