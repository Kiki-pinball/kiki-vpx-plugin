#include "game_library/GameInstallation.h"

#include "game_library/RomSetArchive.h"

#include <algorithm>
#include <exception>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace kiki::game_library {
namespace {

namespace fs = std::filesystem;

constexpr const char *kStateMarker = ".kiki-state-v1";
constexpr const char *kMutableNamespaces[] = {
    "data", "connectivity", "tmp", "var/tmp",
};

bool isProfileGameCharacter(char value)
{
    return (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') || value == '_';
}

bool isProfileVersionCharacter(char value)
{
    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z') ||
           (value >= '0' && value <= '9') ||
           value == '.' || value == '_' || value == '-';
}

std::string markerContents(const std::string &installationId)
{
    return "format=1\ninstallation_id=" + installationId + "\n";
}

bool pathExists(const fs::path &path, bool *exists, std::string *error)
{
    std::error_code statusError;
    const fs::file_status status = fs::symlink_status(path, statusError);
    if (statusError && statusError != std::errc::no_such_file_or_directory) {
        if (error)
            *error = "Kiki could not inspect the writable state path";
        return false;
    }
    *exists = !statusError && fs::exists(status);
    return true;
}

bool validateMutableNamespaces(const fs::path &root, std::string *error)
{
    for (const char *relative : kMutableNamespaces) {
        std::error_code statusError;
        const fs::file_status status =
            fs::symlink_status(root / relative, statusError);
        if (statusError || !fs::is_directory(status)) {
            if (error)
                *error = std::string("Kiki state is missing mutable namespace /") +
                         relative;
            return false;
        }
    }
    return true;
}

bool copyTree(const fs::path &source, const fs::path &destination,
              std::string *error)
{
    std::error_code operationError;
    fs::create_directories(destination, operationError);
    if (operationError) {
        if (error)
            *error = "Kiki could not create the temporary state tree";
        return false;
    }
    const fs::file_status sourceStatus = fs::status(source, operationError);
    if (!operationError) {
        fs::permissions(destination, sourceStatus.permissions(),
                        fs::perm_options::replace, operationError);
    }
    if (operationError) {
        if (error)
            *error = "Kiki could not preserve state directory permissions";
        return false;
    }

    fs::directory_iterator entry(source, operationError);
    const fs::directory_iterator end;
    while (!operationError && entry != end) {
        const fs::path target = destination / entry->path().filename();
        std::error_code statusError;
        const fs::file_status status = entry->symlink_status(statusError);
        if (statusError) {
            operationError = statusError;
            break;
        }
        if (fs::is_directory(status)) {
            if (!copyTree(entry->path(), target, error))
                return false;
        } else if (fs::is_symlink(status)) {
            fs::copy_symlink(entry->path(), target, operationError);
        } else if (fs::is_regular_file(status)) {
            fs::copy_file(entry->path(), target, operationError);
        } else {
            if (error)
                *error = "Kiki image state contains an unsupported filesystem object";
            return false;
        }
        if (operationError)
            break;
        entry.increment(operationError);
    }
    if (operationError) {
        if (error && error->empty())
            *error = "Kiki could not copy image state";
        return false;
    }
    return true;
}

bool writeMarker(const fs::path &state, const std::string &installationId,
                 std::string *error)
{
    const fs::path marker = state / kStateMarker;
    const fs::path temporary = state / ".kiki-state-v1.tmp";
    std::error_code removeError;
    fs::remove(temporary, removeError);

    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    output << markerContents(installationId);
    output.flush();
    if (!output) {
        output.close();
        fs::remove(temporary, removeError);
        if (error)
            *error = "Kiki could not write the state identity marker";
        return false;
    }
    output.close();

    std::error_code renameError;
    fs::rename(temporary, marker, renameError);
    if (renameError) {
        fs::remove(temporary, removeError);
        if (error)
            *error = "Kiki could not publish the state identity marker";
        return false;
    }
    return true;
}

bool validateExistingState(const InstallationPaths &paths,
                           ExistingStatePolicy existingStatePolicy,
                           std::string *error)
{
    if (!validateMutableNamespaces(paths.state, error))
        return false;

    const fs::path marker = paths.state / kStateMarker;
    bool markerExists = false;
    if (!pathExists(marker, &markerExists, error))
        return false;
    if (!markerExists) {
        if (existingStatePolicy != ExistingStatePolicy::AdoptUnmarked) {
            if (error)
                *error = "Kiki state has no installation identity; enable "
                         "explicit one-time adoption after verifying it";
            return false;
        }
        return writeMarker(paths.state, paths.id, error);
    }

    std::ifstream input(marker, std::ios::binary);
    const std::string contents((std::istreambuf_iterator<char>(input)),
                               std::istreambuf_iterator<char>());
    if (!input.is_open() || input.bad() ||
        contents != markerContents(paths.id)) {
        if (error)
            *error = "Kiki state belongs to a different installation";
        return false;
    }
    return true;
}

fs::path pathWithSuffix(const fs::path &path, const std::string &suffix)
{
    fs::path result = path;
    result += fs::path(suffix);
    return result;
}

std::string pathUtf8(const fs::path &path)
{
    const std::u8string encoded = path.generic_u8string();
    return std::string(encoded.begin(), encoded.end());
}

bool createUniqueStagingDirectory(const InstallationPaths &paths,
                                  fs::path *staging,
                                  std::string *error)
{
    std::random_device random;
    for (int attempt = 0; attempt < 16; attempt++) {
        const std::string suffix = ".kiki-initializing-" +
            std::to_string(random()) + "-" + std::to_string(random());
        const fs::path candidate = pathWithSuffix(paths.state, suffix);
        std::error_code createError;
        if (fs::create_directory(candidate, createError)) {
            *staging = candidate;
            return true;
        }
        if (createError != std::errc::file_exists) {
            if (error)
                *error = "Kiki could not create a temporary state directory";
            return false;
        }
    }
    if (error)
        *error = "Kiki could not allocate a unique temporary state directory";
    return false;
}

bool initializeNewState(const InstallationPaths &paths, std::string *error)
{
    const fs::path parent = paths.state.parent_path();
    if (parent.empty() || paths.state.filename().empty()) {
        if (error)
            *error = "Kiki state path must name a directory";
        return false;
    }
    // Compact SPIKE 2 sets have no writable defaults. Older archives
    // retain their seeds and are copied just like extracted installations.
    const bool romSet = isRomSetFile(paths.image);
    RomSetArchive archive;
    bool compact = false;
    if (romSet) {
        if (!archive.open(paths.image, error)) return false;
        const auto hasFile = [&](std::string_view name) {
            return std::any_of(archive.members().begin(), archive.members().end(), [&](const auto &m) {
                return m.path == name && m.kind == RomSetMember::Kind::File && m.size;
            });
        };
        compact = hasFile("boot/zImage") && hasFile("root/lib/ld-linux.so.3") &&
                  hasFile("game") && !archive.hasDirectory("root/data");
        if (!compact) {
            for (const char *relative : kMutableNamespaces) {
                if (archive.hasDirectory(std::string("root/") + relative)) continue;
                if (error) *error = "Kiki ROM set " + pathUtf8(paths.image.filename()) +
                    " is missing root/" + relative;
                return false;
            }
        }
    }
    std::error_code operationError;
    fs::create_directories(parent, operationError);
    if (operationError) {
        if (error)
            *error = "Kiki could not create the state parent directory";
        return false;
    }

    if (compact) {
        for (const auto *name : kMutableNamespaces) {
            fs::create_directories(paths.state / name, operationError);
            if (operationError) {
                if (error) *error = "Kiki could not initialize the save folder";
                return false;
            }
        }
        return writeMarker(paths.state, paths.id, error);
    }

    // Publish a copied save tree only after every seed has been written.
    fs::path staging;
    if (!createUniqueStagingDirectory(paths, &staging, error))
        return false;

    auto fail = [&]() {
        std::error_code cleanupError;
        fs::remove_all(staging, cleanupError);
        return false;
    };
    for (const char *relative : kMutableNamespaces) {
        if (romSet) {
            if (!archive.extractDirectory(std::string("root/") + relative,
                                          staging / relative, error))
                return fail();
            continue;
        }
        std::error_code sourceError;
        const fs::file_status sourceStatus =
            fs::symlink_status(paths.image / relative, sourceError);
        if (sourceError || !fs::is_directory(sourceStatus)) {
            if (error)
                *error = std::string("Kiki image is missing mutable namespace /") +
                         relative;
            return fail();
        }
        if (!copyTree(paths.image / relative, staging / relative, error))
            return fail();
    }
    if (!writeMarker(staging, paths.id, error))
        return fail();
    operationError.clear();
#if defined(_WIN32)
    // A recently written file can still be open briefly without delete sharing.
    // Never replace an existing state, including one created during the wait.
    for (int attempt = 0; ; ++attempt) {
        if (MoveFileExW(staging.c_str(), paths.state.c_str(), 0))
            break;
        const DWORD reason = GetLastError();
        if (attempt == 5 || (reason != ERROR_ACCESS_DENIED && reason != ERROR_SHARING_VIOLATION)) {
            operationError.assign(static_cast<int>(reason), std::system_category());
            break;
        }
        Sleep(10u << attempt);
    }
#else
    fs::rename(staging, paths.state, operationError);
#endif
    if (operationError) {
        // A concurrent first launch may already have published a complete save.
        std::error_code checkError;
        if (fs::is_directory(paths.state, checkError)) {
            fail();
            return validateExistingState(paths, ExistingStatePolicy::RequireIdentity, error);
        }
        if (error)
            *error = "Kiki could not atomically publish initialized state";
        return fail();
    }
    return true;
}

bool isPathWithin(const fs::path &path, const fs::path &parent)
{
    auto pathPart = path.begin();
    for (auto parentPart = parent.begin(); parentPart != parent.end();
         parentPart++, pathPart++) {
        if (pathPart == path.end())
            return false;
#if defined(_WIN32)
        if (CompareStringOrdinal(pathPart->c_str(), -1, parentPart->c_str(), -1,
                                 TRUE) != CSTR_EQUAL)
            return false;
#else
        if (*pathPart != *parentPart)
            return false;
#endif
    }
    return true;
}

}  // namespace

bool installationIdFromProfileId(const char *profileId,
                                 std::string *installationId,
                                 std::string *error)
{
    if (error)
        error->clear();
    if (installationId)
        installationId->clear();
    if (!profileId || !profileId[0] || !installationId) {
        if (error)
            *error = "Kiki ProfileId is required";
        return false;
    }
    const std::string profile(profileId);
    const size_t separator = profile.find('/');
    if (separator == std::string::npos || separator == 0 ||
        separator + 1 >= profile.size() ||
        profile.find('/', separator + 1) != std::string::npos ||
        profile[separator + 1] < '0' || profile[separator + 1] > '9') {
        if (error)
            *error = "Kiki ProfileId must use the exact GAME/VERSION form";
        return false;
    }
    for (size_t index = 0; index < separator; index++) {
        if (!isProfileGameCharacter(profile[index])) {
            if (error)
                *error = "Kiki ProfileId contains an invalid game identifier";
            return false;
        }
    }
    for (size_t index = separator + 1; index < profile.size(); index++) {
        if (!isProfileVersionCharacter(profile[index])) {
            if (error)
                *error = "Kiki ProfileId contains an invalid version";
            return false;
        }
    }
    installationId->reserve(profile.size());
    for (size_t index = 0; index < separator; index++) {
        const char value = profile[index];
        installationId->push_back(value >= 'A' && value <= 'Z'
                                      ? static_cast<char>(value + ('a' - 'A'))
                                      : value);
    }
    installationId->push_back('-');
    installationId->append(profile, separator + 1, std::string::npos);
    return true;
}

bool resolveInstallationPaths(const fs::path &imagesRoot,
                              const fs::path &statesRoot,
                              const char *profileId,
                              InstallationPaths *paths,
                              std::string *error)
{
    if (error)
        error->clear();
    if (paths)
        *paths = {};
    if (!paths || imagesRoot.empty() || statesRoot.empty()) {
        if (error)
            *error = "Kiki image and state library roots are required";
        return false;
    }
    std::string installationId;
    if (!installationIdFromProfileId(profileId, &installationId, error))
        return false;
    paths->image = imagesRoot / installationId;
    paths->state = statesRoot / installationId;
    paths->id = installationId;
    return true;
}

bool validateInstallationPaths(const InstallationPaths &paths,
                               InstallationPaths *normalized,
                               std::string *error)
{
    if (error)
        error->clear();
    if (normalized)
        *normalized = {};
    if (!normalized || paths.image.empty() || paths.state.empty() ||
        paths.id.empty()) {
        if (error)
            *error = "Kiki installation paths are incomplete";
        return false;
    }
    try {
        InstallationPaths candidate = paths;
        candidate.image = fs::weakly_canonical(fs::absolute(paths.image));
        candidate.state = fs::weakly_canonical(fs::absolute(paths.state));
        if (!fs::is_regular_file(candidate.image) &&
            (isPathWithin(candidate.state, candidate.image) ||
             isPathWithin(candidate.image, candidate.state))) {
            if (error)
                *error = "Kiki image and writable state paths must not overlap";
            return false;
        }
        *normalized = std::move(candidate);
        return true;
    } catch (const std::exception &) {
        if (error)
            *error = "Kiki could not represent the installation paths";
        return false;
    }
}

bool initializeStateOnce(const InstallationPaths &paths,
                         ExistingStatePolicy existingStatePolicy,
                         std::string *error)
{
    InstallationPaths normalized;
    if (!validateInstallationPaths(paths, &normalized, error))
        return false;
    try {
        bool stateExists = false;
        if (!pathExists(normalized.state, &stateExists, error))
            return false;
        if (stateExists)
            return validateExistingState(
                normalized, existingStatePolicy, error);
        return initializeNewState(normalized, error);
    } catch (const std::exception &) {
        if (error && error->empty())
            *error = "Kiki could not initialize writable state";
        return false;
    }
}

}  // namespace kiki::game_library
