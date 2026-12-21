// license:GPLv3+
//
// The TopperVideo source. Setup happens lazily on the render thread; the
// worker then owns file, demuxer state and decoder for the session. It
// publishes the newest frame from a small ring. Each slot stays locked while
// VPX uploads its pixels, so even a stalled render callback cannot race a
// producer wrapping around to the same slot.
// The supported input remains non-fragmented MP4 with one H.264 track and
// no B frames. Replacing the decoder does not change the playback clock or
// extend that input contract.

#include "KikiCommon.h"
#include "KikiTopperVideo.h"
#include "KikiFfmpegH264.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>

namespace Kiki {

namespace {

/* 8.8 fixed-point BT.601/709 limited-range coefficients. */
struct YuvCoefficients {
	int redFromRedChroma;
	int greenFromBlueChroma;
	int greenFromRedChroma;
	int blueFromBlueChroma;
};
constexpr YuvCoefficients BT601 { 409, 100, 208, 516 };
constexpr YuvCoefficients BT709 { 459, 55, 136, 541 };

uint64_t PresentationMs(const Mp4Sample& sample)
{
	const int64_t pts = static_cast<int64_t>(sample.decodeTimeMs) + sample.compositionOffsetMs;
	return pts < 0 ? 0 : static_cast<uint64_t>(pts);
}

} // namespace

void ConvertI420ToSrgb888(const uint8_t* const planes[3], const int strides[3],
	int width, int height, uint8_t* outputPixels)
{
	const YuvCoefficients& coefficients = height >= 720 ? BT709 : BT601;
	for (int rowIndex = 0; rowIndex < height; ++rowIndex) {
		const uint8_t* lumaRow = planes[0] + static_cast<size_t>(rowIndex) * strides[0];
		const uint8_t* blueChromaRow = planes[1] + static_cast<size_t>(rowIndex / 2) * strides[1];
		const uint8_t* redChromaRow = planes[2] + static_cast<size_t>(rowIndex / 2) * strides[2];
		uint8_t* outputRow = outputPixels + static_cast<size_t>(rowIndex) * width * 3;
		for (int columnIndex = 0; columnIndex < width; ++columnIndex) {
			const int scaledLuma = 298 * (lumaRow[columnIndex] - 16);
			const int blueChroma = blueChromaRow[columnIndex / 2] - 128;
			const int redChroma = redChromaRow[columnIndex / 2] - 128;
			const int red = (scaledLuma + coefficients.redFromRedChroma * redChroma + 128) >> 8;
			const int green = (scaledLuma - coefficients.greenFromBlueChroma * blueChroma - coefficients.greenFromRedChroma * redChroma + 128) >> 8;
			const int blue = (scaledLuma + coefficients.blueFromBlueChroma * blueChroma + 128) >> 8;
			outputRow[columnIndex * 3] = static_cast<uint8_t>(std::clamp(red, 0, 255));
			outputRow[columnIndex * 3 + 1] = static_cast<uint8_t>(std::clamp(green, 0, 255));
			outputRow[columnIndex * 3 + 2] = static_cast<uint8_t>(std::clamp(blue, 0, 255));
		}
	}
}

TopperVideoSession::TopperVideoSession()
	: TopperVideoSession(std::make_unique<FfmpegH264Decoder>())
{
}

TopperVideoSession::TopperVideoSession(std::unique_ptr<TopperVideoDecoder> decoder)
	: decoder_(std::move(decoder))
{
}

TopperVideoSession::~TopperVideoSession()
{
	/* Textures are gone with the plugin at this point; just stop the worker. */
	Stop(nullptr);
}

bool TopperVideoSession::StartPlayback(const std::filesystem::path& videoPath,
	const std::filesystem::path& pluginDirectory)
{
	std::error_code sizeError;
	const uint64_t fileSize = std::filesystem::file_size(videoPath, sizeError);
	if (sizeError) {
		LOGE(std::format("Kiki topper video not found: {}", videoPath.string()));
		return false;
	}
	auto file = std::make_shared<std::ifstream>(videoPath, std::ios::binary);
	if (!*file) {
		LOGE(std::format("Kiki topper video could not be opened: {}", videoPath.string()));
		return false;
	}
	const Mp4Reader reader = [file](uint64_t offset, void* into, size_t size) {
		file->clear();
		file->seekg(static_cast<std::streamoff>(offset));
		file->read(static_cast<char*>(into), static_cast<std::streamsize>(size));
		return file->good();
	};
	std::string error;
	if (!ParseMp4Video(reader, fileSize, &video_, &error)) {
		LOGE(std::format(
			"Kiki topper video {}: {} (expected: non-fragmented MP4, H.264, no B-frames)",
			videoPath.string(), error));
		return false;
	}
	if (!decoder_ || !decoder_->Open(pluginDirectory, &error)) {
		LOGE(std::format("Kiki topper video decoder: {}", error));
		return false;
	}
	openPath_ = videoPath;
	pluginDirectory_ = pluginDirectory;
	stop_.store(false);
	playbackFailed_.store(false);
	latestFrame_.store(0);
	producedFrames_ = 0;
	worker_ = std::thread(&TopperVideoSession::Worker, this);
	LOGI(std::format("Kiki topper video {} ({}x{}, {} samples)", videoPath.string(),
		video_.width, video_.height, video_.samples.size()));
	return true;
}

void TopperVideoSession::PublishFrame(const TopperVideoDecoder::Frame& frame)
{
	RingSlot& slot = ring_[(producedFrames_ + 1) % RING_SLOTS];
	std::lock_guard<std::mutex> ownership(slot.pixelsMutex);
	slot.width = frame.width;
	slot.height = frame.height;
	slot.rgb.resize(static_cast<size_t>(frame.width) * frame.height * 3);
	ConvertI420ToSrgb888(frame.plane, frame.stride, frame.width, frame.height, slot.rgb.data());
	producedFrames_++;
	slot.frameSequence = producedFrames_;
	latestFrame_.store(producedFrames_, std::memory_order_release);
}

void TopperVideoSession::Worker()
{
	using Clock = std::chrono::steady_clock;
	std::ifstream file(openPath_, std::ios::binary);
	std::vector<uint8_t> sampleBuffer;
	std::vector<uint8_t> annexB;
	bool errorLogged = false;
	while (!stop_.load()) {
		/* One playback loop. */
		Clock::time_point epoch = Clock::now();
		uint32_t framesThisLoop = 0;
		bool awaitSync = false;
		for (size_t index = 0; index < video_.samples.size() && !stop_.load(); ++index) {
			const Mp4Sample& sample = video_.samples[index];
			if (awaitSync && !sample.syncSample)
				continue;
			awaitSync = false;
			const auto due = epoch + std::chrono::milliseconds(PresentationMs(sample));
			while (!stop_.load() && Clock::now() < due)
				std::this_thread::sleep_for(std::min<std::chrono::milliseconds>(
					std::chrono::duration_cast<std::chrono::milliseconds>(due - Clock::now()) +
						std::chrono::milliseconds(1),
					std::chrono::milliseconds(50)));
			if (stop_.load())
				break;
			sampleBuffer.resize(sample.size);
			file.clear();
			file.seekg(static_cast<std::streamoff>(sample.fileOffset));
			file.read(reinterpret_cast<char*>(sampleBuffer.data()), sample.size);
			annexB.clear();
			if (index == 0) {
				/* Parameter sets lead every loop so the reset decoder can
				 * pick the stream back up. */
				for (const auto& nal : video_.sps) {
					annexB.insert(annexB.end(), { 0, 0, 0, 1 });
					annexB.insert(annexB.end(), nal.begin(), nal.end());
				}
				for (const auto& nal : video_.pps) {
					annexB.insert(annexB.end(), { 0, 0, 0, 1 });
					annexB.insert(annexB.end(), nal.begin(), nal.end());
				}
			}
			bool usable = file.good() &&
				AvccToAnnexB(sampleBuffer.data(), sampleBuffer.size(),
					video_.lengthSizeMinusOne, &annexB);
			TopperVideoDecoder::Frame frame;
			if (usable)
				usable = decoder_->Decode(annexB.data(), annexB.size(), &frame);
			if (!usable) {
				if (!errorLogged) {
					LOGE(std::format(
						"Kiki topper video {}: sample {} failed to decode "
						"(H.264 without B-frames expected); resuming at the next key frame",
						openPath_.string(), index));
					errorLogged = true;
				}
				awaitSync = true;
				continue;
			}
			if (frame.ready) {
				PublishFrame(frame);
				framesThisLoop++;
			}
		}
		if (stop_.load())
			break;
		TopperVideoDecoder::Frame frame;
		while (decoder_->Flush(&frame) && frame.ready && !stop_.load()) {
			PublishFrame(frame);
			framesThisLoop++;
		}
		if (framesThisLoop == 0) {
			LOGE(std::format("Kiki topper video {} produced no frames; giving up",
				openPath_.string()));
			playbackFailed_.store(true);
			return;
		}
		if (!decoder_->Reset()) {
			playbackFailed_.store(true);
			return;
		}
	}
}

int TopperVideoSession::Render(VPXRenderContext2D* ctx, VPXPluginAPI* vpxApi,
	const std::filesystem::path& videoPath, const std::filesystem::path& pluginDirectory)
{
	if (videoPath != currentPath_) {
		Stop(vpxApi);
		currentPath_ = videoPath;
		setupFailed_ = !StartPlayback(videoPath, pluginDirectory);
	}
	if (setupFailed_ || playbackFailed_.load())
		return 0;
	const uint32_t latest = latestFrame_.load(std::memory_order_acquire);
	if (latest != uploadedFrame_ && latest != 0) {
		RingSlot& slot = ring_[latest % RING_SLOTS];
		std::lock_guard<std::mutex> ownership(slot.pixelsMutex);
		vpxApi->UpdateTexture(&texture_, slot.width, slot.height, VPXTEXFMT_sRGB8,
			slot.rgb.data());
		/* The worker may have published a newer frame into this slot before
		 * we acquired it. Record the picture actually uploaded. */
		uploadedFrame_ = slot.frameSequence;
	}
	if (!texture_)
		return 1; // Own the window (black) until the first frame arrives.
	const VPXTextureInfo* info = vpxApi->GetTextureInfo(texture_);
	if (!info)
		return 1;
	const float width = static_cast<float>(info->width);
	const float height = static_cast<float>(info->height);
	ctx->srcWidth = width;
	ctx->srcHeight = height;
	ctx->DrawImage(ctx, texture_, 1.f, 1.f, 1.f, 1.f,
		0.f, 0.f, width, height,
		0.f, 0.f, 0.f,
		0.f, 0.f, width, height);
	return 1;
}

void TopperVideoSession::Stop(VPXPluginAPI* vpxApi)
{
	stop_.store(true);
	if (worker_.joinable())
		worker_.join();
	if (decoder_)
		decoder_->Close();
	if (vpxApi && texture_)
		vpxApi->DeleteTexture(texture_);
	texture_ = nullptr;
	uploadedFrame_ = 0;
	latestFrame_.store(0);
	producedFrames_ = 0;
	for (RingSlot& slot : ring_) {
		slot.rgb = std::vector<uint8_t> {};
		slot.width = 0;
		slot.height = 0;
		slot.frameSequence = 0;
	}
	video_ = Mp4Video {};
	currentPath_.clear();
	openPath_.clear();
	setupFailed_ = false;
	playbackFailed_.store(false);
}

} // namespace Kiki
