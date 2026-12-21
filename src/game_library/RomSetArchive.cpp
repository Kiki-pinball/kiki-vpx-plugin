#include "game_library/RomSetArchive.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>
#include <utility>

namespace kiki::game_library {
namespace {

namespace fs = std::filesystem;

constexpr std::uint32_t kLocalHeader = 0x04034b50u;
constexpr std::uint32_t kCentralHeader = 0x02014b50u;
constexpr std::uint32_t kEndOfCentralDirectory = 0x06054b50u;
constexpr std::uint32_t kZip64End = 0x06064b50u;
constexpr std::uint32_t kZip64Locator = 0x07064b50u;
constexpr std::uint16_t kZip64Extra = 0x0001u;
constexpr std::uint16_t kEncryptedFlags = 0x0041u;  // traditional and strong
constexpr std::uint16_t kUnixHost = 3u;
constexpr std::uint32_t kDosDirectory = 0x10u;
constexpr std::uint32_t kTypeMask = 0170000u;
constexpr std::uint32_t kDirectoryType = 0040000u;
constexpr std::uint32_t kRegularType = 0100000u;
constexpr std::uint32_t kSymlinkType = 0120000u;
constexpr std::uint32_t kPermissionMask = 07777u;
constexpr std::uint64_t kMaximumCentralDirectory = 256ull << 20;
constexpr std::uint64_t kMaximumLinkTarget = 4096u;
constexpr std::uint64_t kEndSearchBytes = 22u + 0xffffu;

std::uint16_t le16(const unsigned char *bytes)
{
    return static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8));
}

std::uint32_t le32(const unsigned char *bytes)
{
    return static_cast<std::uint32_t>(le16(bytes)) |
           (static_cast<std::uint32_t>(le16(bytes + 2)) << 16);
}

std::uint64_t le64(const unsigned char *bytes)
{
    return static_cast<std::uint64_t>(le32(bytes)) |
           (static_cast<std::uint64_t>(le32(bytes + 4)) << 32);
}

bool fail(std::string *error, std::string message)
{
    if (error)
        *error = std::move(message);
    return false;
}

std::string displayName(const fs::path &path)
{
    const std::u8string name = path.filename().u8string();
    return std::string(name.begin(), name.end());
}

fs::path utf8Path(std::string_view text)
{
    return fs::path(std::u8string(text.begin(), text.end()));
}

bool readAt(std::ifstream &input, std::uint64_t offset, void *output,
            std::uint64_t bytes)
{
    input.clear();
    input.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    input.read(static_cast<char *>(output), static_cast<std::streamsize>(bytes));
    return input && static_cast<std::uint64_t>(input.gcount()) == bytes;
}

std::uint32_t updateCrc32(std::uint32_t crc, const char *bytes, size_t count)
{
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> values{};
        for (std::uint32_t index = 0; index < 256; index++) {
            std::uint32_t value = index;
            for (int bit = 0; bit < 8; bit++)
                value = (value & 1u) ? 0xedb88320u ^ (value >> 1) : value >> 1;
            values[index] = value;
        }
        return values;
    }();
    for (size_t index = 0; index < count; index++)
        crc = table[(crc ^ static_cast<unsigned char>(bytes[index])) & 0xffu] ^
              (crc >> 8);
    return crc;
}

