#pragma once

#include <cstdlib>

namespace Kiki {
// Configure before starting the runtime worker, using the same debug setting as
// its run-log directory. Removing the variable also disables presence-only gates.
inline bool ConfigureNodebusCapture(bool enabled)
{
#ifdef _WIN32
	return _putenv_s("KIKI_LOG_NODEBUS", enabled ? "1" : "") == 0;
#else
	return (enabled ? setenv("KIKI_LOG_NODEBUS", "1", 1) : unsetenv("KIKI_LOG_NODEBUS")) == 0;
#endif
}
}
