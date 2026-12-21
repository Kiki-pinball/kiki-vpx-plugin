#ifndef KIKI_VPX_SETUP_H
#define KIKI_VPX_SETUP_H

#include <kiki/kiki_game_formats.h>

#include <filesystem>
#include <string>

namespace Kiki {

struct AssetPaths {
	std::string game;
	std::string sysroot;
	std::string state;
	std::string discoveredGameId;
	std::string installationId;
};

struct AssetPathSettings {
	const char* game = nullptr;
	const char* sysroot = nullptr;
	const char* state = nullptr;
	const char* imagesRoot = nullptr;
	const char* statesRoot = nullptr;
	const char* profileId = nullptr;
	// Metadata for this exact profile, supplied by the runtime catalog.
	const kiki_machine_profile_info_t* profileInfo = nullptr;
	uint32_t gameFormats = 0;
};

/* Resolve host setup paths without consulting VPX globals. The legacy
 * <table>/kiki/{root,state} layout remains authoritative while root exists;
 * otherwise the versioned library layout is selected. Explicit paths override
 * either layout, and ImagesPath/StatesPath explicitly opt into the library.
 * When supported, try <set>.zip then <installation-id>.zip in ImagesPath.
 * VPMU ZIPs use a matching .kiki-system sibling for the sysroot.
 * Other sets supply both the game and its sysroot. A missing
 * canonical image may use <game_dir_name>-<game_version> from the profile.
 * State and Controller identity remain canonical.
 * Automatic discovery succeeds only for one <sysroot>/games/<id>/game file. */
bool ResolveKikiAssetPaths(
	const std::filesystem::path& tableDirectory,
	const AssetPathSettings& settings,
	AssetPaths* paths,
	std::string* error);

/* Resolve the VPX Controller broadcast identity without using it for machine
 * profile selection. Falls back to the installation id derived from the
 * profile so a table only has to state ProfileId. */
std::string ResolveControllerGameId(
	const std::string& installationId,
	const std::string& controllerGameName,
	const std::string& controllerProfileId);

std::filesystem::path PathFromUtf8(const char* value);
/* Empty disables explicit selection; relative paths are anchored to the table. */
bool ResolveNodeLcdBankPath(const std::filesystem::path& tableDirectory,
	const char* setting, std::string* path, std::string* error);

/* Confirm that a descriptor selected the exact explicit profile requested by
 * this host. This is selection consistency, not executable fingerprinting. */
bool RuntimeDescriptorMatchesProfile(
	const kiki_runtime_descriptor_t& descriptor,
	const char* requestedProfileId);

/* A retained runtime may satisfy another Run request only while both the
 * emulator and its single-owner host pump are live. */
bool RuntimeSessionCanBeReused(
	kiki_runtime_state_t state,
	bool pumpRunning);

} // namespace Kiki

#endif