// Byte-exact relative paths, as on the Linux machine the set describes.
bool safeMemberPath(std::string_view path)
{
    if (path.empty() || path.front() == '/' ||
        path.find('\\') != std::string_view::npos ||
        path.find('\0') != std::string_view::npos)
        return false;
    size_t start = 0;
    for (;;) {
        const size_t end = path.find('/', start);
        const std::string_view part = path.substr(
            start, end == std::string_view::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..")
            return false;
        if (end == std::string_view::npos)
            return true;
        start = end + 1;
    }
}

// Archive paths are Linux paths. Only names being projected onto the host
// need host restrictions: a colon anywhere could become a drive or NTFS ADS.
bool safeSeedPath(std::string_view path)
{
    if (!safeMemberPath(path) || path.find(':') != std::string_view::npos)
        return false;
#if defined(_WIN32)
    size_t start = 0;
    while (start < path.size()) {
        size_t end = path.find('/', start);
        if (end == std::string_view::npos) end = path.size();
        std::string part(path.substr(start, end - start));
        if (part.back() == '.' || part.back() == ' ' ||
            part.find_first_of("<>\"|?*") != std::string::npos ||
            std::any_of(part.begin(), part.end(), [](unsigned char c) { return c < 32; }))
            return false;
        part.resize(part.find('.') == std::string::npos ? part.size() : part.find('.'));
        for (char &c : part) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (part == "CON" || part == "PRN" || part == "AUX" || part == "NUL" ||
            (part.size() == 4 && (part.starts_with("COM") || part.starts_with("LPT")) &&
             part[3] >= '1' && part[3] <= '9'))
            return false;
        start = end + 1;
    }
#endif
    return true;
}

// Where a member's bytes lie, checked against its local header and the
// central directory that follows every member.
bool memberData(std::ifstream &input, std::uint64_t centralDirectoryOffset,
                const RomSetMember &member, std::uint64_t *offset,
                std::string *error)
{
    unsigned char header[30];
    if (member.localHeaderOffset > centralDirectoryOffset ||
        centralDirectoryOffset - member.localHeaderOffset < sizeof(header) ||
        !readAt(input, member.localHeaderOffset, header, sizeof(header)) ||
        le32(header) != kLocalHeader || (le16(header + 6) & kEncryptedFlags) ||
        le16(header + 8) != 0)
        return fail(error, "Kiki ROM set member " + member.path +
                               " has no valid stored local header");
    const std::uint64_t data = member.localHeaderOffset + sizeof(header) +
                               le16(header + 26) + le16(header + 28);
    if (data > centralDirectoryOffset ||
        member.size > centralDirectoryOffset - data)
        return fail(error, "Kiki ROM set member " + member.path +
                               " lies outside the archive");
    *offset = data;
    return true;
}

bool extractFile(std::ifstream &input, std::uint64_t centralDirectoryOffset,
                 const RomSetMember &member, const fs::path &target,
                 std::string *error)
{
    std::uint64_t offset = 0;
    if (!memberData(input, centralDirectoryOffset, member, &offset, error))
        return false;
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (!output)
        return fail(error, "Kiki could not create seeded state file " + member.path);
    input.clear();
    input.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    std::vector<char> buffer(1u << 20);
    std::uint32_t crc = 0xffffffffu;
    for (std::uint64_t left = member.size; left;) {
        const size_t chunk = static_cast<size_t>(
            std::min<std::uint64_t>(left, buffer.size()));
        input.read(buffer.data(), static_cast<std::streamsize>(chunk));
        if (!input || static_cast<size_t>(input.gcount()) != chunk)
            return fail(error, "Kiki could not read ROM set member " + member.path);
        crc = updateCrc32(crc, buffer.data(), chunk);
        output.write(buffer.data(), static_cast<std::streamsize>(chunk));
        left -= chunk;
    }
    output.flush();
    if (!output)
        return fail(error, "Kiki could not write seeded state file " + member.path);
    if ((crc ^ 0xffffffffu) != member.crc32)
        return fail(error, "Kiki ROM set member " + member.path +
            " is corrupt (CRC mismatch). Existing saves are unchanged. Repair the ROM set from its matching Stern SD-card image and try again.");
    return true;
}

bool readLinkTarget(std::ifstream &input, std::uint64_t centralDirectoryOffset,
                    const RomSetMember &member, std::string *target,
                    std::string *error)
{
    std::uint64_t offset = 0;
    if (!memberData(input, centralDirectoryOffset, member, &offset, error))
        return false;
    std::string text(static_cast<size_t>(member.size), '\0');
    if (!readAt(input, offset, text.data(), member.size))
        return fail(error, "Kiki could not read ROM set link " + member.path);
    if (text.find('\0') != std::string::npos ||
        (updateCrc32(0xffffffffu, text.data(), text.size()) ^ 0xffffffffu) !=
            member.crc32)
        return fail(error, "Kiki ROM set link " + member.path +
            " is corrupt (CRC mismatch). Existing saves are unchanged. Repair the ROM set from its matching Stern SD-card image and try again.");
    *target = std::move(text);
    return true;
}

// Seeding only ever creates below its own fresh destination; a component
// that is a link (one created from the set) must never be written through.
bool ensureRealDirectory(const fs::path &path, std::string *error)
{
    std::error_code statusError;
    const fs::file_status status = fs::symlink_status(path, statusError);
    if (status.type() == fs::file_type::not_found) {
        std::error_code createError;
        if (!fs::create_directory(path, createError) || createError)
            return fail(error, "Kiki could not create a seeded state directory");
        return true;
    }
    if (statusError)
        return fail(error, "Kiki could not inspect a seeded state directory");
    if (fs::is_directory(status))
        return true;
    return fail(error, "Kiki ROM set state would be written through a file "
                       "or link: " + displayName(path));
}

}  // namespace

