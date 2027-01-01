#include "game_library/GameInstallation.h"
#include "game_library/RomSetNames.h"
#include "KikiHost.h"
#include <kiki/kiki_rom_profiles.h>
#include "game_library/RomSetArchive.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;
using kiki::game_library::ExistingStatePolicy;
using kiki::game_library::InstallationPaths;
using kiki::game_library::RomSetArchive;

int failures;

void check(bool condition, const char *description)
{
    std::printf("  [%s] %s\n", condition ? "PASS" : "FAIL", description);
    if (!condition)
        failures++;
}

constexpr std::uint32_t kDirectory = 0040755u;
constexpr std::uint32_t kFile = 0100644u;
constexpr std::uint32_t kLink = 0120777u;

struct Entry {
    std::string name;
    std::string data;
    std::uint32_t mode = kFile;
    std::uint16_t method = 0;
    std::uint16_t flags = 0;
    bool badCrc = false;
};

std::uint32_t crc32(const std::string &bytes)
{
    std::uint32_t crc = 0xffffffffu;
    for (unsigned char byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; bit++)
            crc = (crc & 1u) ? 0xedb88320u ^ (crc >> 1) : crc >> 1;
    }
    return crc ^ 0xffffffffu;
}

void put16(std::string *out, std::uint32_t value)
{
    out->push_back(static_cast<char>(value & 0xffu));
    out->push_back(static_cast<char>((value >> 8) & 0xffu));
}

void put32(std::string *out, std::uint32_t value)
{
    put16(out, value & 0xffffu);
    put16(out, value >> 16);
}

void put64(std::string *out, std::uint64_t value)
{
    put32(out, static_cast<std::uint32_t>(value));
    put32(out, static_cast<std::uint32_t>(value >> 32));
}

// A stored archive with Unix modes in the external
// attributes, links as members whose data is the target, optionally with
// ZIP64 records throughout.
std::string buildZip(const std::vector<Entry> &entries, bool zip64)
{
    std::string out;
    std::vector<std::uint64_t> offsets;
    for (const Entry &entry : entries) {
        offsets.push_back(out.size());
        const std::uint32_t crc = crc32(entry.data) ^ (entry.badCrc ? 1u : 0u);
        const std::uint32_t size = zip64 ? 0xffffffffu
                                         : static_cast<std::uint32_t>(entry.data.size());
        put32(&out, 0x04034b50u);
        put16(&out, zip64 ? 45 : 20);
        put16(&out, 0x0800u | entry.flags);
        put16(&out, entry.method);
        put16(&out, 0);
        put16(&out, 0x21);
        put32(&out, crc);
        put32(&out, size);
        put32(&out, size);
        put16(&out, static_cast<std::uint32_t>(entry.name.size()));
        put16(&out, zip64 ? 20 : 0);
        out += entry.name;
        if (zip64) {
            put16(&out, 1);
            put16(&out, 16);
            put64(&out, entry.data.size());
            put64(&out, entry.data.size());
        }
        out += entry.data;
    }
    const std::uint64_t directoryOffset = out.size();
    for (size_t index = 0; index < entries.size(); index++) {
        const Entry &entry = entries[index];
        const std::uint32_t crc = crc32(entry.data) ^ (entry.badCrc ? 1u : 0u);
        const std::uint32_t size = zip64 ? 0xffffffffu
                                         : static_cast<std::uint32_t>(entry.data.size());
        put32(&out, 0x02014b50u);
        put16(&out, (3u << 8) | (zip64 ? 45u : 20u));
        put16(&out, zip64 ? 45 : 20);
        put16(&out, 0x0800u | entry.flags);
        put16(&out, entry.method);
        put16(&out, 0);
        put16(&out, 0x21);
        put32(&out, crc);
        put32(&out, size);
        put32(&out, size);
        put16(&out, static_cast<std::uint32_t>(entry.name.size()));
        put16(&out, zip64 ? 28 : 0);
        put16(&out, 0);
        put16(&out, 0);
        put16(&out, 0);
        put32(&out, entry.mode << 16);
        put32(&out, zip64 ? 0xffffffffu : static_cast<std::uint32_t>(offsets[index]));
        out += entry.name;
        if (zip64) {
            put16(&out, 1);
            put16(&out, 24);
            put64(&out, entry.data.size());
            put64(&out, entry.data.size());
            put64(&out, offsets[index]);
        }
    }
    const std::uint64_t directoryBytes = out.size() - directoryOffset;
    if (zip64) {
        const std::uint64_t record = out.size();
        put32(&out, 0x06064b50u);
        put64(&out, 44);
        put16(&out, 45);
        put16(&out, 45);
        put32(&out, 0);
        put32(&out, 0);
        put64(&out, entries.size());
        put64(&out, entries.size());
        put64(&out, directoryBytes);
        put64(&out, directoryOffset);
        put32(&out, 0x07064b50u);
        put32(&out, 0);
        put64(&out, record);
        put32(&out, 1);
    }
    put32(&out, 0x06054b50u);
    put16(&out, 0);
    put16(&out, 0);
    put16(&out, zip64 ? 0xffffu : static_cast<std::uint32_t>(entries.size()));
    put16(&out, zip64 ? 0xffffu : static_cast<std::uint32_t>(entries.size()));
    put32(&out, zip64 ? 0xffffffffu : static_cast<std::uint32_t>(directoryBytes));
    put32(&out, zip64 ? 0xffffffffu : static_cast<std::uint32_t>(directoryOffset));
    put16(&out, 0);
    return out;
}

