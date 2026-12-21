#include "KikiStartupIndicator.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <limits>

int main()
{
	using Kiki::StartupBanner;
	using Kiki::StartupBannerForSnapshot;
	for (const auto banner : {StartupBanner::Initializing, StartupBanner::Unknown}) {
		std::vector<uint8_t> pixels(640 * 360 * 3, 17);
		const auto originalPixels = pixels;
		assert(!Kiki::DrawStartupBanner(pixels, 640, 360, banner, false));
		assert(pixels == originalPixels);
		assert(Kiki::DrawStartupBanner(pixels, 640, 360, banner, true) == (banner == StartupBanner::Initializing));
	}
	kiki_runtime_startup_status_t status{};
	status.struct_size = sizeof(status);
	status.required_roots = 1;
	status.status_version = 1;
	assert(StartupBannerForSnapshot(StartupBanner::Hidden, KIKI_STATUS_NOT_IMPLEMENTED, status) == StartupBanner::Hidden);
	status.runtime_instance_id = 1;
	status.session_generation = 1;
	status.reinitialization_generation = 1;
	status.status = KIKI_STARTUP_INITIALIZING;
	assert(StartupBannerForSnapshot(StartupBanner::Hidden, KIKI_STATUS_OK, status) == StartupBanner::Initializing);
	Kiki::StartupWindow window;
	assert(window.filter(StartupBanner::Initializing, status, 100) == StartupBanner::Initializing);
	assert(window.filter(StartupBanner::Unknown, status, 200) == StartupBanner::Unknown);
	assert(window.filter(StartupBanner::Initializing, status, 90100) == StartupBanner::Unknown);
	++status.reinitialization_generation;
	assert(window.filter(StartupBanner::Initializing, status, 90101) == StartupBanner::Initializing);
	status.reason_flags = 1;
	assert(StartupBannerForSnapshot(StartupBanner::Hidden, KIKI_STATUS_OK, status) == StartupBanner::Unknown);
	status.reason_flags = 0;
	status.status = KIKI_STARTUP_COMPLETE;
	assert(StartupBannerForSnapshot(StartupBanner::Initializing, KIKI_STATUS_OK, status) == StartupBanner::Unknown);
	status.required_roots = status.entered_roots = status.completed_roots = 1;
	assert(StartupBannerForSnapshot(StartupBanner::Initializing, KIKI_STATUS_OK, status) == StartupBanner::Hidden);
	status.status_version = 2;
	assert(StartupBannerForSnapshot(StartupBanner::Hidden, KIKI_STATUS_OK, status) == StartupBanner::Unknown);
	status.status_version = 1;
	status.session_generation = 0;
	assert(StartupBannerForSnapshot(StartupBanner::Hidden, KIKI_STATUS_OK, status) == StartupBanner::Unknown);
	status.session_generation = 2;
	status.status = KIKI_STARTUP_INITIALIZING;
	status.completed_roots = 0;
	assert(StartupBannerForSnapshot(StartupBanner::Hidden, KIKI_STATUS_OK, status) == StartupBanner::Initializing);
	assert(StartupBannerForSnapshot(StartupBanner::Initializing, KIKI_STATUS_INVALID_STATE, status) == StartupBanner::Unknown);
	status.status = KIKI_STARTUP_UNAVAILABLE;
	assert(StartupBannerForSnapshot(StartupBanner::Unknown, KIKI_STATUS_OK, status) == StartupBanner::Hidden);
	const std::vector<uint8_t> original(640u * 360u * 3u, 120);
	auto frame = original;
	assert(!Kiki::DrawStartupBanner(frame, 640, 360, Kiki::StartupBanner::Hidden));
	assert(frame == original);
	assert(Kiki::DrawStartupBanner(frame, 640, 360, Kiki::StartupBanner::Initializing));
	assert(frame != original);
	// The game remains visible and its original frame remains reusable when
	// completion arrives between guest frames.
	assert(std::equal(frame.begin(), frame.begin() + 640u * 300u * 3u, original.begin()));
	frame = original;
	assert(!Kiki::DrawStartupBanner(frame, 640, 360, Kiki::StartupBanner::Unknown));
	assert(frame == original);
	auto initializingFrame = original;
	assert(Kiki::DrawStartupBanner(initializingFrame, 640, 360, Kiki::StartupBanner::Initializing));
	assert(frame != initializingFrame);
	frame = original;
	assert(!Kiki::DrawStartupBanner(frame, 640, 360, Kiki::StartupBanner::Hidden));
	assert(frame == original);
	std::vector<uint8_t> shortBuffer(19, 77);
	const auto saved = shortBuffer;
	assert(!Kiki::DrawStartupBanner(shortBuffer, 640, 360, Kiki::StartupBanner::Initializing));
	assert(!Kiki::DrawStartupBanner(shortBuffer, UINT32_MAX, UINT32_MAX, Kiki::StartupBanner::Unknown));
	assert(!Kiki::DrawStartupBanner(shortBuffer, 1, 1, Kiki::StartupBanner::Initializing));
	assert(shortBuffer == saved);
	return 0;
}