bool isRomSetFile(const fs::path &path)
{
    std::error_code statusError;
    if (!fs::is_regular_file(path, statusError))
        return false;
    std::ifstream input(path, std::ios::binary);
    unsigned char signature[4] = {};
    return readAt(input, 0, signature, sizeof(signature)) &&
           le32(signature) == kLocalHeader;
}

bool RomSetArchive::open(const fs::path &path, std::string *error)
{
    path_.clear();
    centralDirectoryOffset_ = 0;
    members_.clear();
    const std::string name = displayName(path);
    const auto refuse = [&](const std::string &reason) {
        return fail(error, "Kiki ROM set " + name + " " + reason);
    };

    std::error_code sizeError;
    const std::uint64_t fileSize = fs::file_size(path, sizeError);
    std::ifstream input(path, std::ios::binary);
    if (sizeError || !input)
        return refuse("cannot be read");
    const std::uint64_t tailBytes = std::min(fileSize, kEndSearchBytes);
    if (tailBytes < 22)
        return refuse("is not a ZIP archive");
    const std::uint64_t tailOffset = fileSize - tailBytes;
    std::vector<unsigned char> tail(static_cast<size_t>(tailBytes));
    if (!readAt(input, tailOffset, tail.data(), tailBytes))
        return refuse("cannot be read");
    size_t endAt = tail.size();
    for (size_t at = tail.size() - 22 + 1; at-- > 0;) {
        if (le32(&tail[at]) == kEndOfCentralDirectory &&
            at + 22 + le16(&tail[at + 20]) == tail.size()) {
            endAt = at;
            break;
        }
    }
    if (endAt == tail.size())
        return refuse("is not a ZIP archive");
    const unsigned char *end = &tail[endAt];
    if (le16(end + 4) != 0 || le16(end + 6) != 0 || le16(end + 8) != le16(end + 10))
        return refuse("spans several disks");
    std::uint64_t entries = le16(end + 10);
    std::uint64_t directoryBytes = le32(end + 12);
    std::uint64_t directoryOffset = le32(end + 16);
    std::uint64_t directoryLimit = tailOffset + endAt;
    if (entries == 0xffffu || directoryBytes == 0xffffffffu ||
        directoryOffset == 0xffffffffu) {
        unsigned char locator[20];
        unsigned char record[56];
        if (directoryLimit < sizeof(locator) ||
            !readAt(input, directoryLimit - sizeof(locator), locator, sizeof(locator)) ||
            le32(locator) != kZip64Locator)
            return refuse("has no valid ZIP64 end record");
        const std::uint64_t recordOffset = le64(locator + 8);
        if (le32(locator + 4) != 0 || le32(locator + 16) != 1)
            return refuse("spans several disks");
        if (recordOffset > directoryLimit - sizeof(locator) ||
            directoryLimit - sizeof(locator) - recordOffset < sizeof(record) ||
            !readAt(input, recordOffset, record, sizeof(record)) ||
            le32(record) != kZip64End)
            return refuse("has no valid ZIP64 end record");
        if (le32(record + 16) != 0 || le32(record + 20) != 0 ||
            le64(record + 24) != le64(record + 32))
            return refuse("spans several disks");
        entries = le64(record + 32);
        directoryBytes = le64(record + 40);
        directoryOffset = le64(record + 48);
        directoryLimit = recordOffset;
    }
    if (directoryOffset > directoryLimit ||
        directoryBytes > directoryLimit - directoryOffset ||
        directoryBytes > kMaximumCentralDirectory)
        return refuse("has an invalid central directory");
    std::vector<unsigned char> directory(static_cast<size_t>(directoryBytes));
    if (!directory.empty() &&
        !readAt(input, directoryOffset, directory.data(), directoryBytes))
        return refuse("cannot be read");

    std::vector<RomSetMember> members;
    std::set<std::string> seen;
    size_t at = 0;
    for (std::uint64_t index = 0; index < entries; index++) {
        if (directory.size() - at < 46 || le32(&directory[at]) != kCentralHeader)
            return refuse("has an invalid central directory");
        const unsigned char *header = &directory[at];
        const std::uint16_t madeBy = le16(header + 4);
        const std::uint16_t flags = le16(header + 8);
        const std::uint16_t method = le16(header + 10);
        std::uint64_t compressed = le32(header + 20);
        std::uint64_t size = le32(header + 24);
        const size_t nameBytes = le16(header + 28);
        const size_t extraBytes = le16(header + 30);
        const size_t commentBytes = le16(header + 32);
        std::uint32_t disk = le16(header + 34);
        const std::uint32_t external = le32(header + 38);
        std::uint64_t localOffset = le32(header + 42);
        if (directory.size() - at - 46 < nameBytes + extraBytes + commentBytes)
            return refuse("has an invalid central directory");
        std::string memberName(reinterpret_cast<const char *>(header + 46), nameBytes);
        const unsigned char *extra = header + 46 + nameBytes;
        for (size_t field = 0; field + 4 <= extraBytes;) {
            const std::uint16_t id = le16(extra + field);
            const size_t length = le16(extra + field + 2);
            if (extraBytes - field - 4 < length)
                return refuse("has an invalid central directory");
            if (id == kZip64Extra) {
                const unsigned char *value = extra + field + 4;
                size_t left = length;
                const auto take = [&](std::uint64_t *target) {
                    if (left < 8)
                        return false;
                    *target = le64(value);
                    value += 8;
                    left -= 8;
                    return true;
                };
                if ((size == 0xffffffffu && !take(&size)) ||
                    (compressed == 0xffffffffu && !take(&compressed)) ||
                    (localOffset == 0xffffffffu && !take(&localOffset)))
                    return refuse("has an invalid ZIP64 member record");
                if (disk == 0xffffu) {
                    if (left < 4)
                        return refuse("has an invalid ZIP64 member record");
                    disk = le32(value);
                }
            }
            field += 4 + length;
        }
        at += 46 + nameBytes + extraBytes + commentBytes;

        if (flags & kEncryptedFlags)
            return refuse("has an encrypted member " + memberName);
        if (method != 0 || compressed != size)
            return refuse("has a compressed member " + memberName +
                          "; Kiki reads only stored ROM sets");
        if (disk != 0)
            return refuse("spans several disks");
        const bool trailingSlash = !memberName.empty() && memberName.back() == '/';
        if (trailingSlash)
            memberName.pop_back();
        if (!safeMemberPath(memberName))
            return refuse("has an unsafe member path");

        RomSetMember member;
        const std::uint32_t mode = (madeBy >> 8) == kUnixHost ? external >> 16 : 0;
        switch (mode & kTypeMask) {
        case kDirectoryType:
            member.kind = RomSetMember::Kind::Directory;
            break;
        case kRegularType:
            member.kind = RomSetMember::Kind::File;
            break;
        case kSymlinkType:
            member.kind = RomSetMember::Kind::Symlink;
            break;
        case 0:
            member.kind = trailingSlash || (external & kDosDirectory)
                ? RomSetMember::Kind::Directory
                : RomSetMember::Kind::File;
            break;
        default:
            return refuse("has an unsupported member type " + memberName);
        }
        if ((trailingSlash && member.kind != RomSetMember::Kind::Directory) ||
            (member.kind == RomSetMember::Kind::Directory && size != 0) ||
            (member.kind == RomSetMember::Kind::Symlink &&
             (size == 0 || size > kMaximumLinkTarget)))
            return refuse("has an invalid member " + memberName);
        if (member.kind != RomSetMember::Kind::Directory &&
            (localOffset > directoryOffset || size > directoryOffset - localOffset))
            return refuse("has a member outside the archive: " + memberName);
        if (!seen.insert(memberName).second)
            return refuse("has a duplicate member " + memberName);
        member.path = std::move(memberName);
        member.permissions = mode & kPermissionMask;
        member.size = size;
        member.crc32 = le32(header + 16);
        member.localHeaderOffset = localOffset;
        members.push_back(std::move(member));
    }
    if (at != directory.size())
        return refuse("has an invalid central directory");

    // A member below a file or link would be written through it.
    std::set<std::string> leaves;
    for (const RomSetMember &member : members)
        if (member.kind != RomSetMember::Kind::Directory)
            leaves.insert(member.path);
    for (const RomSetMember &member : members) {
        for (size_t slash = member.path.find('/'); slash != std::string::npos;
             slash = member.path.find('/', slash + 1)) {
            if (leaves.count(member.path.substr(0, slash)))
                return refuse("has a member below a file or link: " + member.path);
        }
    }

    path_ = path;
    centralDirectoryOffset_ = directoryOffset;
    members_ = std::move(members);
    return true;
}

