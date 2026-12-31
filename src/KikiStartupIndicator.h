// license:GPLv3+
#pragma once

#include <kiki/kiki_runtime.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace Kiki {

// A prepared game's display does not exist while it boots. Use the player's
// own overlay until the host is running and its first main frame has arrived.
// Only the VPX main thread touches this state or the notification API.
struct PreparedStartupNotice {
	enum class Phase { Idle, Starting, Playing };
	Phase phase = Phase::Idle;
	bool enabled = false;
	unsigned int id = 0;
	uint64_t started = 0, refresh = 0;

	void begin(bool show, uint64_t now)
	{
		*this = {Phase::Starting, show, 0, now, now};
	}

	bool pending() const { return phase == Phase::Starting; }
	bool active() const { return phase != Phase::Idle; }

	void clear(auto* api)
	{
		if (id && api && api->UpdateNotification)
			api->UpdateNotification(id, "", 0);
		*this = {};
	}

	void frame(auto* api, bool running, bool hasDisplay, uint64_t now)
	{
		if (!pending()) return;
		if (running && hasDisplay) {
			clear(api);
			phase = Phase::Playing;
			return;
		}
		if (!enabled || now < refresh || !api || !api->PushNotification) return;
		const auto seconds = (now - started) / 1000;
		const std::string label = seconds < 10 ? "Kiki is starting the game..."
			: "Kiki is still starting the game (" + std::to_string(seconds) + " s)...";
		id = id && api->UpdateNotification ? api->UpdateNotification(id, label.c_str(), 4000)
		                                  : api->PushNotification(label.c_str(), 4000);
		// VPX returns zero before its in-game UI exists. Retry on the next frame.
		refresh = id ? now + 1000 : now;
	}

	void fail(auto* api, const std::string& reason)
	{
		if (active() && api && api->PushNotification) {
			std::string message = pending() ? "Kiki couldn't start the game. " : "The game stopped unexpectedly. ";
			message += reason.empty() ? "Check the VPX log for details." : reason;
			if (id && api->UpdateNotification) api->UpdateNotification(id, message.c_str(), 15000);
			else api->PushNotification(message.c_str(), 15000);
		}
		*this = {};
	}
};

enum class StartupBanner { Hidden, Initializing, Unknown };

inline StartupBanner StartupBannerForSnapshot(StartupBanner previous,
	int32_t queryStatus, const kiki_runtime_startup_status_t& snapshot)
{
	if (queryStatus != KIKI_STATUS_OK)
		return previous == StartupBanner::Hidden ? previous : StartupBanner::Unknown;
	if (snapshot.struct_size != sizeof(snapshot) || snapshot.status_version != KIKI_STARTUP_STATUS_VERSION || snapshot.reserved)
		return StartupBanner::Unknown;
	if (snapshot.status == KIKI_STARTUP_UNAVAILABLE)
		return StartupBanner::Hidden;
	if (!snapshot.runtime_instance_id || !snapshot.session_generation)
		return StartupBanner::Unknown;
	switch (snapshot.status) {
	case KIKI_STARTUP_INITIALIZING:
		return !snapshot.reason_flags && snapshot.reinitialization_generation && snapshot.required_roots &&
			snapshot.completed_roots <= snapshot.entered_roots && snapshot.entered_roots <= snapshot.required_roots
			? StartupBanner::Initializing : StartupBanner::Unknown;
	case KIKI_STARTUP_UNKNOWN: return StartupBanner::Unknown;
	case KIKI_STARTUP_COMPLETE:
		return !snapshot.reason_flags && snapshot.reinitialization_generation && snapshot.required_roots &&
			snapshot.entered_roots == snapshot.required_roots &&
			snapshot.completed_roots == snapshot.required_roots
			? StartupBanner::Hidden : StartupBanner::Unknown;
	default: return StartupBanner::Unknown;
	}
}

// A status sample can expire without proving completion. Bound a stuck
// generation even if the observer keeps returning the same valid snapshot.
struct StartupWindow {
	uint64_t instance = 0, session = 0, generation = 0, sinceMs = 0;

