#pragma once
#include <algorithm>
#include <cwctype>
#include <string>
#include <vector>
#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#elif defined(__linux__)
#include <fstream>
#elif defined(__APPLE__)
#include <crt_externs.h>
#endif

namespace Kiki {
inline bool ScoreEligibleArguments(const std::vector<std::wstring>& arguments)
{
	// VPX can start a game without a play switch, including from its table picker.
	for (size_t i = 1; i < arguments.size(); ++i) {
		auto option = arguments[i];
		if (option.empty() || (option[0] != L'-' && option[0] != L'/')) continue;
		std::transform(option.begin(), option.end(), option.begin(), std::towlower);
		option[0] = L'-';
		if (option == L"-edit" || option == L"-winedit" ||
		    option == L"-liveedit" || option == L"-povedit") return false;
	}
	return true;
}

inline bool ScoreEligibleLaunch()
{
#if defined(_WIN32)
	int count = 0;
	auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
	if (!argv) return true;
	std::vector<std::wstring> arguments(argv, argv + count);
	LocalFree(argv);
	return ScoreEligibleArguments(arguments);
#elif defined(__linux__)
	// Inspect only complete, NUL-terminated arguments.
	std::ifstream cmdline("/proc/self/cmdline", std::ios::binary);
	std::vector<std::wstring> arguments;
	std::string arg;
	while (std::getline(cmdline, arg, '\0')) {
		if (cmdline.eof()) break;
		arguments.emplace_back(arg.begin(), arg.end());
	}
	return ScoreEligibleArguments(arguments);
#elif defined(__APPLE__)
	const int count = *_NSGetArgc();
	const auto argv = *_NSGetArgv();
	if (!argv || count <= 0) return true;
	std::vector<std::wstring> arguments;
	for (int i = 0; i < count; ++i) {
		if (!argv[i]) break;
		const std::string arg(argv[i]);
		arguments.emplace_back(arg.begin(), arg.end());
	}
	return ScoreEligibleArguments(arguments);
#else
	return true;
#endif
}
}
