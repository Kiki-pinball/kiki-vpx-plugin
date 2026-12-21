// license:GPLv3+
//
// The Kiki.Controller script object a table creates, and its registration
// with VPX's scripting host.
#pragma once

#include "plugins/ScriptablePlugin.h"

#include <cstdint>

namespace Kiki {

void RegisterControllerScriptClass(ScriptablePluginAPI* api, uint32_t endpointId);
void UnregisterControllerScriptClass(ScriptablePluginAPI* api);

} // namespace Kiki
