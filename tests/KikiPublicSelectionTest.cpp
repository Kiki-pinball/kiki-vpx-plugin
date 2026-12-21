// license:GPLv3+
#include "KikiCommon.h"
#include "KikiRuntime.h"
#include <cstdlib>
namespace Kiki { LPI_IMPLEMENT_CPP; }

int main()
{
    const auto profile = Kiki::CompiledProfile("DEADPOOL_LE/1.16.0");
    if (!profile || !Kiki::UsesDirectLaunch(profile->profile_id) ||
        !(profile->capabilities & KIKI_HOST_CAP_REALTIME_SWITCH) ||
        Kiki::CompiledProfile("UNKNOWN/1") || Kiki::CompiledProfile("")) return 1;
    Kiki::KikiRuntimeConfig options;
    options.profileId = profile->profile_id;
    options.gamePath = "original";
    std::string error;
    if (Kiki::SelectPreparedGame(*profile, std::filesystem::absolute("sample.vpx"),
                                 "other-images", "other-states", options, &error)) return 2;
    if (error.empty() || options.gamePath != "original" || options.profileId != profile->profile_id)
        return 3;
    // The public host rejects a prepared request before any launch record could be consulted.
    auto prepared = *profile;
    prepared.capabilities |= KIKI_HOST_CAP_PREPARED_GAME;
    if (!Kiki::UsesPreparedGame(prepared) || Kiki::UsesPreparedGame(*profile)) return 4;
#ifdef _WIN32
    _putenv("KIKI_OTHER_LAUNCH_RECORD=unreadable-record.json");
#else
    setenv("KIKI_OTHER_LAUNCH_RECORD", "unreadable-record.json", 1);
#endif
    error.clear();
    if (Kiki::SelectPreparedGame(prepared, std::filesystem::absolute("sample.vpx"),
                                 "other-images", "other-states", options, &error)) return 5;
    if (error != "Unsupported installation format" || options.gamePath != "original" ||
        !options.statePath.empty() || !options.runDir.empty() || !options.installationId.empty()) return 6;
    return 0;
}
