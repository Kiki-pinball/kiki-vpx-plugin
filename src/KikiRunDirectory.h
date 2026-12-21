#pragma once

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <system_error>

namespace Kiki {

inline std::string RunProfileSegment(std::string profile)
{
	for (char& c : profile)
		if (static_cast<unsigned char>(c) < 32 || std::string("<>:\"/\\|?*").find(c) != std::string::npos)
			c = '_';
	while (!profile.empty() && (profile.back() == '.' || profile.back() == ' '))
		profile.pop_back();
	return profile.empty() ? "unknown" : profile;
}

inline std::filesystem::path CreateRunDirectory(const std::filesystem::path& base,
	const std::string& profile, std::error_code& error)
{
	const auto root = base / "run" / RunProfileSegment(profile);
	std::filesystem::create_directories(root, error);
	if (error) return {};
	const auto now = std::chrono::system_clock::now();
	const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
	const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
	std::tm local{};
#ifdef _WIN32
	localtime_s(&local, &seconds);
#else
	localtime_r(&seconds, &local);
#endif
	char stamp[48];
	std::snprintf(stamp, sizeof(stamp), "%04d%02d%02d-%02d%02d%02d-%03d",
		local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
		local.tm_hour, local.tm_min, local.tm_sec, static_cast<int>(millis % 1000));
	for (unsigned attempt = 0; attempt < 10000; ++attempt) {
		char suffix[12];
		std::snprintf(suffix, sizeof(suffix), "-%04u", attempt);
		auto directory = root / (std::string(stamp) + suffix);
		if (std::filesystem::create_directory(directory, error)) return directory;
		if (error) return {};
	}
	error = std::make_error_code(std::errc::file_exists);
	return {};
}

} // namespace Kiki
