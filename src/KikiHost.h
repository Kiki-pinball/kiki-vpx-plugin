// license:GPLv3+
#pragma once
#include <kiki_host_catalog.h>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <filesystem>

namespace Kiki {
// Each host edition defines its supported systems. Use the same decision
// for the active table's player menu and for dispatching a login.
enum class PlayerSupport { Unavailable, LocalScores, Connected };
PlayerSupport PlayerSupportFor(std::string_view system);

template<class T> T HostRecord() {
    T t{};
    t.size = sizeof(t);
    t.abi = KIKI_HOST_ABI;
    return t;
}

inline bool CompatibleHost() {
    auto identity = HostRecord<kiki_host_identity>();
    return !kiki_host_get_identity(&identity) && identity.library && identity.build &&
           !std::strcmp(identity.library, KIKI_HOST_LIBRARY_NAME) &&
           !std::strcmp(identity.build, KIKI_HOST_BUILD_ID);
}

// Without a system the profile ID must be unique; the host rejects ambiguous IDs.
inline std::optional<kiki_host_profile> CompiledProfile(const std::string& id, const std::string& system = {}) {
    auto profile = HostRecord<kiki_host_profile>();
    if (!CompatibleHost() || id.empty() ||
        kiki_host_find_profile(system.empty() ? nullptr : system.c_str(), id.c_str(), &profile))
        return {};
    return profile;
}

// The launch takes a validated installation and fresh run directory instead of asset paths.
inline bool UsesPreparedGame(const kiki_host_profile& profile) {
    return (profile.capabilities & KIKI_HOST_CAP_PREPARED_GAME) != 0;
}

// A known machine that the host launches directly from table asset paths.
inline bool UsesDirectLaunch(const std::string& id) {
    auto p = CompiledProfile(id);
    return p && !UsesPreparedGame(*p);
}

// A catalog record that only a lookup can produce, so a caller cannot supply its own capabilities.
class ResolvedProfile {
public:
    static std::optional<ResolvedProfile> Find(const std::string& id, const std::string& system = {}) {
        auto p = CompiledProfile(id, system);
        if (!p) return {};
        return ResolvedProfile(*p);
    }
    static std::optional<ResolvedProfile> ForRom(const std::string& path, const std::string& hint) {
        auto record = HostRecord<kiki_host_profile>();
        if (!CompatibleHost() || kiki_host_spike_resolve_rom(path.c_str(), hint.c_str(), &record))
            return {};
        return ResolvedProfile(record);
    }
    const kiki_host_profile& get() const { return m_profile; }
private:
    explicit ResolvedProfile(const kiki_host_profile& profile) : m_profile(profile) {}
    kiki_host_profile m_profile;
};

inline void CloseHost(kiki_host_session*& session) {
    if (session && !kiki_host_stop(session) && !kiki_host_destroy(session)) session = nullptr;
}

inline std::string HostFailure(kiki_host_session* session, int32_t status) {
    auto info = HostRecord<kiki_host_status>();
    if (session && !kiki_host_get_status(session, &info) && info.error && *info.error) return info.error;
    return "Kiki host error " + std::to_string(status);
}

struct KikiRuntimeConfig;
bool SelectPreparedGame(const kiki_host_profile&, const std::filesystem::path& table,
                        const char* images, const char* states, KikiRuntimeConfig&, std::string*);
}
