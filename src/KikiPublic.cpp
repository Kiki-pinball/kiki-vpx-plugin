// license:GPLv3+
#include "KikiRuntime.h"

namespace Kiki {
PlayerSupport PlayerSupportFor(std::string_view system) {
    return system == "spike2" ? PlayerSupport::Connected : PlayerSupport::Unavailable;
}

bool SelectPreparedGame(const kiki_host_profile&, const std::filesystem::path&, const char*, const char*,
                        KikiRuntimeConfig&, std::string* error) {
    if (error) *error = "Unsupported installation format";
    return false;
}
bool KikiRuntime::StartPrepared(const KikiRuntimeConfig&, const KikiRuntimeHost&, std::string* error) {
    if (error) *error = "Unsupported machine capabilities";
    return false;
}
std::string KikiRuntime::SystemCatalog(const std::string&) const { return {}; }
std::string KikiRuntime::SystemCabinetSwitch(const std::string&, const std::string&, std::string*) const { return {}; }
bool KikiRuntime::SetSystemContact(const std::string&, bool, const std::string&) { return false; }
bool KikiRuntime::QueueMotionFeedback(uint32_t, double, bool) { return false; }
void KikiRuntime::DrainSystemSignals(std::vector<kiki_host_signal>& result) { result.clear(); }
bool KikiRuntime::TryNativeSwitch(SwitchCommand&) { return false; }
void KikiRuntime::ResetNativeSignals() {}
}
