#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace kiki::game_library {

struct InstallationPaths {
    std::filesystem::path image;
    std::filesystem::path state;
    std::string id;
};

/* Derive a contained host directory name from an exact canonical profile id.
 * GODZILLA_LE/1.15.0 becomes godzilla_le-1.15.0. */
bool installationIdFromProfileId(const char *profileId,
                                 std::string *installationId,
                                 std::string *error);

/* Build the shared versioned image/state paths without touching the filesystem. */
bool resolveInstallationPaths(const std::filesystem::path &imagesRoot,
                              const std::filesystem::path &statesRoot,
                              const char *profileId,
                              InstallationPaths *paths,
                              std::string *error);

/* Normalize an installation and reject image/state overlap without changing
 * either path. Hosts must call this before acquiring a state lease. */
bool validateInstallationPaths(const InstallationPaths &paths,
                               InstallationPaths *normalized,
                               std::string *error);

class StateLease {
public:
    StateLease() = default;
    ~StateLease();

    StateLease(const StateLease &) = delete;
    StateLease &operator=(const StateLease &) = delete;
    StateLease(StateLease &&other) noexcept;
    StateLease &operator=(StateLease &&other) noexcept;

    bool acquire(const std::filesystem::path &statePath, std::string *error);
    void release();
    bool held() const { return nativeHandle_ != -1; }

private:
    std::intptr_t nativeHandle_ = -1;
};

enum class ExistingStatePolicy {
    RequireIdentity,
    AdoptUnmarked,
};

/* Seed a new state atomically from the image's mutable namespaces: the
 * directories of an extracted Stern root, or the root/<namespace> members of
 * a self-contained SPIKE 2 or 3 ROM set (RomSetArchive.h). Existing
 * complete state is never reseeded, so guest deletions remain deleted. The
 * caller must hold StateLease for the entire preparation and runtime lifetime.
 * Unmarked existing state is rejected unless the host has obtained explicit
 * user consent and selects AdoptUnmarked. */
bool initializeStateOnce(const InstallationPaths &paths,
                         ExistingStatePolicy existingStatePolicy,
                         std::string *error);

}  // namespace kiki::game_library
