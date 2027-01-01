#include "KikiSetup.h"

#include "game_library/GameInstallation.h"
#include "game_library/RomSetArchive.h"
#include "game_library/RomSetNames.h"

#include <cstring>
#include <exception>
#include <stdexcept>
#include <system_error>

namespace Kiki {
namespace {

namespace fs = std::filesystem;

bool IsValidUtf8(const char* value)
{
	if (!value)
		return true;
	const unsigned char* bytes =
		reinterpret_cast<const unsigned char*>(value);
	const size_t length = std::strlen(value);
	for (size_t offset = 0; offset < length;) {
		const unsigned char first = bytes[offset];
		if (first <= 0x7fu) {
			offset++;
			continue;
		}
		if (first >= 0xc2u && first <= 0xdfu &&
		    offset + 1 < length &&
		    bytes[offset + 1] >= 0x80u && bytes[offset + 1] <= 0xbfu) {
			offset += 2;
			continue;
		}
		if (first == 0xe0u && offset + 2 < length &&
		    bytes[offset + 1] >= 0xa0u && bytes[offset + 1] <= 0xbfu &&
		    bytes[offset + 2] >= 0x80u && bytes[offset + 2] <= 0xbfu) {
			offset += 3;
			continue;
		}
		if (((first >= 0xe1u && first <= 0xecu) ||
		     (first >= 0xeeu && first <= 0xefu)) &&
		    offset + 2 < length &&
		    bytes[offset + 1] >= 0x80u && bytes[offset + 1] <= 0xbfu &&
		    bytes[offset + 2] >= 0x80u && bytes[offset + 2] <= 0xbfu) {
			offset += 3;
			continue;
		}
		if (first == 0xedu && offset + 2 < length &&
		    bytes[offset + 1] >= 0x80u && bytes[offset + 1] <= 0x9fu &&
		    bytes[offset + 2] >= 0x80u && bytes[offset + 2] <= 0xbfu) {
			offset += 3;
			continue;
		}
		if (first == 0xf0u && offset + 3 < length &&
		    bytes[offset + 1] >= 0x90u && bytes[offset + 1] <= 0xbfu &&
		    bytes[offset + 2] >= 0x80u && bytes[offset + 2] <= 0xbfu &&
		    bytes[offset + 3] >= 0x80u && bytes[offset + 3] <= 0xbfu) {
			offset += 4;
			continue;
		}
		if (first >= 0xf1u && first <= 0xf3u && offset + 3 < length &&
		    bytes[offset + 1] >= 0x80u && bytes[offset + 1] <= 0xbfu &&
		    bytes[offset + 2] >= 0x80u && bytes[offset + 2] <= 0xbfu &&
		    bytes[offset + 3] >= 0x80u && bytes[offset + 3] <= 0xbfu) {
			offset += 4;
			continue;
		}
		if (first == 0xf4u && offset + 3 < length &&
		    bytes[offset + 1] >= 0x80u && bytes[offset + 1] <= 0x8fu &&
		    bytes[offset + 2] >= 0x80u && bytes[offset + 2] <= 0xbfu &&
		    bytes[offset + 3] >= 0x80u && bytes[offset + 3] <= 0xbfu) {
			offset += 4;
			continue;
		}
		return false;
	}
	return true;
}

std::string PathToUtf8(const fs::path& path)
{
	auto value = path.u8string();
	return std::string(
		reinterpret_cast<const char*>(value.data()), value.size());
}

fs::path ResolvePath(
	const fs::path& tableDirectory,
	const char* setting,
	const fs::path& fallback)
{
	if (!setting || !setting[0])
		return fallback;
	const fs::path path = PathFromUtf8(setting);
	return path.is_absolute() || tableDirectory.empty()
		? path
		: tableDirectory / path;
}

bool HasValue(const char* value)
{
	return value && value[0];
}

bool DiscoverGame(
	const fs::path& sysroot,
	fs::path* game,
	std::string* gameId,
	std::string* error)
{
	std::error_code iteratorError;
	fs::directory_iterator entry(sysroot / "games", iteratorError);
	const fs::directory_iterator end;
	while (!iteratorError && entry != end) {
		std::error_code entryError;
		const fs::path candidate = entry->path() / "game";
		if (entry->is_directory(entryError) && !entryError &&
		    fs::is_regular_file(candidate, entryError) && !entryError) {
			if (!game->empty()) {
				if (error)
					*error = "Kiki found multiple game executables in the selected "
						"image. Use a separate image folder for each game.";
				return false;
			}
			*game = candidate;
			*gameId = PathToUtf8(entry->path().filename());
		}
		entry.increment(iteratorError);
	}
	if (iteratorError) {
		if (error)
			*error = "Kiki could not inspect the selected image's games directory";
		return false;
	}
	if (game->empty()) {
		if (error)
			*error = "Kiki found no game executable in the selected image";
		return false;
	}
	return true;
}

bool ResolveImageAlias(const AssetPathSettings& settings,
	const fs::path& imagesRoot, fs::path* image, std::string* error)
{
	const auto* info = settings.profileInfo;
	if (!info || !HasValue(info->profile_id_utf8) ||
	    std::strcmp(info->profile_id_utf8, settings.profileId) != 0 ||
	    !HasValue(info->game_dir_name_utf8) || !HasValue(info->game_version_utf8))
		return true;
	// Only a missing canonical folder permits fallback. A damaged installation
	// or an access error must remain visible instead of selecting another copy.
	std::error_code statusError;
	const auto status = fs::symlink_status(*image, statusError);
	if (statusError && statusError != std::errc::no_such_file_or_directory) {
		if (error) *error = "Kiki could not inspect the canonical image path";
		return false;
	}
	if (status.type() != fs::file_type::not_found)
		return true;
	std::string alias;
	std::string gameName(info->game_dir_name_utf8);
	for (char& character : gameName)
		if (character >= 'a' && character <= 'z')
			character = static_cast<char>(character - ('a' - 'A'));
	const std::string aliasProfile = gameName +
		"/" + info->game_version_utf8;
	if (!kiki::game_library::installationIdFromProfileId(
	        aliasProfile.c_str(), &alias, error))
		return false;
	const fs::path candidate = imagesRoot / PathFromUtf8(alias.c_str());
	// With neither folder present report the missing canonical path.
	std::error_code aliasError;
	const auto aliasStatus = fs::symlink_status(candidate, aliasError);
	if (aliasStatus.type() == fs::file_type::not_found &&
	    (!aliasError || aliasError == std::errc::no_such_file_or_directory))
		return true;
	fs::path game;
	std::string gameId;
	if (!DiscoverGame(candidate, &game, &gameId, error))
		return false;
	if (gameId != info->game_dir_name_utf8) {
		if (error) *error = "Kiki image alias contains a different game than the requested profile";
		return false;
	}
	*image = candidate;
	return true;
}

/* A set contains both the game and root filesystem. Prefer its exact
 * version over a retained installation when the runtime can mount it. */
bool ResolveRomSet(const AssetPathSettings& settings, const fs::path& image,
	fs::path* archive, std::string* gameId, std::string* error)
{
	const auto* info = settings.profileInfo;
	if (!info || !HasValue(info->profile_id_utf8) ||
	    std::strcmp(info->profile_id_utf8, settings.profileId) != 0 ||
	    !(settings.gameFormats & KIKI_GAME_FORMAT_ROM_SET) ||
	    !HasValue(info->game_dir_name_utf8) || !HasValue(info->game_version_utf8))
		return true;
	const auto root = image.parent_path();
	if (info->platform == KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF &&
	    kiki::spike2::lower(PathToUtf8(root.extension())) == ".zip" &&
	    kiki::game_library::isRomSetFile(root)) {
		*archive = root;
		*gameId = info->game_dir_name_utf8;
		return true;
	}
	// Preserve existing set names. Every profile also has a public name
	// derived from its installation ID, including titles without a set stem.
	std::string set;
	fs::path named;
	if (kiki::game_library::romSetNameForGame(
	        info->game_dir_name_utf8, info->game_version_utf8, &set))
		named = image.parent_path() / PathFromUtf8((set + ".zip").c_str());
	fs::path canonical = image;
	canonical += ".zip";
	for (const auto& candidate : {named, canonical}) {
		if (candidate.empty())
			continue;
		std::error_code ec;
		const auto status = fs::symlink_status(candidate, ec);
		if (status.type() == fs::file_type::not_found &&
		    (!ec || ec == std::errc::no_such_file_or_directory))
			continue;
		if (ec || !kiki::game_library::isRomSetFile(candidate)) {
			if (error) *error = "Kiki cannot read the selected ROM set: " + PathToUtf8(candidate);
			return false;
		}
		*archive = candidate;
		*gameId = info->game_dir_name_utf8;
		break;
	}
	return true;
}

bool ResolveKikiAssetPathsUnchecked(
	const fs::path& tableDirectory,
	const AssetPathSettings& settings,
	AssetPaths* paths,
	std::string* error)
{
	std::string installationId;
	if (!kiki::game_library::installationIdFromProfileId(
	        settings.profileId, &installationId, error))
		return false;

	const fs::path kikiBase = tableDirectory.empty()
		? fs::path()
		: tableDirectory / "kiki";
	const fs::path defaultImagesRoot = kikiBase.empty()
		? fs::path()
		: kikiBase / "images";
	const fs::path defaultStatesRoot = kikiBase.empty()
		? fs::path()
		: kikiBase / "states";
	const fs::path imagesRoot = ResolvePath(
		tableDirectory, settings.imagesRoot, defaultImagesRoot);
	const fs::path statesRoot = ResolvePath(
		tableDirectory, settings.statesRoot, defaultStatesRoot);
	kiki::game_library::InstallationPaths libraryPaths;
	if (!imagesRoot.empty() && !statesRoot.empty() &&
	    !kiki::game_library::resolveInstallationPaths(
	        imagesRoot, statesRoot, settings.profileId, &libraryPaths, error))
		return false;
	const fs::path legacyRoot = kikiBase.empty()
		? fs::path()
		: kikiBase / "root";
	std::error_code layoutError;
	bool legacyPresent = false;
	if (!legacyRoot.empty()) {
		const fs::file_status legacyStatus = fs::status(legacyRoot, layoutError);
		if (!layoutError)
			legacyPresent = fs::is_directory(legacyStatus);
	}
	if (layoutError &&
	    layoutError != std::errc::no_such_file_or_directory) {
		if (error)
			*error = "Kiki could not inspect the legacy table installation";
		return false;
	}
	const bool libraryRequested = HasValue(settings.imagesRoot) ||
		HasValue(settings.statesRoot);
	const bool useLibrary = libraryRequested || !legacyPresent;
	fs::path romSet;
	std::string discoveredGameId;
	if (useLibrary && !HasValue(settings.sysroot) && !HasValue(settings.game) &&
	    !libraryPaths.image.empty()) {
		if (!ResolveRomSet(settings, libraryPaths.image, &romSet, &discoveredGameId, error))
			return false;
		if (romSet.empty() && !ResolveImageAlias(settings, imagesRoot, &libraryPaths.image, error))
			return false;
		if (romSet.empty() && (settings.gameFormats & KIKI_GAME_FORMAT_ROM_SET) &&
		    settings.profileInfo && settings.profileInfo->platform == KIKI_RUNTIME_PLATFORM_SPIKE2_ARMHF &&
		    !fs::exists(libraryPaths.image)) {
			const auto selected = FindSpike2Set(tableDirectory, settings.imagesRoot, {}, settings.profileId);
			if (!selected.empty()) {
				romSet = PathFromUtf8(selected.c_str());
				discoveredGameId = settings.profileInfo->game_dir_name_utf8;
			}
		}
	}
	const fs::path defaultSysroot = !romSet.empty()
		? romSet
		: useLibrary ? libraryPaths.image : legacyRoot;
	const fs::path defaultState = useLibrary
		? libraryPaths.state
		: (kikiBase.empty() ? fs::path() : kikiBase / "state");
	fs::path sysroot = ResolvePath(
		tableDirectory, settings.sysroot, defaultSysroot);
	const fs::path state = ResolvePath(
		tableDirectory, settings.state, defaultState);
	fs::path game = ResolvePath(tableDirectory, settings.game, romSet);
	if (!HasValue(settings.sysroot) && HasValue(settings.game) && kiki::game_library::isRomSetFile(game))
		sysroot = game;
	if (game.empty() && kiki::game_library::isRomSetFile(sysroot))
		game = sysroot;
	if (game.empty() && !sysroot.empty() &&
	    !DiscoverGame(sysroot, &game, &discoveredGameId, error))
		return false;

	if (game.empty() || sysroot.empty() || state.empty()) {
		if (error)
			*error = "Kiki assets not found: configure explicit paths, place an "
				"installation in kiki/images/<profile-version>, or use the legacy "
				"kiki/root and kiki/state layout";
		return false;
	}
	std::error_code validationError;
	const bool sysrootPresent = (game == sysroot && !romSet.empty()) ||
		kiki::game_library::isRomSetFile(sysroot) ||
		(fs::is_directory(sysroot, validationError) && !validationError);
	validationError.clear();
	if (!sysrootPresent ||
	    !fs::is_regular_file(game, validationError) || validationError) {
		if (error)
			*error = "Kiki game or matching image path does not exist";
		return false;
	}

	paths->game = PathToUtf8(game);
	paths->sysroot = PathToUtf8(sysroot);
	paths->state = PathToUtf8(state);
	paths->discoveredGameId = discoveredGameId;
	paths->installationId = installationId;
	return true;
}

} // namespace

fs::path PathFromUtf8(const char* value)
{
	if (!IsValidUtf8(value))
		throw std::invalid_argument("path is not valid UTF-8");
	if (!value)
		return fs::path();
	std::u8string utf8;
	utf8.reserve(std::strlen(value));
	for (const unsigned char* byte =
	         reinterpret_cast<const unsigned char*>(value);
	     *byte; byte++)
		utf8.push_back(static_cast<char8_t>(*byte));
	return fs::path(utf8);
}

std::string FindSpike2Set(const fs::path& tableDirectory, const char* imagesRoot,
	const std::string& gameName, const std::string& profile)
{
	using namespace kiki::spike2;
	if (!HasValue(imagesRoot) && tableDirectory.empty()) return {};
	const auto root = ResolvePath(tableDirectory, imagesRoot, tableDirectory / "kiki" / "images");
	std::error_code ec;
	if (lower(PathToUtf8(root.extension())) == ".zip" && fs::is_regular_file(root, ec))
		return PathToUtf8(root);
	const auto wanted = baseName(gameName);
	const auto slash = profile.find('/');
	auto title = lower(profile.substr(0, slash));
	auto version = slash == std::string::npos ? 0 : versionNumber(profile.substr(slash + 1));
	SetName requested;
	if (title.empty() && parseRomName(wanted, &requested)) {
		title = requested.profileGame;
		version = versionNumber(requested.version);
	}
	fs::path best;
	unsigned distance = ~0u;
	bool ambiguous = false;
	for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
		const auto& file = it->path();
		if (lower(PathToUtf8(file.extension())) != ".zip" || !it->is_regular_file(ec)) continue;
		const auto stem = lower(PathToUtf8(file.stem()));
		if (!wanted.empty() && stem == wanted) return PathToUtf8(file);
		SetName parsed;
		const bool named = parseRomName(stem, &parsed);
		if (!title.empty() && named && title != parsed.profileGame && title != parsed.gameDirectory)
			continue;
		// Without a title, do not choose between several unrelated games.
		const auto candidate = named && !title.empty() ? versionNumber(parsed.version) : 0;
		const auto diff = candidate ? (version > candidate ? version - candidate : candidate - version) : ~0u;
		if (best.empty() || diff < distance) {
			best = file;
			distance = diff;
			ambiguous = false;
		} else if (diff == distance) {
			ambiguous = true;
		}
	}
	return ambiguous ? std::string{} : PathToUtf8(best);
}

