// license:GPLv3+
#include "KikiFfmpegH264.h"
#if KIKI_TEST_OPENH264_REFERENCE
#include "reference/KikiOpenH264.h"
#endif
#include "KikiTopperVideo.h"
#include "KikiTopperVideoFixture.h"
#include "TopperH264Reference.h"
#include "plugins/LoggingPlugin.h"

#include <atomic>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>

namespace {
using TopperTest::Bytes;
using TopperTest::Require;
using Clock = std::chrono::steady_clock;
std::mutex logMutex;
std::vector<std::string> errorMessages;

struct Texture {
	VPXTextureInfo information {};
	Bytes pixels;
};

struct RenderHost {
	unsigned textureCreations = 0;
	unsigned textureDeletes = 0;
	unsigned uploads = 0;
	unsigned draws = 0;
	bool delayNextUpload = false;
	bool uploadStorageStable = true;
	std::atomic<unsigned>* decodedPictures = nullptr;
	const std::vector<Bytes>* referencePictures = nullptr;
	Bytes lastPixels;
};
RenderHost* currentHost = nullptr;

void MSGPIAPI UpdateTexture(VPXTexture* handle, int width, int height, VPXTextureFormat format, const void* image)
{
	Require(format == VPXTEXFMT_sRGB8 && width > 0 && height > 0, "VPX receives valid sRGB texture");
	const size_t byteCount = static_cast<size_t>(width) * height * 3;
	const auto* pixels = static_cast<const uint8_t*>(image);
	const Bytes beforeUpload(pixels, pixels + byteCount);
	if (currentHost->referencePictures)
		Require(std::find(currentHost->referencePictures->begin(), currentHost->referencePictures->end(), beforeUpload) !=
			currentHost->referencePictures->end(), "every VPX upload must exactly match a reference RGB picture");
	if (currentHost->delayNextUpload) {
		currentHost->delayNextUpload = false;
		Require(currentHost->decodedPictures != nullptr, "delayed upload observes the active producer");
		const unsigned decodedPictures = currentHost->decodedPictures->load();
		unsigned uploadedPictureSequence = 0;
		/* The mock encodes its sequence in luma. The worker may already have
		 * decoded another picture when this callback begins, so the current
		 * decoder count is not necessarily this ring slot's frame number. */
		for (unsigned candidateSequence = decodedPictures; candidateSequence > 0 &&
			decodedPictures - candidateSequence < 200; --candidateSequence) {
			const unsigned luma = 20 + candidateSequence % 200;
			const uint8_t expectedGray = static_cast<uint8_t>((298 * (luma - 16) + 128) >> 8);
			if (beforeUpload[0] == expectedGray) {
				uploadedPictureSequence = candidateSequence;
				break;
			}
		}
		Require(uploadedPictureSequence > 0, "slow-upload mock picture identifies its published sequence");
		/* A stalled render callback must retain its upload bytes even while
		 * the worker reaches this ring slot again. Four slots alone cannot
		 * establish ownership when the render thread is descheduled. */
		std::this_thread::sleep_for(std::chrono::milliseconds(350));
		Require(currentHost->decodedPictures->load() >= uploadedPictureSequence + 4,
			"delayed upload must let the producer attempt to reuse its ring slot");
		currentHost->uploadStorageStable = std::memcmp(beforeUpload.data(), pixels, byteCount) == 0;
	}
	if (!*handle) {
		*handle = reinterpret_cast<VPXTexture>(new Texture);
		++currentHost->textureCreations;
	}
	auto* texture = reinterpret_cast<Texture*>(*handle);
	texture->pixels.assign(pixels, pixels + byteCount);
	texture->information = { static_cast<unsigned>(width), static_cast<unsigned>(height), format, texture->pixels.data() };
	currentHost->lastPixels = texture->pixels;
	++currentHost->uploads;
}

VPXTextureInfo* MSGPIAPI GetTextureInfo(VPXTexture handle)
{
	return &reinterpret_cast<Texture*>(handle)->information;
}

void MSGPIAPI DeleteTexture(VPXTexture handle)
{
	delete reinterpret_cast<Texture*>(handle);
	++currentHost->textureDeletes;
}

void MSGPIAPI DrawImage(VPXRenderContext2D*, VPXTexture handle,
	float, float, float, float, float, float, float, float, float, float, float, float, float, float, float)
{
	Require(handle != nullptr, "draw uses a live texture");
	++currentHost->draws;
}

VPXPluginAPI MakeHostApi()
{
	VPXPluginAPI api {};
	api.UpdateTexture = UpdateTexture;
	api.GetTextureInfo = GetTextureInfo;
	api.DeleteTexture = DeleteTexture;
	return api;
}

VPXRenderContext2D MakeRenderContext()
{
	VPXRenderContext2D context {};
	context.window = VPXWINDOW_Topper;
	context.DrawImage = DrawImage;
	return context;
}

struct TemporaryMovie {
	std::filesystem::path directory;
	std::filesystem::path first;
	std::filesystem::path second;
	TemporaryMovie()
	{
		const auto identity = Clock::now().time_since_epoch().count();
		directory = std::filesystem::temp_directory_path() / ("kiki-topper-playback-" + std::to_string(identity));
		Require(std::filesystem::create_directory(directory), "create isolated synthetic clip directory");
		first = directory / "first.mp4";
		second = directory / "second.mp4";
		const Bytes movie = TopperTest::MakeMovie();
		for (const auto& path : { first, second }) {
			std::ofstream output(path, std::ios::binary);
			output.write(reinterpret_cast<const char*>(movie.data()), static_cast<std::streamsize>(movie.size()));
			Require(output.good(), "write synthetic clip");
		}
	}
	~TemporaryMovie()
	{
		std::error_code ignored;
		std::filesystem::remove(first, ignored);
		std::filesystem::remove(second, ignored);
		std::filesystem::remove(directory, ignored);
	}
};

/* Wrap a real decoder to observe actual worker resets. Tests do not infer
 * a completed loop merely from elapsed time or repeated render callbacks. */
class ObservedDecoder final : public Kiki::TopperVideoDecoder {
public:
	explicit ObservedDecoder(std::unique_ptr<Kiki::TopperVideoDecoder> decoder) : decoder_(std::move(decoder)) { }
	bool Open(const std::filesystem::path& directory, std::string* error) override
	{
		++opens;
		picturesThisLoop_ = 0;
		return decoder_->Open(directory, error);
	}
	void Close() override { ++closes; decoder_->Close(); }
	bool IsOpen() const override { return decoder_->IsOpen(); }
	bool Reset() override
	{
		const bool succeeded = decoder_->Reset();
		if (succeeded) {
			if (picturesThisLoop_ != 8)
				++incompleteLoops;
			picturesThisLoop_ = 0;
			++resets;
		} else
			++failures;
		return succeeded;
	}
	bool Decode(const uint8_t* data, size_t size, Frame* frame) override
	{
		const bool succeeded = decoder_->Decode(data, size, frame);
		if (!succeeded)
			++failures;
		else if (frame->ready) {
			++readyPictures;
			++picturesThisLoop_;
		}
		return succeeded;
	}
	bool Flush(Frame* frame) override
	{
		const bool succeeded = decoder_->Flush(frame);
		if (!succeeded)
			++failures;
		else {
			++flushes;
			if (frame->ready) {
				++readyPictures;
				++picturesThisLoop_;
			}
		}
		return succeeded;
	}
	std::atomic<unsigned> opens {0}, closes {0}, resets {0}, flushes {0};
	std::atomic<unsigned> readyPictures {0}, failures {0}, incompleteLoops {0};
private:
	std::unique_ptr<Kiki::TopperVideoDecoder> decoder_;
	unsigned picturesThisLoop_ = 0;
};

class ChangingPictureDecoder final : public Kiki::TopperVideoDecoder {
public:
	bool Open(const std::filesystem::path&, std::string*) override { open_ = true; return true; }
	void Close() override { open_ = false; }
	bool IsOpen() const override { return open_; }
	bool Reset() override { return open_; }
	bool Decode(const uint8_t*, size_t, Frame* frame) override
	{
		luma_.assign(16 * 16, static_cast<uint8_t>(20 + (++decodedPictures % 200)));
		chroma_.assign(8 * 8, 128);
		*frame = {{luma_.data(), chroma_.data(), chroma_.data()}, {16, 8, 8}, 16, 16, true};
		return open_;
	}
	bool Flush(Frame* frame) override { *frame = {}; return open_; }
	std::atomic<unsigned> decodedPictures {0};
private:
	bool open_ = false;
	Bytes luma_, chroma_;
};

template<class Condition>
void RenderUntil(Kiki::TopperVideoSession& session, VPXPluginAPI& api, VPXRenderContext2D& context,
	const std::filesystem::path& clip, const std::filesystem::path& pluginDirectory, Condition complete)
{
	const auto deadline = Clock::now() + std::chrono::seconds(5);
	do {
		Require(session.Render(&context, &api, clip, pluginDirectory) == 1, "playback retains its renderer");
		Require(currentHost->uploadStorageStable, "upload storage must not change during VPX callback");
		if (complete())
			return;
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	} while (Clock::now() < deadline);
	throw std::runtime_error("bounded topper playback timed out");
}

std::vector<Bytes> DecodeReferencePictures(Kiki::TopperVideoDecoder& decoder,
	const std::filesystem::path& pluginDirectory)
{
	const TopperTest::Clip clip = TopperTest::ReadClip(TopperTest::MakeMovie());
	std::string error;
	Require(decoder.Open(pluginDirectory, &error), error);
	std::vector<Bytes> pictures;
	for (const Bytes& packet : clip.packets) {
		Kiki::TopperVideoDecoder::Frame frame;
		Require(decoder.Decode(packet.data(), packet.size(), &frame) && frame.ready,
			"synthetic no-B reference picture is immediately available");
		Bytes pixels(static_cast<size_t>(frame.width) * frame.height * 3);
		Kiki::ConvertI420ToSrgb888(frame.plane, frame.stride, frame.width, frame.height, pixels.data());
		Bytes visiblePlanes;
		for (size_t planeIndex = 0; planeIndex < 3; ++planeIndex) {
			const int planeWidth = planeIndex == 0 ? frame.width : (frame.width + 1) / 2;
			const int planeHeight = planeIndex == 0 ? frame.height : (frame.height + 1) / 2;
			for (int rowIndex = 0; rowIndex < planeHeight; ++rowIndex) {
				const uint8_t* row = frame.plane[planeIndex] + rowIndex * frame.stride[planeIndex];
				visiblePlanes.insert(visiblePlanes.end(), row, row + planeWidth);
			}
		}
		const TopperTest::PictureSignature signature {frame.width, frame.height,
			TopperTest::HashBytes(visiblePlanes), TopperTest::HashBytes(pixels)};
		Require(pictures.size() < TopperTest::referencePictures.size() &&
			signature == TopperTest::referencePictures[pictures.size()], "fixture matches the frozen OpenH264 I420/RGB oracle");
		Require(std::find(pictures.begin(), pictures.end(), pixels) == pictures.end(),
			"synthetic picture colors must be distinct to detect stale uploads");
		pictures.push_back(std::move(pixels));
	}
	Require(pictures.size() == 8, "synthetic reference contains eight distinct pictures");
	return pictures;
}

void RunLifecycle(std::unique_ptr<Kiki::TopperVideoDecoder> decoder, const std::filesystem::path& pluginDirectory,
	const std::vector<Bytes>& referencePictures)
{
	TemporaryMovie movie;
	RenderHost host;
	host.referencePictures = &referencePictures;
	currentHost = &host;
	VPXPluginAPI api = MakeHostApi();
	VPXRenderContext2D context = MakeRenderContext();
	auto observed = std::make_unique<ObservedDecoder>(std::move(decoder));
	ObservedDecoder* observation = observed.get();
	Kiki::TopperVideoSession session(std::move(observed));
	RenderUntil(session, api, context, movie.first, pluginDirectory,
		[&] { return observation->resets >= 3 && host.uploads >= 3; });
	Require(observation->flushes >= 3 && host.draws > 0, "three complete decoder drain/reset playback loops");
	const unsigned uploadsBeforeReplacement = host.uploads;
	RenderUntil(session, api, context, movie.second, pluginDirectory,
		[&] { return host.uploads > uploadsBeforeReplacement; });
	Require(observation->opens == 2 && host.textureDeletes == 1, "source replacement closes old decoder and texture");
	const auto stopStarted = Clock::now();
	session.Stop(&api);
	Require(Clock::now() - stopStarted < std::chrono::seconds(1), "Stop joins the paced worker promptly");
	Require(observation->failures == 0 && observation->incompleteLoops == 0 && observation->readyPictures >= 3 * 8,
		"completed loops decode every fixture picture without decoder failures");
	Require(!observation->IsOpen() && host.textureDeletes == host.textureCreations, "Stop closes decoder and every texture");
	const unsigned uploadsAfterStop = host.uploads;
	std::this_thread::sleep_for(std::chrono::milliseconds(30));
	Require(host.uploads == uploadsAfterStop, "no host callback after Stop");
	RenderUntil(session, api, context, movie.first, pluginDirectory,
		[&] { return host.uploads > uploadsAfterStop; });
	Require(observation->opens == 3, "same session restarts after Stop");
	session.Stop(&api);
	session.Stop(&api);
	Require(observation->failures == 0, "replacement and restarted playback remain error-free");
	Require(host.textureDeletes == host.textureCreations, "repeated Stop does not double-delete textures");
}

void CheckDelayedUpload()
{
	TemporaryMovie movie;
	RenderHost host;
	host.delayNextUpload = true;
	currentHost = &host;
	VPXPluginAPI api = MakeHostApi();
	VPXRenderContext2D context = MakeRenderContext();
	auto decoder = std::make_unique<ChangingPictureDecoder>();
	host.decodedPictures = &decoder->decodedPictures;
	Kiki::TopperVideoSession session(std::move(decoder));
	RenderUntil(session, api, context, movie.first, {}, [&] { return host.uploads > 0; });
	session.Stop(&api);
	Require(host.textureDeletes == host.textureCreations, "delayed upload releases texture");
}
} // namespace

