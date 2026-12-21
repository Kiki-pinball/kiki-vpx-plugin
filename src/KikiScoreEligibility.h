#pragma once
#include <algorithm>
#include <cwctype>
#include <string>
#include <vector>
#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#endif

namespace Kiki {
inline bool ScoreEligibleArguments(const std::vector<std::wstring>& arguments)
{
	bool play = false;
	for (size_t i = 1; i < arguments.size(); ++i) {
		auto option = arguments[i];
		std::transform(option.begin(), option.end(), option.begin(), std::towlower);
		if (option == L"-edit" || option == L"/edit") return false;
		if (option == L"-play" && i + 1 < arguments.size()) {
			auto table = arguments[i + 1];
			std::transform(table.begin(), table.end(), table.begin(), std::towlower);
			play = table.size() > 4 && table.substr(table.size() - 4) == L".vpx";
		}
	}
	return play;
}

inline bool ScoreEligibleLaunch()
{
#if defined(_WIN32)
	int count = 0;
	auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
	if (!argv) return false;
	std::vector<std::wstring> arguments(argv, argv + count);
	LocalFree(argv);
	return ScoreEligibleArguments(arguments);
#else
	// Until the adapter can attest the launch mode, do not record scores.
	return false;
#endif
}
}
