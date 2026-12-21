#include "game_library/RomSetNames.h"

#include <cstddef>

namespace kiki::game_library {
namespace {

struct TitleStem {
    const char *gameDirName;
    const char *stem;
    const char *modelSuffix;
};

/* PinMAME's Spike 2 naming (owner 2026-11-27): LE <stem>_<ver>h, Pro
 * <stem>_<ver>, Home Edition <stem>_<ver>e. Taken from the 69 sets of the
 * ROM builder; RomSetNamesTest reproduces every one of them. */
constexpr TitleStem kTitleStems[] = {
    {"aerosmith", "aero", ""},
    {"aerosmith_le", "aero", "h"},
    {"avengers_infinity_le", "aiq", "h"},
    {"avengers_infinity_pro", "aiq", ""},
    {"batman", "bm66", "h"},
    {"beatles", "beatles", "h"},
    {"deadpool_le", "dpool", "h"},
    {"deadpool_pro", "dpool", ""},
    {"dungeons_and_dragons_le", "dnd", "h"},
    {"dungeons_and_dragons_pro", "dnd", ""},
    {"elvira3", "ehoh", "h"},
    {"foo_fighters_le", "ff", "h"},
    {"foo_fighters_pro", "ff", ""},
    {"godzilla_le", "godzilla", "h"},
    {"godzilla_pro", "godzilla", ""},
    {"guardians", "gotg", ""},
    {"guardians_le", "gotg", "h"},
    {"iron_maiden_le", "iron", "h"},
    {"iron_maiden_pro", "iron", ""},
    {"james_bond_60th_le", "jb60", "h"},
    {"james_bond_le", "jb007", "h"},
    {"james_bond_pro", "jb007", ""},
    {"jaws_le", "jaws", "h"},
    {"jaws_pro", "jaws", ""},
    {"john_wick_le", "jw", "h"},
    {"john_wick_pro", "jw", ""},
    {"jurassic_park_le", "jpark", "h"},
    {"jurassic_park_pro", "jpark", ""},
    {"jurassic_park_the_pin", "jpark", "e"},
    {"king_kong_le", "kkong", "h"},
    {"king_kong_pro", "kkong", ""},
    {"led_zeppelin_le", "lz", "h"},
    {"led_zeppelin_pro", "lz", ""},
    {"mando_le", "mando", "h"},
    {"mando_pro", "mando", ""},
    {"metallica_spike", "mtlr", "h"},
    {"munsters_le", "munsters", "h"},
    {"munsters_pro", "munsters", ""},
    {"rush_le", "rush", "h"},
    {"rush_pro", "rush", ""},
    {"star_wars_elg", "swars", "e"},
    {"star_wars_le", "swars", "h"},
    {"star_wars_pro", "swars", ""},
    {"stranger_things", "stp", ""},
    {"stranger_things_le", "stle", "h"},
    {"sword_of_rage_le", "bksor", "h"},
    {"sword_of_rage_pro", "bksor", ""},
    {"turtles_le", "tmnt", "h"},
    {"turtles_pro", "tmnt", ""},
    {"uncanny_xmen_le", "uxm", "h"},
    {"uncanny_xmen_pro", "uxm", ""},
    {"venom_le", "venom", "h"},
    {"venom_pro", "venom", ""},
#ifdef KIKI_ROM_SET_CATALOG
#include KIKI_ROM_SET_CATALOG
#endif
};

bool allDigits(const std::string &text)
{
    if (text.empty())
        return false;
    for (const char c : text)
        if (c < '0' || c > '9')
            return false;
    return true;
}

/* M.mm.p becomes M, mm padded to two digits, and p only when it is not 0. */
bool versionDigits(const std::string &version, std::string *digits)
{
    const std::size_t first = version.find('.');
    const std::size_t second = first == std::string::npos
        ? std::string::npos : version.find('.', first + 1);
    if (second == std::string::npos ||
        version.find('.', second + 1) != std::string::npos)
        return false;
    const std::string major = version.substr(0, first);
    const std::string minor = version.substr(first + 1, second - first - 1);
    const std::string patch = version.substr(second + 1);
    if (!allDigits(major) || !allDigits(minor) || !allDigits(patch) ||
        minor.size() > 2)
        return false;
    *digits = major + (minor.size() == 1 ? "0" : "") + minor;
    if (patch.find_first_not_of('0') != std::string::npos)
        *digits += patch;
    return true;
}

}  // namespace

bool romSetNameForGame(const std::string &gameDirName,
                       const std::string &version,
                       std::string *setName)
{
    if (!setName)
        return false;
    std::string digits;
    if (!versionDigits(version, &digits))
        return false;
    for (const TitleStem &title : kTitleStems) {
        if (gameDirName == title.gameDirName) {
            *setName = std::string(title.stem) + "_" + digits + title.modelSuffix;
            return true;
        }
    }
    return false;
}

}  // namespace kiki::game_library
