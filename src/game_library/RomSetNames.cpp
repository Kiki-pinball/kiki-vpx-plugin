#include "game_library/RomSetNames.h"

#include "KikiHost.h"

namespace kiki::game_library {

std::string romSetProfile(const std::filesystem::path &file)
{
    const auto bytes = file.u8string();
    const auto profile = Kiki::ResolvedProfile::ForRom({bytes.begin(), bytes.end()}, {});
    return profile ? profile->get().profile_id : std::string{};
}

}  // namespace kiki::game_library
