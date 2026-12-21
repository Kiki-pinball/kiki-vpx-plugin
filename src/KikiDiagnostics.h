// license:GPLv3+
#pragma once

#include <kiki/kiki_runtime.h>

#include <string>
#include <vector>

namespace Kiki {

using DiagnosticRows = std::vector<std::vector<int>>;

// Script schema 1. Metadata is returned even when the runtime is unavailable;
// no absent or incomplete snapshot may be mistaken for an empty healthy device.
DiagnosticRows StartDiagnosticsToArray(int32_t status, const kiki_runtime_start_diagnostics_t& snapshot);
std::vector<int> ProfileProbeToArray(int32_t status, const kiki_runtime_profile_probe_diagnostics_t& snapshot, const std::string& tag);
DiagnosticRows EventQueueDiagnosticsToArray(int32_t status, const kiki_runtime_event_queue_diagnostics_t& snapshot);

} // namespace Kiki
