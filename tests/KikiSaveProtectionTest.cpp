// license:GPLv3+
#include "KikiSaveProtection.h"
#include <cstdlib>
#include <string>

namespace Kiki {
struct KikiRuntimeConfig {
	std::string statePath;
};

namespace {
int selections = 0;
}

// Stand-in for the edition's selection so the test sees whether the launch reached it.
bool SelectPreparedGame(const kiki_host_profile&, const std::filesystem::path&, const char*, const char*,
	KikiRuntimeConfig& config, std::string* error)
{
	++selections;
	config.statePath = "selected";
	if (error) error->clear();
	return true;
}
}

namespace {
void SetProtection(const char* value)
{
#ifdef _WIN32
	static std::string entry;
	entry = std::string("KIKI_PROTECT_EDITOR_SAVES=") + (value ? value : "");
	_putenv(entry.c_str());
#else
	if (value) setenv("KIKI_PROTECT_EDITOR_SAVES", value, 1);
	else unsetenv("KIKI_PROTECT_EDITOR_SAVES");
#endif
}

kiki_host_profile Synthetic(const char* id, uint64_t capabilities)
{
	auto profile = Kiki::HostRecord<kiki_host_profile>();
	profile.system_id = "synthetic";
	profile.profile_id = id;
	profile.formats = 1;
	profile.capabilities = capabilities;
	return profile;
}

// Mirrors the launch decision in BuildRuntimeConfig: only prepared machines select an installation.
bool Launch(const kiki_host_profile& profile, bool scoreEligible, Kiki::KikiRuntimeConfig& config,
	std::string& error, bool& prepared)
{
	prepared = Kiki::UsesPreparedGame(profile);
	if (!prepared) return true;
	return Kiki::SelectPreparedLaunch(Kiki::EditorSaveProtectionRequested(scoreEligible), profile,
		"table.vpx", "images", "states", config, &error);
}
}

int main()
{
	SetProtection(nullptr);
	if (Kiki::EditorSaveProtectionRequested(false)) return 1;
	SetProtection("");
	if (Kiki::EditorSaveProtectionRequested(false)) return 2;
	SetProtection("0");
	if (Kiki::EditorSaveProtectionRequested(false)) return 3;
	SetProtection("true");
	if (Kiki::EditorSaveProtectionRequested(false)) return 4;
	SetProtection("1");
	if (!Kiki::EditorSaveProtectionRequested(false)) return 5;
	// Score-eligible play is never protected, so ordinary play keeps its saves.
	if (Kiki::EditorSaveProtectionRequested(true)) return 6;

	// Two machines with identical formats; switch timing varies independently of the launch bit.
	const kiki_host_profile prepared[] = {
		Synthetic("SYNTHETIC_PREPARED/1", KIKI_HOST_CAP_PREPARED_GAME),
		Synthetic("SYNTHETIC_PREPARED/1", KIKI_HOST_CAP_PREPARED_GAME | KIKI_HOST_CAP_REALTIME_SWITCH),
	};
	const kiki_host_profile linked[] = {
		Synthetic("SYNTHETIC_LINKED/1", KIKI_HOST_CAP_REALTIME_SWITCH),
		Synthetic("SYNTHETIC_LINKED/1", 0),
	};

	int expected = 0;
	for (const auto& profile : prepared) {
		// A protected editor launch stops before selection and leaves the config alone.
		SetProtection("1");
		Kiki::KikiRuntimeConfig config;
		config.statePath = "original";
		std::string error;
		bool routed = false;
		if (Launch(profile, false, config, error, routed) || !routed) return 7;
		if (error != Kiki::kProtectedPreparedLaunchError) return 8;
		if (Kiki::selections != expected || config.statePath != "original") return 9;

		// Score-eligible play with the variable still set selects exactly once.
		error = "stale";
		if (!Launch(profile, true, config, error, routed) || !routed || !error.empty()) return 10;
		if (Kiki::selections != ++expected || config.statePath != "selected") return 11;

		// Without a request, editor play selects exactly once more.
		SetProtection("0");
		config.statePath = "original";
		if (!Launch(profile, false, config, error, routed) || !routed) return 12;
		if (Kiki::selections != ++expected || config.statePath != "selected") return 13;
	}

	// Linked machines never reach installation selection, protected or not.
	for (const auto& profile : linked) {
		for (const char* protection : { "1", "0" }) {
			SetProtection(protection);
			Kiki::KikiRuntimeConfig config;
			config.statePath = "original";
			std::string error;
			bool routed = true;
			if (!Launch(profile, false, config, error, routed) || routed) return 14;
			if (Kiki::selections != expected || config.statePath != "original" || !error.empty()) return 15;
		}
	}

	SetProtection(nullptr);
	return 0;
}
