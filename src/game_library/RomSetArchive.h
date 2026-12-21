#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::game_library {

/* One member of a stored SPIKE ROM set. */
struct RomSetMember {
    enum class Kind { Directory, File, Symlink };
    std::string path;  // '/'-separated, without a trailing slash
    Kind kind = Kind::File;
    std::uint32_t permissions = 0;  // Unix permission bits; 0 when unrecorded
    std::uint64_t size = 0;
    std::uint32_t crc32 = 0;
    std::uint64_t localHeaderOffset = 0;
};

/* True when path is a regular file that starts with a ZIP local header, the
 * way the runtime recognises a ROM set: by content, never by name. */
bool isRomSetFile(const std::filesystem::path &path);

/* Read-only view of a self-contained SPIKE ROM set (src/README.md, "SPIKE 2 and 3
 * ROM-set archives"). Hosts use it to seed a set-installed game's writable
 * state from root/<namespace>; the runtime reads the set itself.
 *
 * The set is user-supplied. Accepted: stored (method 0), unencrypted members,
 * ZIP64 sizes and offsets, explicit or implied directories, and Unix modes
 * including symbolic links (the member data is the target). Refused:
 * compression, encryption, multi-disk archives, absolute, empty, dot or
 * backslash paths, duplicate paths and a path nested below a file or link.
 * Extracted file contents are checked against their CRC-32. */
class RomSetArchive {
public:
    bool open(const std::filesystem::path &path, std::string *error);

    const std::vector<RomSetMember> &members() const { return members_; }

    /* True when path is an explicit directory or contains any member. */
    bool hasDirectory(std::string_view path) const;

    /* Recreate everything below directory path at destination: directories,
     * files and symbolic links, with permissions where the platform keeps
     * them. destination may exist; nothing below it may. */
    bool extractDirectory(std::string_view path,
                          const std::filesystem::path &destination,
                          std::string *error) const;

private:
    std::filesystem::path path_;
    std::uint64_t centralDirectoryOffset_ = 0;
    std::vector<RomSetMember> members_;
};

}  // namespace kiki::game_library