fs::path writeSet(const fs::path &folder, const std::string &name,
                  const std::vector<Entry> &entries, bool zip64 = false)
{
    const fs::path path = folder / name;
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    const std::string bytes = buildZip(entries, zip64);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return path;
}

std::string readFile(const fs::path &path)
{
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
}

// The game folder at the top, the complete root below root/, the boot image
// below boot/.
std::vector<Entry> selfContainedSet()
{
    return {
        {"game", "\x7f" "ELF game", 0100755u},
        {"assets/attract.mp4", "video"},
        {"root/", "", kDirectory},
        {"root/connectivity/", "", kDirectory},
        {"root/data/", "", 0040750u},
        {"root/data/nv/settings.bin", "factory settings"},
        {"root/data/empty/", "", kDirectory},
        {"root/lib/libc.so.6", "libc"},
        {"root/tmp/", "", 0041777u},
        {"root/var/tmp/", "", 0041777u},
        {"boot/zImage", "kernel"},
    };
}

bool openRefuses(const fs::path &folder, const std::string &name,
                 const std::vector<Entry> &entries, const std::string &reason)
{
    RomSetArchive archive;
    std::string error;
    return !archive.open(writeSet(folder, name, entries), &error) &&
           error.find(reason) != std::string::npos;
}

bool seedsSelfContainedSet(const fs::path &fixture, const std::string &name,
                           bool zip64)
{
    const fs::path set = writeSet(fixture, name + ".zip", selfContainedSet(), zip64);
    InstallationPaths paths{set, fixture / "states" / name, "deadpool_le-1.16.0"};
    std::string error;
    if (!kiki::game_library::initializeStateOnce(
            paths, ExistingStatePolicy::RequireIdentity, &error)) {
        std::printf("    %s\n", error.c_str());
        return false;
    }
    std::error_code ignored;
    return readFile(paths.state / "data" / "nv" / "settings.bin") == "factory settings" &&
           fs::is_directory(paths.state / "data" / "empty") &&
           fs::is_directory(paths.state / "connectivity") &&
           fs::is_directory(paths.state / "tmp") &&
           fs::is_directory(paths.state / "var" / "tmp") &&
           fs::exists(paths.state / ".kiki-state-v1") &&
           !fs::exists(paths.state / "lib", ignored) &&
           !fs::exists(paths.state / "game", ignored);
}

}  // namespace

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path fixture = fs::temp_directory_path() /
        ("kiki-rom-set-archive-" + std::to_string(nonce));
    std::error_code operationError;
    fs::create_directories(fixture, operationError);

    // Give the game a misleading prefix and a version between two profiles.
    // No index, hash, or published filename is needed to resolve this ZIP.
    constexpr std::size_t chunk = 512 * 1024;
    std::string game(240 + chunk + 64, '\0');
    game.replace(0, 6, "\x7f" "ELF\x01\x01");
    game[18] = 40;
    game[32] = 64;
    game[46] = 40;
    game[48] = 3;
    game[50] = 1;
    game[104 + 16] = static_cast<char>(200);
    game[104 + 20] = 16;
    game.replace(201, 7, ".rodata");
    game[144] = 1;
    game[144 + 16] = static_cast<char>(240);
    game[144 + 20] = 64;
    game[144 + 22] = 8;
    // A compiler-merged directory straddles the end of the first read.
    game.replace(240 + chunk - 13, 19, "prefix_king_kong_le");
    const auto mod = writeSet(fixture, "bm66_102h_music.zip", {{"game", game}});
    const auto resolve = [&] {
        const auto bytes = mod.u8string();
        const auto selected = Kiki::ResolvedProfile::ForRom({bytes.begin(), bytes.end()}, "");
        return selected ? std::string(selected->get().profile_id) : std::string{};
    };
    using kiki::spike2::RomAssociation;
    check(resolve() == "KING_KONG_LE/1.03.0" &&
          RomAssociation(mod).detected == "KING_KONG_LE/1.03.0",
          "use the embedded game and nearest revision, then remember the choice");
    check(RomAssociation(mod).choose("KING_KONG_LE/0.97.0") &&
          resolve() == "KING_KONG_LE/0.97.0" &&
          kiki::spike2::findRomSet(mod.parent_path(), {}, "KING_KONG_LE/1.03.0",
                                   kiki::game_library::romSetProfile) == mod,
          "an override changes execution but keeps the original installation");
    check(RomAssociation(mod).choose("MISSING/1.00.0") &&
          resolve() == "KING_KONG_LE/1.03.0", "ignore an unavailable override");
    check(RomAssociation(mod).choose("") && RomAssociation(mod).detected.empty() &&
          resolve() == "KING_KONG_LE/1.03.0", "automatic re-identifies the ZIP");
    const auto set = writeSet(fixture, "dpool_116h.zip", selfContainedSet());
    check(kiki::game_library::isRomSetFile(set),
          "a set is recognised by its leading ZIP local header");
    check(!kiki::game_library::isRomSetFile(fixture) &&
              !kiki::game_library::isRomSetFile(fixture / "missing.zip"),
          "a directory or missing path is not a set");
    {
        std::ofstream(fixture / "game") << "\x7f" "ELF";
        check(!kiki::game_library::isRomSetFile(fixture / "game"),
              "an executable is not a set");
    }

    RomSetArchive archive;
    std::string error;
    check(archive.open(set, &error) && archive.members().size() == 11,
          "a stored set with Unix modes indexes every member");
    check(archive.hasDirectory("root/data") && archive.hasDirectory("root/var/tmp") &&
              archive.hasDirectory("root/lib") && !archive.hasDirectory("root/dat") &&
              !archive.hasDirectory("root/lib/libc.so.6"),
          "explicit and implied directories are found, files and prefixes are not");

    check(seedsSelfContainedSet(fixture, "deadpool_le-1.16.0", false),
          "new state is seeded from the set's root/<namespace> members only");
    check(seedsSelfContainedSet(fixture, "deadpool_le-1.16.0-zip64", true),
          "ZIP64 sizes, offsets and end records are read");

    {
        InstallationPaths paths{set, fixture / "states" / "deadpool_le-1.16.0",
                                "deadpool_le-1.16.0"};
        fs::remove(paths.state / "data" / "nv" / "settings.bin", operationError);
        check(kiki::game_library::initializeStateOnce(
                  paths, ExistingStatePolicy::RequireIdentity, &error) &&
                  !fs::exists(paths.state / "data" / "nv" / "settings.bin"),
              "existing state seeded from a set is never reseeded");
    }

    {
        const fs::path builder = writeSet(fixture, "dpool_116h_pinmame.zip", {
            {"game", "\x7f" "ELF game", 0100755u},
            {"root/lib/ld-linux.so.3", "loader"},
            {"root/lib/libc.so.6", "libc"},
            {"root/usr/local/spike/VERSION.txt", "SPIKE v2.7.0"},
            {"boot/zImage", "kernel"},
        });
        const fs::path statesRoot = fixture / "builder-states";
        InstallationPaths paths{builder, statesRoot / "deadpool_le-1.16.0",
                                "deadpool_le-1.16.0"};
        check(kiki::game_library::initializeStateOnce(
                  paths, ExistingStatePolicy::RequireIdentity, &error) &&
                  fs::is_directory(paths.state / "data") &&
                  fs::is_directory(paths.state / "tmp") &&
                  fs::is_directory(paths.state / "connectivity") &&
                  fs::is_directory(paths.state / "var/tmp"),
              "compact SPIKE 2 sets create empty saves without system companions");
        std::ofstream(paths.state / "data/progress") << "keep";
        check(kiki::game_library::initializeStateOnce(
                  paths, ExistingStatePolicy::RequireIdentity, &error) &&
                  fs::file_size(paths.state / "data/progress") == 4,
              "reopening a compact set preserves progress");
    }

    {
        std::vector<Entry> corrupt = selfContainedSet();
        corrupt[5].badCrc = true;
        const fs::path corruptSet = writeSet(fixture, "corrupt.zip", corrupt);
        InstallationPaths paths{corruptSet, fixture / "corrupt-states" / "deadpool_le-1.16.0",
                                "deadpool_le-1.16.0"};
        check(!kiki::game_library::initializeStateOnce(
                  paths, ExistingStatePolicy::RequireIdentity, &error) &&
                  error.find("is corrupt") != std::string::npos &&
                  !fs::exists(paths.state),
              "a corrupt member fails seeding without publishing state");
    }

    const fs::path probe = fixture / "link-probe";
    for (const char *unsafe : {"C:/escape", "nested/C:/escape", "save:stream"}) {
        auto entries = selfContainedSet();
        entries.push_back({std::string("root/data/") + unsafe, "bad"});
        RomSetArchive bad;
        const fs::path destination = fixture / "unsafe-state";
        check(bad.open(writeSet(fixture, "unsafe-seed.zip", entries), &error) &&
                  !bad.extractDirectory("root/data", destination, &error) &&
                  !fs::exists(destination),
              "drive and stream paths are rejected before seeding creates anything");
    }
    fs::create_symlink("target", probe, operationError);
    const bool linksSupported = !operationError;
    {
        std::vector<Entry> linked = selfContainedSet();
        linked.push_back({"root/data/current", "nv/settings.bin", kLink});
        const fs::path linkedSet = writeSet(fixture, "linked.zip", linked);
        InstallationPaths paths{linkedSet, fixture / "linked-states" / "deadpool_le-1.16.0",
                                "deadpool_le-1.16.0"};
        const bool seeded = kiki::game_library::initializeStateOnce(
            paths, ExistingStatePolicy::RequireIdentity, &error);
        if (linksSupported) {
            check(seeded && fs::is_symlink(fs::symlink_status(paths.state / "data" / "current")) &&
                      fs::read_symlink(paths.state / "data" / "current") ==
                          fs::path("nv") / "settings.bin",
                  "a link member is seeded as a link to its stored target");
        } else {
            check(!seeded && error.find("link") != std::string::npos &&
                      !fs::exists(paths.state),
                  "without link support seeding fails closed (host cannot create links)");
        }
    }

    check(openRefuses(fixture, "deflated.zip", {{"root/data/x", "abc", kFile, 8}},
                      "compressed member"),
          "a compressed member is refused");
    check(openRefuses(fixture, "encrypted.zip", {{"root/data/x", "abc", kFile, 0, 1}},
                      "encrypted member"),
          "an encrypted member is refused");
    check(openRefuses(fixture, "parent.zip", {{"root/../escape", "x"}}, "unsafe member path") &&
              openRefuses(fixture, "absolute.zip", {{"/root/data/x", "x"}}, "unsafe member path") &&
              openRefuses(fixture, "backslash.zip", {{"root\\data\\x", "x"}}, "unsafe member path") &&
              openRefuses(fixture, "dot.zip", {{"root/./data/x", "x"}}, "unsafe member path") &&
              openRefuses(fixture, "empty.zip", {{"root//data", "x"}}, "unsafe member path"),
          "absolute, dot, empty and backslash paths are refused");
    check(openRefuses(fixture, "duplicate.zip",
                      {{"root/data/x", "a"}, {"root/data/x", "b"}}, "duplicate member"),
          "a duplicate member is refused");
    check(openRefuses(fixture, "through-link.zip",
                      {{"root/data/l", "/etc", kLink}, {"root/data/l/passwd", "x"}},
                      "below a file or link") &&
              openRefuses(fixture, "through-file.zip",
                          {{"root/data/f", "x"}, {"root/data/f/g", "y"}},
                          "below a file or link"),
          "a member below a link or file is refused");
    check(openRefuses(fixture, "device.zip", {{"root/dev/null", "", 0020666u}},
                      "unsupported member type"),
          "a device node is refused");
    {
        std::ofstream(fixture / "truncated.zip", std::ios::binary) << "PK\x03\x04short";
        check(!archive.open(fixture / "truncated.zip", &error) &&
                  error.find("is not a ZIP archive") != std::string::npos,
              "a file without a central directory is refused");
    }

    fs::remove_all(fixture, operationError);
    if (failures) {
        std::printf("rom_set_archive: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("rom_set_archive: all checks passed\n");
    return 0;
}