namespace Kiki {
void LPILog_CPP(const char*, int, unsigned int level, const std::string& message)
{
	if (level >= LPI_LVL_ERROR) {
		std::lock_guard<std::mutex> lock(logMutex);
		errorMessages.push_back(message);
	}
}
} // namespace Kiki

int main(int argumentCount, char** arguments)
{
	try {
		Require(argumentCount == 2, "Usage: kiki_topper_playback_test --ffmpeg|--ring|<OpenH264 reference directory>");
		if (std::string(arguments[1]) == "--ring") {
			CheckDelayedUpload();
			std::puts("PASS topper ring: slow VPX upload retains immutable frame bytes");
		} else if (std::string(arguments[1]) == "--ffmpeg") {
			Kiki::FfmpegH264Decoder decoder;
			const std::vector<Bytes> reference = DecodeReferencePictures(decoder, "missing-unused-openh264-reference");
			RunLifecycle(std::make_unique<Kiki::FfmpegH264Decoder>(), "missing-unused-openh264-reference", reference);
			std::puts("PASS FFmpeg topper playback: frozen oracle pixels, loops, source replacement, stop/restart and VPX texture cleanup");
		} else {
#if KIKI_TEST_OPENH264_REFERENCE
			Kiki::OpenH264Decoder decoder;
			const std::vector<Bytes> reference = DecodeReferencePictures(decoder, arguments[1]);
			RunLifecycle(std::make_unique<Kiki::OpenH264Decoder>(), arguments[1], reference);
			RunLifecycle(std::make_unique<Kiki::FfmpegH264Decoder>(), arguments[1], reference);
			std::puts("PASS topper playback: reference/FFmpeg loops, source replacement, stop/restart and exact VPX upload pixels");
#else
			throw std::runtime_error("OpenH264 playback comparisons require KIKI_TEST_OPENH264_REFERENCE=1");
#endif
		}
		Require(errorMessages.empty(), "playback must not log sample failures or drop corrupt pictures");
		return 0;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "FAIL topper playback: %s\n", error.what());
		return 1;
	}
}
