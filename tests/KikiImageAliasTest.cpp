#include "KikiHost.h"
// license:GPLv3+
#include "KikiRomEdition.h"
#include <kiki/kiki_rom_profiles.h>
#include <kiki/kiki_save_paths.h>
#include "KikiSetup.h"
#include "game_library/GameInstallation.h"
#ifdef KIKI_TEST_ADDITIONAL_PROFILES
#include KIKI_TEST_ADDITIONAL_PROFILES
#endif

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {
void Check(bool condition, const char* message)
{
	if (!condition) throw std::runtime_error(message);
}

void Game(const fs::path& image, const char* id)
{
	fs::create_directories(image / "games" / id);
	std::ofstream(image / "games" / id / "game") << "test fixture";
}

fs::path Path(const std::string& value)
{
	return Kiki::PathFromUtf8(value.c_str());
}
}

static uint32_t ProfileCount() {
    auto id = Kiki::HostRecord<kiki_host_identity>();
    return !kiki_host_get_identity(&id) ? id.profiles : 0;
}

static int ProfileInfo(uint32_t index, kiki_machine_profile_info_t* out) {
    auto row = Kiki::HostRecord<kiki_host_profile>();
    auto inv = Kiki::HostRecord<kiki_host_inventory>();
    if (kiki_host_profile_at(index, &row) || kiki_host_get_inventory(index, &inv)) return -1;
    if (std::string_view(row.system_id) == "spike2") out->platform = KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF;
    out->profile_id_utf8 = row.profile_id;
    out->game_dir_name_utf8 = inv.directory;
    out->game_version_utf8 = row.game_version;
    return 0;
}

