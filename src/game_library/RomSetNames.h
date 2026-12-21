#pragma once

#include <string>

namespace kiki::game_library {

/* The ROM-set name follows the PinMAME naming convention for a
 * single-file install (<set>.zip): the title's stem, the version digits and
 * the model suffix (h for LE and single-program titles, none for Pro, e for a
 * Home Edition). gameDirName is the game folder (deadpool_le) and version is
 * Stern's M.mm.p (1.16.0), so DEADPOOL_LE/1.16.0 is dpool_116h. Versions
 * without a published set follow the same rule. Returns false for a folder
 * without a registered stem or a malformed version. */
bool romSetNameForGame(const std::string &gameDirName,
                       const std::string &version,
                       std::string *setName);

}  // namespace kiki::game_library
