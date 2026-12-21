#include "game_library/GameInstallation.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace {

namespace fs = std::filesystem;
using kiki::game_library::InstallationPaths;
using kiki::game_library::ExistingStatePolicy;
using kiki::game_library::StateLease;

int failures;

void check(bool condition, const char *description)
{
    std::printf("  [%s] %s\n", condition ? "PASS" : "FAIL", description);
    if (!condition)
        failures++;
}

std::string readFile(const fs::path &path)
{
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
}

std::string pathUtf8(const fs::path &path)
{
    const std::u8string encoded = path.generic_u8string();
    return std::string(encoded.begin(), encoded.end());
}

bool hasStagingDirectory(const fs::path &state)
{
    // Compare native names so non-ASCII states are not converted to narrow strings.
    fs::path prefixPath = state.filename();
    prefixPath += ".kiki-initializing-";
    const fs::path::string_type prefix = prefixPath.native();
    std::error_code iteratorError;
    fs::directory_iterator entry(state.parent_path(), iteratorError);
    const fs::directory_iterator end;
    while (!iteratorError && entry != end) {
        if (entry->path().filename().native().starts_with(prefix))
            return true;
        entry.increment(iteratorError);
    }
    return false;
}

}  // namespace

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path fixture = fs::temp_directory_path() /
        ("kiki-game-installation-" + std::to_string(nonce));
    const fs::path images = fixture / "images";
    const fs::path states = fixture / "states";
    std::error_code operationError;

    InstallationPaths paths;
    std::string error;
    check(kiki::game_library::resolveInstallationPaths(
              images, states, "GODZILLA_LE/1.15.0", &paths, &error) &&
              paths.id == "godzilla_le-1.15.0" &&
              paths.image == images / paths.id &&
              paths.state == states / paths.id,
          "exact profiles produce contained versioned installation paths");
    check(!kiki::game_library::resolveInstallationPaths(
              images, states, "GODZILLA_LE/../../escape", &paths, &error),
          "malformed profile ids cannot escape the library roots");

    InstallationPaths incomplete;
    check(kiki::game_library::resolveInstallationPaths(
              images, states, "GODZILLA_LE/1.16.0", &incomplete, &error),
          "a second installation resolves independently");
    fs::create_directories(incomplete.image / "data", operationError);
    fs::path similarlyNamedState = incomplete.state;
    similarlyNamedState += ".kiki-initializing";
    fs::create_directories(similarlyNamedState, operationError);
    std::ofstream(similarlyNamedState / "owned", std::ios::binary) << "keep";
    StateLease incompleteLease;
    check(incompleteLease.acquire(incomplete.state, &error) &&
              !kiki::game_library::initializeStateOnce(
                  incomplete, ExistingStatePolicy::RequireIdentity, &error) &&
              !fs::exists(incomplete.state) &&
              !hasStagingDirectory(incomplete.state) &&
              readFile(similarlyNamedState / "owned") == "keep",
          "failed initialization publishes no partial state");
    incompleteLease.release();

    check(kiki::game_library::resolveInstallationPaths(
              images, states, "GODZILLA_LE/1.15.0", &paths, &error),
          "valid installation paths remain available after rejected input");
    for (const char *relative : {"data", "connectivity", "tmp", "var/tmp"})
        fs::create_directories(paths.image / relative, operationError);
#if !defined(_WIN32)
    const fs::perms tmpPermissions = fs::perms::owner_all |
        fs::perms::group_all | fs::perms::others_all | fs::perms::sticky_bit;
    fs::permissions(paths.image / "tmp", tmpPermissions,
                    fs::perm_options::replace, operationError);
#endif
    std::ofstream(paths.image / "data" / "factory.dat", std::ios::binary)
        << "factory-default";
    // A factory EEPROM dump shipped inside the image (the runtime no longer
    // embeds one) must reach fresh state through the same data-namespace copy.
    fs::create_directories(
        paths.image / "data" / "nv" / "testgame" / "EEPROM", operationError);
    std::ofstream(paths.image / "data" / "nv" / "testgame" / "EEPROM" /
                      "eeprom_57.bin",
                  std::ios::binary)
        << "\x7f\x01\x7e factory eeprom bytes";

    StateLease firstLease;
    StateLease secondLease;
    StateLease invalidLease;
    check(!invalidLease.acquire({}, &error),
          "an empty state path cannot lease the working directory");
    check(firstLease.acquire(paths.state, &error),
          "the first writer acquires the installation state lease");
    check(!secondLease.acquire(paths.state, &error) &&
              error.find("already in use") != std::string::npos,
          "a second writer is rejected before state preparation");

    InstallationPaths overlapWithSideEffects = paths;
    overlapWithSideEffects.state = paths.image / "data" / "new-state";
    InstallationPaths normalized;
    fs::path overlapLock = overlapWithSideEffects.state;
    overlapLock += ".kiki.lock";
    check(!kiki::game_library::validateInstallationPaths(
              overlapWithSideEffects, &normalized, &error) &&
              !fs::exists(overlapWithSideEffects.state) &&
              !fs::exists(overlapLock),
          "overlap validation changes neither image nor state before leasing");

    const fs::path normalizedState =
        fs::weakly_canonical(fs::absolute(paths.state));
    fs::path staleStaging = paths.state;
    staleStaging += ".kiki-initializing-owned";
    fs::create_directories(staleStaging / "data", operationError);
    std::ofstream(staleStaging / ".kiki-staging-owner-v1", std::ios::binary)
        << "format=1\ninstallation_id=" << paths.id
        << "\ntarget_state=" << pathUtf8(normalizedState) << "\n";
    fs::path foreignStaging = paths.state;
    foreignStaging += ".kiki-initializing-foreign";
    fs::create_directories(foreignStaging, operationError);
    std::ofstream(foreignStaging / ".kiki-staging-owner-v1", std::ios::binary)
        << "not owned by this installation\n";
    check(kiki::game_library::initializeStateOnce(
              paths, ExistingStatePolicy::RequireIdentity, &error) &&
              readFile(paths.state / "data" / "factory.dat") ==
                  "factory-default" &&
              fs::is_directory(paths.state / "var" / "tmp") &&
              !fs::exists(staleStaging) && fs::exists(foreignStaging) &&
              !fs::exists(paths.state / ".kiki-staging-owner-v1"),
          "new state reclaims only verified interrupted initialization trees");
    check(readFile(paths.state / "data" / "nv" / "testgame" / "EEPROM" /
                   "eeprom_57.bin") == "\x7f\x01\x7e factory eeprom bytes",
          "an image-shipped factory EEPROM dump reaches fresh state intact");