int main()
{
	const fs::path fixture = fs::temp_directory_path() /
		("kiki-image-alias-" + std::to_string(
			std::chrono::steady_clock::now().time_since_epoch().count()));
	int result = 0;
	try {
		// Exercise the shipped metadata, not a plugin-maintained alias table.
		kiki_machine_profile_info_t info{};
		bool found = false;
		for (size_t index = 0; index < ProfileCount(); ++index) {
			info = {};
			info.struct_size = sizeof(info);
			if (ProfileInfo(index, &info) == KIKI_STATUS_OK &&
			    info.profile_id_utf8 && std::strcmp(info.profile_id_utf8, "BATMAN_66/1.14.0") == 0) {
				found = true;
				break;
			}
		}
		Check(found && std::strcmp(info.game_dir_name_utf8, "batman") == 0 &&
			std::strcmp(info.game_version_utf8, "1.14.0") == 0,
			"runtime catalog supplies Batman's image alias and exact version");
		Kiki::AssetPathSettings settings;
		settings.profileId = "BATMAN_66/1.14.0";
		settings.profileInfo = &info;
		Kiki::AssetPaths paths;
		std::string error;
		const fs::path table = fixture / "table";
		const fs::path bank = table / Path("bank-\xe6\x97\xa5\xe6\x9c\xac");
		fs::create_directories(bank);
#ifdef _WIN32
		const auto file = table / "Game.vpx";
		const auto otherFile = table / "Other.vpx";
		std::ofstream(file) << "test";
		std::ofstream(otherFile) << "other";
		const auto mod = bank / "bm66_114h_custom.zip";
		std::ofstream(mod, std::ios::binary) << "PK\x03\x04";
		_wputenv_s(L"KIKI_EDITION_TABLE", file.c_str());
		_wputenv_s(L"KIKI_EDITION_PROFILE", L"BATMAN_66/1.14.0");
		_wputenv_s(L"KIKI_EDITION_ROM", mod.c_str());
		const auto selected = Kiki::SelectedRomEdition(file, settings.profileId);
		Check(Path(selected) == mod, "modified ROM reaches the matching table");
		auto modSettings = settings;
		modSettings.game = modSettings.sysroot = selected.c_str();
		modSettings.statesRoot = "Custom saves";
		Check(Kiki::ResolveKikiAssetPaths(table, modSettings, &paths, &error) &&
			Path(paths.game) == mod && Path(paths.state) == table / "Custom saves" / "batman_66-1.14.0",
			"modified ROM uses the configured profile save directory");
		std::string installed;
		Check(Path(Kiki::SelectedRomEdition(file, "BATMAN_66/1.13.0", true, &installed)) == mod &&
			installed == settings.profileId &&
			Kiki::SelectedRomEdition(file, "TMNT_LE/1.59.0", true).empty() &&
			Path(Kiki::SelectedRomEdition(file, "", true)) == mod &&
			Kiki::SelectedRomEdition(otherFile, settings.profileId, true).empty() &&
			Kiki::SelectedRomEdition(file, "BATMAN_66/1.13.0").empty(),
			"other editor tables and profiles retain their own ROM");
		_wputenv_s(L"KIKI_EDITION_TABLE", L"");
		_wputenv_s(L"KIKI_EDITION_PROFILE", L"");
		_wputenv_s(L"KIKI_EDITION_ROM", L"");
#endif
		std::string bankPath;
		Check(Kiki::ResolveNodeLcdBankPath({}, "", &bankPath, &error) && bankPath.empty(),
			"empty bank setting needs no active table");
		Check(Kiki::ResolveNodeLcdBankPath(table, "bank-\xe6\x97\xa5\xe6\x9c\xac", &bankPath, &error) &&
			Path(bankPath) == bank, "bank path is UTF-8 and relative to the table");
		const auto bankUtf8 = bank.u8string();
		const std::string absoluteBank(bankUtf8.begin(), bankUtf8.end());
		Check(Kiki::ResolveNodeLcdBankPath({}, absoluteBank.c_str(), &bankPath, &error) &&
			Path(bankPath) == bank, "absolute bank path needs no table directory");
		Check(!Kiki::ResolveNodeLcdBankPath({}, "bank", &bankPath, &error),
			"relative bank requires table context");
		Check(!Kiki::ResolveNodeLcdBankPath(table, "missing", &bankPath, &error) && bankPath.empty(),
			"missing bank is an actionable configuration error");
		std::ofstream(table / "file.ppm") << "not a directory";
		Check(!Kiki::ResolveNodeLcdBankPath(table, "file.ppm", &bankPath, &error),
			"bank setting selects a directory, not an individual frame");
		Check(!Kiki::ResolveNodeLcdBankPath(table, "\xff", &bankPath, &error),
			"invalid UTF-8 bank path is rejected");
		const fs::path images = table / "kiki" / "images";
		const fs::path canonical = images / "batman_66-1.14.0";
		const fs::path alias = images / "batman-1.14.0";
		const fs::path state = kiki::saves::root() / "batman_66-1.14.0";
		Game(alias, "batman");
		Check(Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"accept image-identity folder when canonical folder is absent");
		Check(Path(paths.sysroot) == alias && Path(paths.game) == alias / "games" / "batman" / "game" &&
			Path(paths.state) == state && paths.installationId == "batman_66-1.14.0",
			"fallback changes only image paths, preserving save and Controller identity");
		Game(canonical, "batman");
		Check(Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error) && Path(paths.sysroot) == canonical,
			"prefer canonical image when both naming conventions exist");
		fs::remove(canonical / "games" / "batman" / "game");
		Check(!Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"do not hide a broken canonical image with fallback");
		fs::remove_all(canonical);
		std::ofstream(canonical) << "not a directory";
		Check(!Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"do not hide a file occupying the canonical path");
		fs::remove(canonical);
		Game(alias, "other_game");
		Check(!Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"reject an ambiguous alias containing multiple games");
		fs::remove_all(alias / "games" / "batman");
		Check(!Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"reject a different game in an alias folder");
		fs::remove_all(alias);
		Game(images / "batman-1.13.0", "batman");
		Check(!Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"never select another firmware version");
		Game(alias, "batman");
		settings.profileInfo = nullptr;
		Check(!Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"no guessed aliases without runtime metadata");
		settings.profileInfo = &info;
		const char* profile = info.profile_id_utf8;
		info.profile_id_utf8 = "OTHER/1.14.0";
		Check(!Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"metadata must match the exact requested profile");
		info.profile_id_utf8 = profile;
		settings.sysroot = "chosen-image";
		Game(table / "chosen-image", "batman");
		Check(Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error) &&
			Path(paths.sysroot) == table / "chosen-image", "explicit image remains authoritative");
		settings.sysroot = "missing-explicit-image";
		Check(!Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error),
			"missing explicit image never falls back");
		settings.sysroot = nullptr;
		Game(table / "kiki" / "root", "batman");
		Check(Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error) &&
			Path(paths.sysroot) == table / "kiki" / "root" &&
			Path(paths.state) == table / "kiki" / "state", "legacy layout remains authoritative");
		settings.imagesRoot = "custom-images";
		settings.statesRoot = "custom-states";
		Game(table / "custom-images" / "batman-1.14.0", "batman");
		Check(Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error) &&
			Path(paths.sysroot) == table / "custom-images" / "batman-1.14.0" &&
			Path(paths.state) == table / "custom-states" / "batman_66-1.14.0",
			"custom library roots support fallback and override legacy layout");
		// A different metadata mapping exercises the general rule.
		settings.profileId = info.profile_id_utf8 = "TMNT_LE/1.59.0";
		info.game_dir_name_utf8 = "turtles_le";
		info.game_version_utf8 = "1.59.0";
		Game(table / "custom-images" / "turtles_le-1.59.0", "turtles_le");
		Check(Kiki::ResolveKikiAssetPaths(table, settings, &paths, &error) &&
			Path(paths.sysroot).filename() == "turtles_le-1.59.0" &&
			paths.installationId == "tmnt_le-1.59.0", "aliases are not hardcoded to Batman");

		// A Spike 2 game installed as its self-contained PinMAME ROM set.
		kiki_machine_profile_info_t deadpool{};
		found = false;
		for (size_t index = 0; index < ProfileCount(); ++index) {
			deadpool = {};
			deadpool.struct_size = sizeof(deadpool);
			if (ProfileInfo(index, &deadpool) == KIKI_STATUS_OK &&
			    deadpool.profile_id_utf8 &&
			    std::strcmp(deadpool.profile_id_utf8, "DEADPOOL_LE/1.16.0") == 0) {
				found = true;
				break;
			}
		}
		Check(found, "runtime catalog supplies Deadpool LE 1.16.0");
		Kiki::AssetPathSettings setSettings;
		setSettings.profileId = "DEADPOOL_LE/1.16.0";
		setSettings.profileInfo = &deadpool;
		setSettings.gameFormats = Kiki::CompiledProfile(deadpool.profile_id_utf8)->formats;
		const fs::path setTable = fixture / "set-table";
		const fs::path setImages = setTable / "kiki" / "images";
		fs::create_directories(setImages);
		std::ofstream(setImages / "dpool_116h.zip", std::ios::binary) << "PK\x03\x04";
		std::ofstream(setImages / "deadpool_le-1.16.0.zip", std::ios::binary) << "PK\x03\x04";
		Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
			Path(paths.game) == setImages / "deadpool_le-1.16.0.zip" &&
			Path(paths.sysroot) == setImages / "deadpool_le-1.16.0.zip" &&
			Path(paths.state) == kiki::saves::root() / "deadpool_le-1.16.0" &&
			paths.discoveredGameId == "deadpool_le" && paths.installationId == "deadpool_le-1.16.0",
			"the profile ZIP takes precedence and keeps canonical state");
		auto explicitSet = setSettings;
		explicitSet.game = "kiki/images/dpool_116h.zip";
		Check(Kiki::ResolveKikiAssetPaths(setTable, explicitSet, &paths, &error) &&
			Path(paths.game) == setImages / "dpool_116h.zip" && paths.sysroot == paths.game,
			"use the selected ZIP as the default system root");
		const auto sibling = setImages / "dpool_116h.zip.kiki-system";
		std::ofstream(sibling, std::ios::binary) << "broken";
		Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
			paths.game == paths.sysroot, "ignore obsolete system companions");
		fs::remove(sibling);
		auto extractedOnly = setSettings;
		extractedOnly.gameFormats &= ~KIKI_GAME_FORMAT_ROM_SET;
		Check(!Kiki::ResolveKikiAssetPaths(setTable, extractedOnly, &paths, &error),
			"skip ZIPs when the selected runtime only supports directories");
		Game(setImages / "deadpool_le-1.16.0", "deadpool_le");
		Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
			Path(paths.sysroot) == setImages / "deadpool_le-1.16.0.zip",
			"a converted ROM set takes precedence while the extracted original is retained");
		fs::remove_all(setImages / "deadpool_le-1.16.0");
		fs::remove(setImages / "dpool_116h.zip");
		fs::remove(setImages / "deadpool_le-1.16.0.zip");
		std::ofstream(setImages / "dpool_115h.zip", std::ios::binary) << "PK\x03\x04";
		kiki::spike2::RomAssociation(setImages / "dpool_115h.zip").remember("DEADPOOL_LE/1.16.0");
		Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
			Path(paths.game) == setImages / "dpool_115h.zip" && paths.sysroot == paths.game,
			"select a nearby release of the same model");
		fs::remove(setImages / "dpool_115h.zip");
		const auto pinRoms = setTable / "pinmame" / "roms";
		fs::create_directories(pinRoms);
		const auto localSet = pinRoms / "dpool_116h.zip";
		std::ofstream(localSet, std::ios::binary) << "PK\x03\x04";
		kiki::spike2::RomAssociation(localSet).remember("DEADPOOL_LE/1.16.0");
		Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
			Path(paths.game) == localSet && paths.sysroot == paths.game,
			"load a table-local VPMU ZIP by profile");
		Check(Path(Kiki::FindSpike2Set(setTable, nullptr, "dpool_116h", "")) == localSet &&
			Path(Kiki::FindSpike2Set(setTable, "kiki/images", "dpool_116h", "")) == localSet &&
			Kiki::FindSpike2Set(setTable, "custom", "dpool_116h", "").empty(),
			"honor explicit ImagesPath while discovering table-local sets by default");
		fs::remove(localSet);
		const auto edition = setImages / "dpool_117h_music.zip";
		std::ofstream(edition, std::ios::binary) << "PK\x03\x04";
		kiki::spike2::RomAssociation(edition).remember("DEADPOOL_LE/1.16.0");
		Check(Path(Kiki::FindSpike2Set(setTable, nullptr, "", "")) == edition &&
			Path(Kiki::FindSpike2Set(setTable, nullptr, "dpool_117h_music", "")) == edition,
			"find a modified set without requiring ProfileId");
		Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
			Path(paths.game) == edition && paths.sysroot == paths.game,
			"allow a single modified release without a stock ZIP");
		const auto inferred = Kiki::ResolvedProfile::ForRom(paths.game, "");
		Check(inferred && std::string_view(inferred->get().game_id) == "DEADPOOL_LE",
			"reuse the profile for a modified set");
		const auto other = setImages / "bm66_114h.zip";
		std::ofstream(other, std::ios::binary) << "PK\x03\x04";
		kiki::spike2::RomAssociation(other).remember("BATMAN_66/1.14.0");
		Check(Kiki::FindSpike2Set(setTable, nullptr, "", "").empty() &&
			Path(Kiki::FindSpike2Set(setTable, nullptr, "bm66_114h", "")) == other,
			"GameName selects the intended set in a shared folder");
		auto direct = setSettings;
		direct.imagesRoot = "kiki/images/dpool_117h_music.zip";
		Check(Kiki::ResolveKikiAssetPaths(setTable, direct, &paths, &error) &&
			Path(paths.game) == edition && paths.sysroot == paths.game,
			"a direct ZIP path also works with a known profile");
		Check(Path(Kiki::FindSpike2Set(setTable, nullptr, "dpool_116h", "")) == edition,
			"a set hint prefers a nearby version of the same game");
		fs::remove(edition);
		const auto legacy = setImages / "deadpool_le-1.19.0.zip";
		std::ofstream(legacy, std::ios::binary) << "PK\x03\x04";
		Check(Path(Kiki::FindSpike2Set(setTable, nullptr, "", "DEADPOOL_LE/1.16.0")) == legacy,
			"recognize older installation names in a shared folder");
		fs::remove(legacy);
		Check(Kiki::FindSpike2Set(setTable, nullptr, "dpool_116h", "").empty(),
			"a known set hint does not select an unrelated title");
		fs::remove(other);

		// Use actual runtime profiles, including titles where game_dir_name
		// differs from the table's ProfileId. Archive contents are tested by
		// the runtime. This fixture exercises discovery and precedence only.
		size_t matched = 0;
		for (size_t index = 0; index < ProfileCount(); ++index) {
			kiki_machine_profile_info_t entry{};
			entry.struct_size = sizeof(entry);
			Check(ProfileInfo(index, &entry) == KIKI_STATUS_OK,
				"read runtime profile");
			const auto formats = Kiki::CompiledProfile(entry.profile_id_utf8)->formats;
			Check((formats & KIKI_GAME_FORMAT_ROM_SET) != 0, "declared catalog has ZIP support");
			++matched;
			std::string id(entry.profile_id_utf8);
			for (auto& ch : id) {
				if (ch == '/') break;
				if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
			}
			id.at(id.find('/')) = '-';
			const fs::path zip = setImages / (id + ".zip");
			Kiki::AssetPathSettings selected;
			selected.profileId = entry.profile_id_utf8;
			selected.profileInfo = &entry;
			selected.gameFormats = formats;
			std::ofstream(zip, std::ios::binary) << "PK\x03\x04";
			Check(Kiki::ResolveKikiAssetPaths(setTable, selected, &paths, &error) &&
				Path(paths.game) == zip && Path(paths.sysroot) == zip &&
				paths.installationId == id && paths.discoveredGameId == entry.game_dir_name_utf8 &&
				Path(paths.state) == kiki::saves::root() / id,
				"profile ZIP resolves to one game and its canonical state");
			fs::remove(zip);
		}
		Check(matched && matched == ProfileCount(), "every profile resolves by ZIP");

		auto checkVersion = [&](const char* profile, const char* directory, const char* version,
			const char* otherVersion, uint32_t platform) {
			const std::string prefix = std::string(directory) + "-";
			const auto extracted = setImages / (prefix + version);
			const auto zip = setImages / (prefix + version + ".zip");
			kiki_machine_profile_info_t entry{};
			entry.profile_id_utf8 = profile;
			entry.game_dir_name_utf8 = directory;
			entry.game_version_utf8 = version;
			entry.platform = platform;
			Kiki::AssetPathSettings setSettings;
			setSettings.profileId = entry.profile_id_utf8;
			setSettings.profileInfo = &entry;
			setSettings.gameFormats = KIKI_HOST_ROM_SET | KIKI_HOST_EXTRACTED;
			std::ofstream(setImages / (prefix + otherVersion + ".zip"), std::ios::binary) << "PK\x03\x04";
			Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) ==
				(platform == KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF), "version fallback applies to SPIKE 2");
			Game(extracted, directory);
			std::ofstream(zip, std::ios::binary) << "broken";
			Check(!Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error),
				"a broken selected ZIP cannot silently run another copy");
			std::ofstream(zip, std::ios::binary) << "PK\x03\x04";
			Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
				Path(paths.game) == zip, "profile ZIP wins over a retained directory");
			setSettings.gameFormats &= ~KIKI_GAME_FORMAT_ROM_SET;
			Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
				Path(paths.sysroot) == extracted, "honor a directory-only runtime");
			setSettings.gameFormats |= KIKI_GAME_FORMAT_ROM_SET;
			const auto chosen = prefix + "chosen";
			setSettings.sysroot = chosen.c_str();
			Game(setTable / setSettings.sysroot, directory);
			Check(Kiki::ResolveKikiAssetPaths(setTable, setSettings, &paths, &error) &&
				Path(paths.sysroot) == setTable / setSettings.sysroot, "explicit root overrides profile ZIP");
		};
		checkVersion("GODZILLA_LE/1.16.0", "godzilla_le", "1.16.0", "1.15.0",
			KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF);
#ifdef KIKI_TEST_ADDITIONAL_PROFILES
		checkVersion(DevelopmentProfiles::archiveProfile, DevelopmentProfiles::directory,
			DevelopmentProfiles::version, DevelopmentProfiles::otherVersion, DevelopmentProfiles::platform);
#endif
	} catch (const std::exception& error) {
		std::fprintf(stderr, "FAIL: %s\n", error.what());
		result = 1;
	}
	fs::remove_all(fixture);
	return result;
}