bool ResolveKikiAssetPaths(
	const fs::path& tableDirectory,
	const AssetPathSettings& settings,
	AssetPaths* paths,
	std::string* error)
{
	if (!paths)
		return false;
	if (!IsValidUtf8(settings.game) || !IsValidUtf8(settings.sysroot) ||
	    !IsValidUtf8(settings.state) || !IsValidUtf8(settings.imagesRoot) ||
	    !IsValidUtf8(settings.statesRoot) ||
	    !IsValidUtf8(settings.profileId)) {
		if (error)
			*error = "Kiki setup values must be valid UTF-8";
		return false;
	}
	try {
		return ResolveKikiAssetPathsUnchecked(
			tableDirectory, settings, paths, error);
	} catch (const std::exception&) {
		if (error)
			*error = "Kiki setup contains a path the host cannot represent";
		return false;
	}
}

bool ResolveNodeLcdBankPath(const fs::path& tableDirectory,
	const char* setting, std::string* path, std::string* error)
{
	if (!path) return false;
	path->clear();
	if (!setting || !setting[0]) return true;
	try {
		fs::path selected = PathFromUtf8(setting);
		if (selected.is_relative()) {
			if (tableDirectory.empty())
				throw std::runtime_error("active table directory is unavailable");
			selected = tableDirectory / selected;
		}
		selected = fs::absolute(selected).lexically_normal();
		if (!fs::is_directory(selected))
			throw std::runtime_error("directory does not exist");
		*path = PathToUtf8(selected);
		return true;
	} catch (const std::exception& e) {
		if (error) *error = std::string("NodeLcdBankPath: ") + e.what();
		return false;
	}
}

std::string ResolveControllerGameId(
	const std::string& installationId,
	const std::string& controllerGameName,
	const std::string& controllerProfileId)
{
	if (!installationId.empty())
		return installationId;
	if (!controllerGameName.empty())
		return controllerGameName;
	std::string derived;
	if (kiki::game_library::installationIdFromProfileId(
	        controllerProfileId.c_str(), &derived, nullptr))
		return derived;
	return "kiki";
}

} // namespace Kiki
