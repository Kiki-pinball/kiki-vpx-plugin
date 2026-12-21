// license:GPLv3+
#include "KikiCommon.h"
#include "KikiRuntime.h"
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
}
namespace Kiki {
LPI_IMPLEMENT_CPP;
struct KikiRuntimeCoilTestAccess {
	static void Event(KikiRuntime& r, uint32_t id, uint32_t value, uint32_t duration = 0)
	{
		std::lock_guard<std::mutex> lock(r.m_stateMutex);
		r.RecordCoilEvent(id, value, duration);
	}
	static void Restart(KikiRuntime& r)
	{
		std::lock_guard<std::mutex> lock(r.m_stateMutex);
		r.ResetCoilEvents();
	}
};
struct KikiRuntimeSwitchTestAccess {
    static void OrderedPause() {
        KikiRuntime runtime;
        runtime.m_pumpRunning = true;
        runtime.m_capabilities = KIKI_HOST_CAP_PAUSE;
        runtime.m_session = reinterpret_cast<kiki_host_session*>(&runtime);
        runtime.QueueSwitch(8, true);
        Check(runtime.SetPaused(true), "pause admitted");
        runtime.QueueSwitch(8, false);
        Check(runtime.SetPaused(false), "resume admitted");
        runtime.m_session = nullptr;
        std::vector<int> order;
        auto admit = [&](const SwitchCommand& cmd) -> int32_t {
            if (order.size() == 1 && cmd.pause) {
                order.push_back(-1);
                return KIKI_STATUS_INVALID_STATE;
            }
            order.push_back(cmd.pause ? (cmd.closed ? 2 : 3) : cmd.closed);
            return KIKI_STATUS_OK;
        };
        Check(runtime.PumpSwitches(0, admit), "busy must defer subsequent commands");
        Check(!runtime.PumpSwitches(1, admit), "retry must make progress");
        Check(order == std::vector<int>{1,-1,2,0,3}, "pause and both pulse edges in order");
    }
};
}
namespace {
using Access = Kiki::KikiRuntimeCoilTestAccess;
#include "CoilStream.inc"
}
int main() {
    Check(Kiki::CompatibleHost(), "matched runtime");
    Check(!Kiki::CompiledProfile("UNLINKED/1"), "unknown machine");
    StreamCases();
    Kiki::KikiRuntimeSwitchTestAccess::OrderedPause();
}
