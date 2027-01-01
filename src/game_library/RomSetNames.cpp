#include "game_library/RomSetNames.h"

#include "KikiHost.h"
#include <kiki/kiki_rom_profiles.h>

namespace kiki::game_library {

std::string romSetProfile(const std::filesystem::path &file)
{
    // Identify the installation by its original machine. A player's runtime
    // override only changes which profile executes it.
    const spike2::RomAssociation association(file);
    if (!association.detected.empty()) return association.detected;
    const auto bytes = file.u8string();
    const auto profile = Kiki::ResolvedProfile::ForRom({bytes.begin(), bytes.end()}, {});
    return profile ? profile->get().profile_id : std::string{};
}

}  // namespace kiki::game_library
