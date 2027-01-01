#include "KikiHost.h"
#include "game_library/GameInstallation.h"
#include <kiki/kiki_rom_profiles.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <set>

#include <cstdio>
#include <string>

namespace {

int failures;

void check(bool condition, const std::string &description)
{
    std::printf("  [%s] %s\n", condition ? "PASS" : "FAIL", description.c_str());
    if (!condition)
        failures++;
}

} // namespace

int main()
{
    using namespace kiki::spike2;
    namespace fs = std::filesystem;
    auto identity = Kiki::HostRecord<kiki_host_identity>();
    check(!kiki_host_get_identity(&identity), "runtime inventory");
    std::set<std::string> names;
    for (uint32_t i = 0; i < identity.profiles; ++i) {
        auto row = Kiki::HostRecord<kiki_host_profile>();
        auto inv = Kiki::HostRecord<kiki_host_inventory>();
        if (kiki_host_profile_at(i, &row) || kiki_host_get_inventory(i, &inv)) {
            check(false, "read machine");
            continue;
        }
        if (std::string_view(row.system_id) != "spike2") continue;
        std::string stem;
        SetName parsed;
        check(kiki::game_library::installationIdFromProfileId(row.profile_id, &stem, nullptr) &&
              names.insert(stem).second && parseRomName(stem, &parsed) &&
              parsed.gameDirectory == inv.directory && parsed.version == row.game_version &&
              parsed.profileGame == lower(row.game_id), row.profile_id);
        // The SDK menu must agree with the actual linked bindings, including
        // revisions kept only for their cabinet data. No ZIP is needed.
        const auto *machine = machineFor(inv.directory);
        const auto resolved = Kiki::ResolvedProfile::ForRom(stem, {});
        const bool runnable = resolved && std::string_view(resolved->get().profile_id) == row.profile_id;
        const bool offered = machine && std::find(machine->profiles.begin(), machine->profiles.end(),
            std::string_view(row.profile_id)) != machine->profiles.end();
        check(offered == runnable, std::string("profile menu ") + row.profile_id);
    }
    check(!names.empty(), "SPIKE 2 profiles were checked");
    const auto folder = fs::temp_directory_path() / ("kiki-profile-names-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directory(folder);
    const auto a = folder / u8"My edition [1] \u2605.zip", b = folder / "another.zip";
    std::ofstream(a) << "one";
    std::ofstream(b) << "two";
    const auto ini = folder / "kiki-profiles.ini";
    std::ofstream(ini) << "; custom configuration\n[other.zip]\noverride=UNLISTED/0.99.0\n";
    RomAssociation(a).remember("FIRST/1.00.0");
    RomAssociation(b).remember("SECOND/1.00.0");
    check(RomAssociation(a).choose("OTHER/1.05.0") &&
          RomAssociation(a).selected == "OTHER/1.05.0" &&
          RomAssociation(b).detected == "SECOND/1.00.0", "independent per-ZIP choices");
    unsigned inspected = 0;
    const auto match = findRomSet(folder, {}, "FIRST/1.00.0", [&](const fs::path &) {
        ++inspected;
        return std::string{};
    });
    check(match == a && !inspected, "use remembered installations without reopening the ZIPs");
    fs::last_write_time(a, fs::last_write_time(a) + std::chrono::seconds(10));
    check(RomAssociation(a).detected.empty() && RomAssociation(a).selected == "OTHER/1.05.0",
          "replacement invalidates a guess but retains a deliberate choice");
    check(RomAssociation(a).choose("") && RomAssociation(a).selected.empty() &&
          RomAssociation(b).detected == "SECOND/1.00.0", "reset only one entry");
    std::string comment;
    std::getline(std::ifstream(ini), comment);
    check(comment == "; custom configuration", "preserve unrelated configuration");
    fs::remove_all(folder);
    return failures ? 1 : 0;
}
