// license:GPLv3+
#pragma once

#include "plugins/VPXPlugin.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "KikiMp4.h"
#include "KikiTopperDecoder.h"

namespace Kiki {

/* I420 planes to packed sRGB888, integer fixed-point, limited range;
 * BT.601 below 720 lines and BT.709 from 720 up, matching what encoders
 * assume for those sizes when the file carries no colr box. */
void ConvertI420ToSrgb888(const uint8_t* const planes[3], const int strides[3],
	int width, int height, uint8_t* outputPixels);

/* Looping playback of the TopperVideo source. A worker thread demuxes,
 * decodes and converts into a small frame ring paced by the wall clock (a
 * paused game should not freeze an ambient topper video); VPX's render
 * thread only uploads the newest ring entry into the window texture. */
class TopperVideoSession {
public:
	TopperVideoSession();
	/* Tests can exercise the same playback lifecycle with a reference decoder.
	 * Ownership transfers to the session; no fallback decoder is constructed. */
	explicit TopperVideoSession(std::unique_ptr<TopperVideoDecoder> decoder);
	~TopperVideoSession();

	/* Render-thread only, serialized by the topper mutex. Returns 1 while
	 * this session owns the window (even before the first decoded frame), 0
	 * when the video failed and other renderers should take over. */
	int Render(VPXRenderContext2D* ctx, VPXPluginAPI* vpxApi,
		const std::filesystem::path& videoPath, const std::filesystem::path& pluginDirectory);
	/* Game end or unload: joins the worker and frees everything. The worker
	 * calls into the decoder module, so it must be joined before the plugin
	 * library can be unloaded. */
	void Stop(VPXPluginAPI* vpxApi);

private:
	struct RingSlot {
		std::mutex pixelsMutex;
		std::vector<uint8_t> rgb;
		int width = 0;
		int height = 0;
		uint32_t frameSequence = 0;
	};
	static constexpr unsigned int RING_SLOTS = 4;

	bool StartPlayback(const std::filesystem::path& videoPath,
		const std::filesystem::path& pluginDirectory);
	void Worker();
	void PublishFrame(const TopperVideoDecoder::Frame& frame);

	std::filesystem::path currentPath_;
	bool setupFailed_ = false;
	std::atomic<bool> playbackFailed_ { false };

	Mp4Video video_;
	std::filesystem::path openPath_;
	std::filesystem::path pluginDirectory_;
	std::unique_ptr<TopperVideoDecoder> decoder_;

	std::thread worker_;
	std::atomic<bool> stop_ { false };
	RingSlot ring_[RING_SLOTS];
	std::atomic<uint32_t> latestFrame_ { 0 };
	uint32_t producedFrames_ = 0;

	VPXTexture texture_ = nullptr;
	uint32_t uploadedFrame_ = 0;
};

} // namespace Kiki
