#include "game_library/RomSetNames.h"

#include <cstddef>

#include <kiki/kiki_game_formats.h>

namespace kiki::game_library {

bool romSetNameForGame(const std::string &gameDirName,
                       const std::string &version,
                       std::string *setName)
{
    return kiki::spike2::setNameForGame(gameDirName, version, setName);
}

}  // namespace kiki::game_library