#if !defined(_WIN32)
    check(fs::status(paths.state / "tmp").permissions() == tmpPermissions,
          "state initialization preserves directory permissions");
#endif

    fs::remove(paths.state / "data" / "factory.dat", operationError);
    check(kiki::game_library::initializeStateOnce(
              paths, ExistingStatePolicy::RequireIdentity, &error) &&
              !fs::exists(paths.state / "data" / "factory.dat"),
          "restart preserves guest deletions instead of reseeding them");

    InstallationPaths overlapping = paths;
    overlapping.state = overlapping.image;
    check(!kiki::game_library::initializeStateOnce(
              overlapping, ExistingStatePolicy::RequireIdentity, &error),
          "image and writable state paths cannot overlap");

    firstLease.release();
    check(secondLease.acquire(paths.state, &error),
          "the state lease is reusable after the owner releases it");
    secondLease.release();

    InstallationPaths mismatched = paths;
    mismatched.id = "godzilla_le-1.14.0";
    check(!kiki::game_library::initializeStateOnce(
              mismatched, ExistingStatePolicy::RequireIdentity, &error) &&
              error.find("different installation") != std::string::npos,
          "state identity prevents reuse with a different exact profile");

    InstallationPaths legacy = paths;
    legacy.state = fixture / "legacy-state";
    for (const char *relative : {"data", "connectivity", "tmp", "var/tmp"})
        fs::create_directories(legacy.state / relative, operationError);
    std::ofstream(legacy.state / "data" / "adjustments", std::ios::binary)
        << "preserve-me";
    StateLease legacyLease;
    check(legacyLease.acquire(legacy.state, &error),
          "complete legacy state can be leased for identity validation");
    check(!kiki::game_library::initializeStateOnce(
              legacy, ExistingStatePolicy::RequireIdentity, &error) &&
              error.find("explicit one-time adoption") != std::string::npos,
          "unmarked legacy state requires explicit adoption");
    check(kiki::game_library::initializeStateOnce(
              legacy, ExistingStatePolicy::AdoptUnmarked, &error) &&
              readFile(legacy.state / "data" / "adjustments") == "preserve-me",
          "complete legacy state is adopted without copying image defaults");
    legacyLease.release();

    InstallationPaths unicode = paths;
    const fs::path unicodeName(u8"state-\u03a9");
    unicode.state = fixture / unicodeName;
    StateLease unicodeLease;
    const bool unicodeLeased = unicodeLease.acquire(unicode.state, &error);
    const bool unicodeInitialized = unicodeLeased &&
        kiki::game_library::initializeStateOnce(
            unicode, ExistingStatePolicy::RequireIdentity, &error);
    if (!unicodeInitialized)
        std::printf("  non-ASCII state error: %s\n", error.c_str());
    bool exactName = false;
    for (const auto &entry : fs::directory_iterator(fixture, operationError))
        exactName = exactName || (entry.path().filename().native() ==
                                  unicodeName.native() &&
                                  entry.is_directory());
    check(unicodeInitialized && exactName &&
              readFile(unicode.state / "data" / "factory.dat") ==
                  "factory-default" &&
              readFile(unicode.state / "data" / "nv" / "testgame" / "EEPROM" /
                       "eeprom_57.bin") == "\x7f\x01\x7e factory eeprom bytes" &&
              fs::is_directory(unicode.state / "var" / "tmp") &&
              !fs::exists(unicode.state / ".kiki-staging-owner-v1") &&
              !hasStagingDirectory(unicode.state),
          "non-ASCII state names remain lossless during setup and leasing");
    fs::remove(unicode.state / "data" / "factory.dat", operationError);
    check(unicodeInitialized &&
              kiki::game_library::initializeStateOnce(
                  unicode, ExistingStatePolicy::RequireIdentity, &error) &&
              !fs::exists(unicode.state / "data" / "factory.dat"),
          "non-ASCII state is reused on restart instead of being republished");
    unicodeLease.release();

    fs::remove_all(fixture, operationError);
    std::printf("\n%s\n", failures == 0
                                ? "KIKI GAME INSTALLATION PASS"
                                : "KIKI GAME INSTALLATION FAIL");
    return failures == 0 ? 0 : 1;
}