	StartupBanner filter(StartupBanner next, const kiki_runtime_startup_status_t &s, uint64_t nowMs) {
		if (next != StartupBanner::Initializing) return next;
		if (instance != s.runtime_instance_id || session != s.session_generation ||
			generation != s.reinitialization_generation) {
			instance = s.runtime_instance_id;
			session = s.session_generation;
			generation = s.reinitialization_generation;
			sinceMs = nowMs;
		}
		return nowMs - sinceMs < 90000 ? next : StartupBanner::Unknown;
	}
};

// Host presentation only. The runtime's original frame is retained separately;
// this paints a copy and never changes guest pixels or switch admission.
inline bool DrawStartupBanner(std::vector<uint8_t>& rgb, uint32_t width,
	uint32_t height, StartupBanner banner, bool showMessages = true)
{
	if (!showMessages || banner != StartupBanner::Initializing || width < 192 || height < 32 ||
		uint64_t(width) * height > rgb.size() / 3u)
		return false;
	struct Glyph { char letter; uint8_t rows[7]; };
	static constexpr Glyph font[] = {
		{'A', {14,17,17,31,17,17,17}}, {'D', {30,17,17,17,17,17,30}},
		{'E', {31,16,16,30,16,16,31}}, {'G', {14,17,16,23,17,17,14}},
		{'I', {31,4,4,4,4,4,31}}, {'K', {17,18,20,24,20,18,17}},
		{'L', {16,16,16,16,16,16,31}}, {'N', {17,25,25,21,19,19,17}},
		{'O', {14,17,17,17,17,17,14}}, {'P', {30,17,17,30,16,16,16}},
		{'R', {30,17,17,30,20,18,17}}, {'S', {15,16,16,14,1,1,30}},
		{'T', {31,4,4,4,4,4,4}}, {'U', {17,17,17,17,17,17,14}},
		{'W', {17,17,17,21,21,21,10}}, {'Y', {17,17,10,4,4,4,4}},
		{'Z', {31,1,2,4,8,16,31}}, {'-', {0,0,0,31,0,0,0}}
	};
	// An incomplete observation is diagnostic detail, not a separate boot phase.
	// Keep the visible message stable until completion is actually verified.
	const char* text = "INITIALIZING - PLEASE WAIT";
	const uint32_t length = uint32_t(std::strlen(text));
	const uint32_t scale = std::max(1u, std::min({4u, width / (length * 6u + 8u), height / 16u}));
	const uint32_t boxWidth = (length * 6u + 6u) * scale;
	const uint32_t boxHeight = 13u * scale;
	if (boxWidth > width || boxHeight + scale > height)
		return false;
	const uint32_t left = (width - boxWidth) / 2u;
	const uint32_t top = height - boxHeight - scale;
	for (uint32_t y = top; y < top + boxHeight; ++y)
		for (uint32_t x = left; x < left + boxWidth; ++x) {
			const size_t offset = (size_t(y) * width + x) * 3u;
			if (y == top) {
				rgb[offset] = 240; rgb[offset + 1] = 180; rgb[offset + 2] = 45;
			} else {
				for (unsigned c = 0; c < 3; ++c) rgb[offset + c] /= 5u;
			}
		}
	for (uint32_t index = 0; index < length; ++index)
		for (const auto& glyph : font) {
			if (glyph.letter != text[index]) continue;
			for (uint32_t y = 0; y < 7; ++y)
				for (uint32_t x = 0; x < 5; ++x) {
					if (!(glyph.rows[y] & (16u >> x))) continue;
					for (uint32_t dy = 0; dy < scale; ++dy)
						for (uint32_t dx = 0; dx < scale; ++dx) {
							const size_t offset = (size_t(top + (y + 3u) * scale + dy) * width +
								left + (index * 6u + x + 3u) * scale + dx) * 3u;
							rgb[offset] = rgb[offset + 1] = rgb[offset + 2] = 245;
						}
				}
			break;
		}
	return true;
}

} // namespace Kiki
