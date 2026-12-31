#include "KikiStartupIndicator.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <limits>

namespace {
struct Notifications {
	inline static unsigned next = 0, updates = 0;
	inline static int duration = 0;
	inline static std::string text;
	inline static bool available = false;
	static unsigned PushNotification(const char* label, int ms)
	{
		if (!available) return 0;
		text = label;
		duration = ms;
		return ++next;
	}
	static unsigned UpdateNotification(unsigned id, const char* label, int ms)
	{
		assert(id && id == next);
		++updates;
		text = label;
		duration = ms;
		return id;
	}
};

void TestPreparedStartup()
{
	Notifications ui;
	Kiki::PreparedStartupNotice notice;
	notice.begin(true, 100);
	notice.frame(&ui, false, false, 100);
	assert(!ui.next && notice.pending());
	ui.available = true;
	notice.frame(&ui, false, false, 116);
	assert(ui.next == 1 && ui.text.find("starting") != std::string::npos);
	notice.frame(&ui, false, false, 132);
	assert(!ui.updates);
	notice.frame(&ui, false, true, 10100);
	assert(ui.updates == 1 && ui.text.find("10 s") != std::string::npos);
	notice.frame(&ui, true, false, 22100);
	assert(ui.next == 1 && ui.updates == 2 && notice.pending());
	notice.frame(&ui, true, true, 22120);
	assert(!notice.pending() && ui.text.empty() && !ui.duration);
	notice.begin(true, 25000);
	notice.frame(&ui, false, false, 25000);
	notice.fail(&ui, "The game exited during startup.");
	assert(!notice.pending() && ui.next == 2 && ui.duration == 15000);
	assert(ui.text.find("exited during startup") != std::string::npos);
	notice.clear(&ui);
	assert(ui.duration == 15000); // Stop must not erase a failure.
	notice.begin(false, 50000);
	notice.frame(&ui, false, false, 51000);
	assert(ui.next == 2);
	notice.fail(&ui, {});
	assert(ui.next == 3 && ui.text.find("VPX log") != std::string::npos);
	notice.begin(true, 60000);
	notice.frame(&ui, true, true, 60000);
	assert(!notice.pending() && ui.next == 3);
	notice.fail(&ui, "Game process exited.");
	assert(!notice.active() && ui.next == 4 && ui.text.find("stopped unexpectedly") != std::string::npos);
	notice.begin(true, 70000);
	notice.frame(&ui, false, false, 70000);
	notice.clear(&ui);
	notice.fail(&ui, "late failure");
	assert(!notice.active() && ui.next == 5 && !ui.duration);
}
}

int main()
{
	TestPreparedStartup();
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
