#include <windows.h>
#include "plugins/MsgPlugin.h"
#include <filesystem>
#include <iostream>

int main(int argc, char** argv)
{
	if (argc != 2) {
		std::cerr << "Expected the packaged plugin DLL path\n";
		return 1;
	}
	const auto path = std::filesystem::absolute(argv[1]).lexically_normal();
	// Resolve imports as well as exports: inspecting the PE alone would miss
	// a missing runtime dependency in the package installed beside this DLL.
	HMODULE plugin = LoadLibraryExW(path.c_str(), nullptr,
		LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!plugin) {
		std::cerr << "Cannot load plugin, Windows error " << GetLastError() << '\n';
		return 1;
	}
	// Older Gadget versions use the score-policy marker to promise disposable editor saves.
	bool valid = !GetProcAddress(plugin, "KikiRuntimeProviderV1") &&
	             !GetProcAddress(plugin, "KikiScorePolicyV1");
	for (const char* symbol : {"KikiPluginLoad", "KikiPluginUnload", "KikiB2SPluginLoad", "KikiB2SPluginUnload",
	                           "KikiRomSetsV1", "KikiRomSetsV2", "KikiSelectedRomV1", "KikiProfileZipV1"}) {
		if (!GetProcAddress(plugin, symbol)) {
			std::cerr << "Missing plugin export: " << symbol << '\n';
			valid = false;
		}
	}
	// This executable identifies as VPX 10.8.1. No host API may be touched.
	if (valid) {
		auto load = reinterpret_cast<void(MSGPIAPI*)(unsigned int, const MsgPluginAPI*)>(GetProcAddress(plugin, "KikiPluginLoad"));
		auto unload = reinterpret_cast<void(MSGPIAPI*)()>(GetProcAddress(plugin, "KikiPluginUnload"));
		load(1, nullptr);
		unload();
	}
	FreeLibrary(plugin);
	return valid ? 0 : 1;
}
