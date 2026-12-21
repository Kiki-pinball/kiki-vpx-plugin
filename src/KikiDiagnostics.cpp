// license:GPLv3+
#include "KikiDiagnostics.h"

#include <bit>
#include <cstring>

namespace Kiki {
namespace {
int Bits(uint32_t value)
{
	return std::bit_cast<int32_t>(value);
}
}

DiagnosticRows StartDiagnosticsToArray(int32_t status, const kiki_runtime_start_diagnostics_t& snapshot)
{
	const bool cardinalityValid = snapshot.device_count <= KIKI_START_DIAGNOSTIC_DEVICE_CAPACITY &&
		snapshot.device_count <= snapshot.device_capacity;
	if (status == KIKI_STATUS_OK && !cardinalityValid)
		status = KIKI_STATUS_INTERNAL_ERROR;
	const bool readable = status == KIKI_STATUS_OK && snapshot.profile_verified &&
		snapshot.status == KIKI_START_DIAGNOSTICS_VALID &&
		(snapshot.valid_fields & (KIKI_START_DIAGNOSTIC_BALL_ACCOUNTING | KIKI_START_DIAGNOSTIC_BALL_DEVICES));
	const uint32_t count = readable ? snapshot.device_count : 0;
	DiagnosticRows rows { { 1, status, Bits(snapshot.status), Bits(snapshot.profile_verified),
		Bits(snapshot.valid_fields), Bits(count), Bits(snapshot.diagnostics_version),
		Bits(snapshot.failed_device_index), Bits(snapshot.failure_stage), 0 } };
	for (uint32_t i = 0; i < count; ++i) {
		const auto& device = snapshot.devices[i];
		const bool available = device.device_state_word != UINT32_MAX;
		rows.push_back({ Bits(device.device_index), Bits(device.ball_count), available ? 1 : 0,
			available ? int(device.device_state_word & 0xffffu) : -1,
			available ? int((device.device_state_word >> 16) & 0xffu) : -1,
			available ? int(device.device_state_word >> 24) : -1, 0, 0, 0, 0 });
	}
	return rows;
}

std::vector<int> ProfileProbeToArray(int32_t status, const kiki_runtime_profile_probe_diagnostics_t& snapshot, const std::string& tag)
{
	const bool cardinalityValid = snapshot.probe_count <= KIKI_PROFILE_PROBE_CAPACITY &&
		snapshot.probe_count <= snapshot.probe_capacity && snapshot.valid_probe_count <= snapshot.probe_count;
	if (status == KIKI_STATUS_OK && !cardinalityValid)
		status = KIKI_STATUS_INTERNAL_ERROR;
	std::vector<int> values { 1, status, Bits(snapshot.status), Bits(snapshot.profile_verified),
		0, KIKI_PROFILE_PROBE_UNAVAILABLE, 0, -1, -1, -1,
		Bits(snapshot.valid_probe_count), Bits(snapshot.probe_count) };
	if (status != KIKI_STATUS_OK || !snapshot.profile_verified ||
		(snapshot.status != KIKI_PROFILE_PROBES_VALID && snapshot.status != KIKI_PROFILE_PROBES_PARTIAL) ||
		tag.empty() || tag.size() >= KIKI_PROFILE_PROBE_TAG_CAPACITY)
		return values;
	for (uint32_t i = 0; i < snapshot.probe_count; ++i) {
		const auto& probe = snapshot.probes[i];
		if (std::memcmp(probe.tag_utf8, tag.data(), tag.size()) != 0 || probe.tag_utf8[tag.size()] != '\0')
			continue;
		values[4] = 1;
		values[5] = Bits(probe.status);
		values[6] = Bits(probe.width);
		values[9] = Bits(probe.probe_index);
		if (probe.status == KIKI_PROFILE_PROBE_VALID) {
			values[7] = Bits(probe.value);
			values[8] = Bits(probe.raw_value);
		}
		break;
	}
	return values;
}

DiagnosticRows EventQueueDiagnosticsToArray(int32_t status, const kiki_runtime_event_queue_diagnostics_t& snapshot)
{
	const bool cardinalityValid = snapshot.entry_count <= KIKI_EVENT_QUEUE_ENTRY_CAPACITY &&
		snapshot.entry_count <= snapshot.entry_capacity;
	if (status == KIKI_STATUS_OK && !cardinalityValid)
		status = KIKI_STATUS_INTERNAL_ERROR;
	const bool readable = status == KIKI_STATUS_OK && snapshot.profile_verified &&
		snapshot.status == KIKI_EVENT_QUEUE_VALID;
	const uint32_t count = readable ? snapshot.entry_count : 0;
	// The current process is not necessarily reachable from the head. A full
	// walk without it is still insufficient to claim that a task is absent.
	const bool complete = readable && snapshot.tail_matches_walk &&
		(!snapshot.current_address || snapshot.current_in_queue) &&
		((snapshot.walk_status == KIKI_EVENT_QUEUE_WALK_EMPTY && !count && !snapshot.head_address) ||
		 (snapshot.walk_status == KIKI_EVENT_QUEUE_WALK_TERMINATED && count));
	DiagnosticRows rows { { 1, status, Bits(snapshot.status), Bits(snapshot.profile_verified),
		Bits(snapshot.walk_status), Bits(count), snapshot.current_address ? 1 : 0,
		Bits(snapshot.current_in_queue), Bits(snapshot.tail_matches_walk), complete ? 1 : 0,
		Bits(snapshot.diagnostics_version), 0 } };
	for (uint32_t i = 0; i < count; ++i) {
		const auto& entry = snapshot.entries[i];
		rows.push_back({ Bits(entry.event_id), Bits(entry.flags), entry.remaining_ticks,
			Bits(entry.is_current), Bits(entry.entry_address), Bits(entry.previous_address),
			Bits(entry.next_address), 0, 0, 0, 0, 0 });
	}
	return rows;
}

} // namespace Kiki