bool RomSetArchive::hasDirectory(std::string_view path) const
{
    const std::string prefix = std::string(path) + "/";
    for (const RomSetMember &member : members_) {
        if ((member.path == path && member.kind == RomSetMember::Kind::Directory) ||
            member.path.starts_with(prefix))
            return true;
    }
    return false;
}

bool RomSetArchive::extractDirectory(std::string_view path,
                                     const fs::path &destination,
                                     std::string *error) const
{
    const std::string prefix = std::string(path) + "/";
    // Validate the complete projection before creating any output.
    for (const RomSetMember &member : members_) {
        if (member.path.starts_with(prefix) &&
            !safeSeedPath(std::string_view(member.path).substr(prefix.size())))
            return fail(error, "Kiki ROM set has an unsafe seeded member path: " + member.path);
    }
    std::error_code createError;
    fs::create_directories(destination, createError);
    if (createError)
        return fail(error, "Kiki could not create a seeded state directory");
    if (!ensureRealDirectory(destination, error))
        return false;
    std::ifstream input(path_, std::ios::binary);
    if (!input)
        return fail(error, "Kiki could not reopen ROM set " + displayName(path_));

    std::vector<std::pair<fs::path, std::uint32_t>> directoryPermissions;
    for (const RomSetMember &member : members_) {
        if (member.path == path) {
            if (member.kind == RomSetMember::Kind::Directory && member.permissions)
                directoryPermissions.emplace_back(destination, member.permissions);
            continue;
        }
        if (!member.path.starts_with(prefix))
            continue;
        const fs::path relative = utf8Path(
            std::string_view(member.path).substr(prefix.size()));
        fs::path target = destination;
        for (auto part = relative.begin(); part != relative.end(); ++part) {
            if (std::next(part) == relative.end())
                break;
            target /= *part;
            if (!ensureRealDirectory(target, error))
                return false;
        }
        target /= relative.filename();

        if (member.kind == RomSetMember::Kind::Directory) {
            if (!ensureRealDirectory(target, error))
                return false;
            if (member.permissions)
                directoryPermissions.emplace_back(target, member.permissions);
            continue;
        }
        std::error_code statusError;
        if (fs::symlink_status(target, statusError).type() !=
            fs::file_type::not_found)
            return fail(error, "Kiki ROM set member " + member.path +
                                   " collides with another seeded entry");
        if (member.kind == RomSetMember::Kind::Symlink) {
            std::string linkTarget;
            if (!readLinkTarget(input, centralDirectoryOffset_, member,
                                &linkTarget, error))
                return false;
            // State is a host filesystem, unlike the virtual read-only root.
            // Never create a host link to an absolute or escaping guest path.
            const fs::path link = utf8Path(linkTarget);
            const fs::path resolved = (relative.parent_path() / link).lexically_normal();
            if (link.is_absolute() || link.has_root_name() ||
                linkTarget.find(':') != std::string::npos ||
                linkTarget.find('\\') != std::string::npos ||
                !safeSeedPath(resolved.generic_string()))
                return fail(error, "Kiki ROM set state link escapes its namespace: " + member.path);
            std::error_code linkError;
            fs::create_symlink(utf8Path(linkTarget), target, linkError);
            if (linkError)
                return fail(error, "Kiki could not create the seeded state link " +
                                       member.path);
            continue;
        }
        if (!extractFile(input, centralDirectoryOffset_, member, target, error))
            return false;
#if !defined(_WIN32)
        if (member.permissions) {
            std::error_code permissionError;
            fs::permissions(target, static_cast<fs::perms>(member.permissions),
                            fs::perm_options::replace, permissionError);
            if (permissionError)
                return fail(error, "Kiki could not preserve seeded state file "
                                   "permissions");
        }
#endif
    }
    // Deepest first, so a read-only directory never blocks its contents.
    std::sort(directoryPermissions.begin(), directoryPermissions.end(),
              [](const auto &a, const auto &b) {
                  return a.first.native().size() > b.first.native().size();
              });
    for (const auto &[directory, permissions] : directoryPermissions) {
        std::error_code permissionError;
        fs::permissions(directory, static_cast<fs::perms>(permissions),
                        fs::perm_options::replace, permissionError);
        if (permissionError)
            return fail(error, "Kiki could not preserve state directory permissions");
    }
    return true;
}

}  // namespace kiki::game_library
