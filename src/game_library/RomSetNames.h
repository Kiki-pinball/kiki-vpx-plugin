#pragma once

#include <filesystem>
#include <string>

namespace kiki::game_library {

// Get the cabinet for a ZIP that has no installation ID in its filename.
std::string romSetProfile(const std::filesystem::path &file);

}  // namespace kiki::game_library
