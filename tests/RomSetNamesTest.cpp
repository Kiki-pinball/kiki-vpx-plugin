#include "game_library/RomSetNames.h"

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

struct PublishedSet {
    const char *gameDirName;
    const char *version;
    const char *setName;
};

/* Every Spike 2 set of the PinMAME ROM builder (pinmame-rom-builder dc30192). */
constexpr PublishedSet kPublishedSets[] = {
    {"aerosmith_le", "1.15.0", "aero_115h"},
    {"aerosmith_le", "1.16.0", "aero_116h"},
    {"aerosmith", "1.15.0", "aero_115"},
    {"aerosmith", "1.16.0", "aero_116"},
    {"deadpool_le", "1.16.0", "dpool_116h"},
    {"deadpool_pro", "1.16.0", "dpool_116"},
    {"dungeons_and_dragons_le", "1.01.0", "dnd_101h"},
    {"dungeons_and_dragons_le", "1.10.0", "dnd_110h"},
    {"dungeons_and_dragons_le", "1.11.0", "dnd_111h"},
    {"dungeons_and_dragons_pro", "1.11.0", "dnd_111"},
    {"james_bond_60th_le", "1.11.0", "jb60_111h"},
    {"james_bond_le", "1.06.0", "jb007_106h"},
    {"james_bond_pro", "1.06.0", "jb007_106"},
    {"king_kong_le", "0.97.0", "kkong_097h"},
    {"king_kong_le", "1.00.0", "kkong_100h"},
    {"king_kong_le", "1.01.0", "kkong_101h"},
    {"king_kong_pro", "1.01.0", "kkong_101"},
    {"jurassic_park_le", "1.16.0", "jpark_116h"},
    {"jurassic_park_pro", "1.16.0", "jpark_116"},
    {"jurassic_park_the_pin", "1.05.0", "jpark_105e"},
    {"star_wars_le", "1.31.0", "swars_131h"},
    {"star_wars_pro", "1.31.0", "swars_131"},
    {"star_wars_elg", "1.10.0", "swars_110e"},
    {"beatles", "1.28.0", "beatles_128h"},
    {"beatles", "1.29.0", "beatles_129h"},
    {"rush_le", "1.19.0", "rush_119h"},
    {"rush_pro", "1.19.0", "rush_119"},
    {"munsters_le", "1.28.0", "munsters_128h"},
    {"munsters_pro", "1.28.0", "munsters_128"},
    {"iron_maiden_le", "1.17.0", "iron_117h"},
    {"iron_maiden_le", "1.18.0", "iron_118h"},
    {"iron_maiden_pro", "1.18.0", "iron_118"},
    {"guardians_le", "1.15.0", "gotg_115h"},
    {"guardians", "1.15.0", "gotg_115"},
    {"stranger_things_le", "1.12.0", "stle_112h"},
    {"stranger_things_le", "1.13.0", "stle_113h"},
    {"stranger_things", "1.13.0", "stp_113"},
    {"foo_fighters_le", "1.04.0", "ff_104h"},
    {"foo_fighters_pro", "1.04.0", "ff_104"},
    {"foo_fighters_le", "1.05.0", "ff_105h"},
    {"foo_fighters_pro", "1.05.0", "ff_105"},
    {"turtles_le", "1.59.0", "tmnt_159h"},
    {"turtles_pro", "1.59.0", "tmnt_159"},
    {"godzilla_le", "1.14.0", "godzilla_114h"},
    {"godzilla_le", "1.15.0", "godzilla_115h"},
    {"godzilla_le", "1.16.0", "godzilla_116h"},
    {"godzilla_pro", "1.16.0", "godzilla_116"},
    {"metallica_spike", "1.04.0", "mtlr_104h"},
    {"metallica_spike", "1.05.0", "mtlr_105h"},
    {"batman", "1.13.0", "bm66_113h"},
    {"batman", "1.14.0", "bm66_114h"},
    {"avengers_infinity_le", "1.10.0", "aiq_110h"},
    {"avengers_infinity_le", "1.12.0", "aiq_112h"},
    {"avengers_infinity_pro", "1.12.0", "aiq_112"},
    {"john_wick_le", "1.02.0", "jw_102h"},
    {"john_wick_pro", "1.02.0", "jw_102"},
    {"sword_of_rage_le", "1.19.0", "bksor_119h"},
    {"sword_of_rage_pro", "1.19.0", "bksor_119"},
    {"elvira3", "1.13.0", "ehoh_113h"},
    {"jaws_le", "1.02.0", "jaws_102h"},
    {"jaws_pro", "1.02.0", "jaws_102"},
    {"led_zeppelin_le", "1.22.0", "lz_122h"},
    {"led_zeppelin_pro", "1.22.0", "lz_122"},
    {"mando_le", "1.45.0", "mando_145h"},
    {"mando_pro", "1.45.0", "mando_145"},
    {"uncanny_xmen_le", "0.98.0", "uxm_098h"},
    {"uncanny_xmen_pro", "0.98.0", "uxm_098"},
    {"venom_le", "1.07.0", "venom_107h"},
    {"venom_pro", "1.07.0", "venom_107"},
};

}  // namespace

int main()
{
    using kiki::game_library::romSetNameForGame;

    std::printf("published PinMAME sets\n");
    for (const PublishedSet &set : kPublishedSets) {
        std::string name;
        check(romSetNameForGame(set.gameDirName, set.version, &name) &&
                  name == set.setName,
              std::string(set.gameDirName) + " " + set.version + " -> " +
                  set.setName + " (got " + name + ")");
    }

    std::printf("versions without a published set follow the rule\n");
    std::string name;
    check(romSetNameForGame("munsters_le", "1.27.0", &name) &&
              name == "munsters_127h", "munsters_le 1.27.0 -> munsters_127h");
    check(romSetNameForGame("guardians_le", "1.14.0", &name) &&
              name == "gotg_114h", "guardians_le 1.14.0 -> gotg_114h");
    check(romSetNameForGame("deadpool_le", "1.16.2", &name) &&
              name == "dpool_1162h", "a nonzero patch is kept");
    check(romSetNameForGame("deadpool_le", "1.6.0", &name) &&
              name == "dpool_106h", "a one-digit minor is padded");

    for (const PublishedSet &set : kPublishedSets) {
        const std::string published = set.setName;
        const std::string suffix = published.substr(published.find_last_of("0123456789") + 1);
        const std::string stem = published.substr(0, published.rfind('_'));
        check(romSetNameForGame(set.gameDirName, "0.07.0", &name) &&
                  name == stem + "_007" + suffix, "keep leading zeroes and the edition suffix");
    }

    std::printf("refusals\n");
    check(!romSetNameForGame("unknown_title", "1.00.0", &name),
          "an unknown game folder has no set name");
    check(!romSetNameForGame("deadpool_le", "1.16", &name),
          "a two-part version is refused");
    check(!romSetNameForGame("deadpool_le", "1.16.0.1", &name),
          "a four-part version is refused");
    check(!romSetNameForGame("deadpool_le", "1.x6.0", &name),
          "a non-numeric version is refused");
    check(!romSetNameForGame("deadpool_le", "1.160.0", &name),
          "a three-digit minor is refused");
    check(!romSetNameForGame("deadpool_le", "1.16.0", nullptr),
          "a null output is refused");

    std::printf("%s (%d failure%s)\n", failures ? "FAIL" : "PASS", failures,
                failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
