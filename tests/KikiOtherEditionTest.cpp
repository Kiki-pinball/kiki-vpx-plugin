// license:GPLv3+
// Runs next to another edition's runtime under this edition's file name. Every
// edition exports the same host functions, so the import resolves and only the
// identity check may refuse the runtime.
#include "KikiHost.h"
#include <cstdio>

int main() {
    auto identity = Kiki::HostRecord<kiki_host_identity>();
    if (kiki_host_get_identity(&identity) || !identity.library || !identity.build) {
        std::fputs("No runtime identity\n", stderr);
        return 1;
    }
    if (Kiki::CompatibleHost()) {
        std::fputs("Accepted another edition's runtime\n", stderr);
        return 1;
    }
    std::printf("Refused %s with %u profiles\n", identity.library, identity.profiles);
    return 0;
}
