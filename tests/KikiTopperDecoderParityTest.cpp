// license:GPLv3+
#include "KikiFfmpegH264.h"
#if KIKI_TEST_OPENH264_REFERENCE
#include "reference/KikiOpenH264.h"
#endif
#include "KikiTopperVideo.h"
#include "KikiTopperVideoFixture.h"
#include "TopperH264Reference.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <charconv>
#include <climits>
#include <cinttypes>
#include <cstdio>
#include <memory>

namespace Kiki {
void LPILog_CPP(const char*, int, unsigned int, const std::string&) { }
} // namespace Kiki

namespace {
using TopperTest::Bytes;
using TopperTest::Require;
using TopperTest::PictureSignature;
using TopperTest::HashBytes;
using Clock = std::chrono::steady_clock;

struct Picture {
	int width = 0;
	int height = 0;
	Bytes i420;
	Bytes rgb;
	bool operator==(const Picture&) const = default;
};

PictureSignature Signature(const Picture& picture)
{
	return {picture.width, picture.height, HashBytes(picture.i420), HashBytes(picture.rgb)};
}

Picture CopyPicture(const Kiki::TopperVideoDecoder::Frame& frame)
{
	Require(frame.ready && frame.width > 0 && frame.height > 0, "decoded picture must be ready");
	Picture picture;
	picture.width = frame.width;
	picture.height = frame.height;
	for (size_t planeIndex = 0; planeIndex < 3; ++planeIndex) {
		const int planeWidth = planeIndex == 0 ? frame.width : (frame.width + 1) / 2;
		const int planeHeight = planeIndex == 0 ? frame.height : (frame.height + 1) / 2;
		Require(frame.plane[planeIndex] && frame.stride[planeIndex] >= planeWidth, "valid I420 plane and stride");
		for (int rowIndex = 0; rowIndex < planeHeight; ++rowIndex) {
			const uint8_t* row = frame.plane[planeIndex] + rowIndex * frame.stride[planeIndex];
			picture.i420.insert(picture.i420.end(), row, row + planeWidth);
		}
	}
	picture.rgb.resize(static_cast<size_t>(frame.width) * frame.height * 3);
	Kiki::ConvertI420ToSrgb888(frame.plane, frame.stride, frame.width, frame.height, picture.rgb.data());
	return picture;
}

struct Measurements {
	double decodeMilliseconds = 0;
	double firstFrameMilliseconds = 0;
};

Picture DecodePicture(Kiki::TopperVideoDecoder& decoder, const Bytes& packet, Measurements* timing)
{
	Bytes callerBytes = packet;
	Kiki::TopperVideoDecoder::Frame frame;
	const auto started = Clock::now();
	Require(decoder.Decode(callerBytes.data(), callerBytes.size(), &frame), "complete access unit decodes");
	timing->decodeMilliseconds += std::chrono::duration<double, std::milli>(Clock::now() - started).count();
	std::fill(callerBytes.begin(), callerBytes.end(), 0xa5);
	Require(frame.ready, "no-B-frame playback must not wait for a future packet");
	return CopyPicture(frame);
}

void CheckDrain(Kiki::TopperVideoDecoder& decoder)
{
	for (unsigned drainIndex = 0; drainIndex < 3; ++drainIndex) {
		Kiki::TopperVideoDecoder::Frame frame;
		Require(decoder.Flush(&frame) && !frame.ready, "drain is empty and repeated drain is stable");
	}
}

void CheckInvalidRequests(const std::filesystem::path& pluginDirectory)
{
	Kiki::FfmpegH264Decoder decoder;
	Kiki::TopperVideoDecoder::Frame frame;
	const uint8_t unusedByte = 0;
	Require(!decoder.IsOpen() && !decoder.Reset() && !decoder.Flush(&frame), "closed decoder rejects work");
	std::string error;
	Require(decoder.Open(pluginDirectory, &error), error);
	Require(!decoder.Decode(nullptr, 1, &frame) && !frame.ready, "null packet is not an implicit drain");
	Require(!decoder.Decode(&unusedByte, 0, &frame) && !frame.ready, "empty input is rejected");
	Require(!decoder.Decode(&unusedByte, static_cast<size_t>(INT_MAX) + 1, &frame), "oversized packet is rejected before access");
	Require(!decoder.Decode(&unusedByte, 1, nullptr) && !decoder.Flush(nullptr), "null output is rejected");
	decoder.Close();
	decoder.Close();
	Require(!decoder.IsOpen(), "Close is idempotent");
}

void CheckFfmpegFixture()
{
	const TopperTest::Clip clip = TopperTest::ReadClip(TopperTest::MakeMovie());
	Require(clip.packets.size() == TopperTest::referencePictures.size(), "frozen oracle fixture picture count");
	const std::filesystem::path absentReferenceDirectory = "missing-unused-openh264-reference";
	CheckInvalidRequests(absentReferenceDirectory);
	Kiki::FfmpegH264Decoder first;
	Kiki::FfmpegH264Decoder second;
	std::string error;
	Require(first.Open(absentReferenceDirectory, &error) && second.Open(absentReferenceDirectory, &error), error);
	Measurements timing;
	for (unsigned playbackIndex = 0; playbackIndex < 3; ++playbackIndex) {
		/* The second stream trails by one packet. Retain the first stream's
		 * borrowed output through the second decode to expose shared storage. */
		for (size_t packetIndex = 0; packetIndex <= clip.packets.size(); ++packetIndex) {
			Kiki::TopperVideoDecoder::Frame firstFrame;
			if (packetIndex < clip.packets.size()) {
				const Bytes& packet = clip.packets[packetIndex];
				Require(first.Decode(packet.data(), packet.size(), &firstFrame) && firstFrame.ready,
					"first concurrent no-B picture is immediate");
			}
			if (packetIndex > 0) {
				const Picture secondPicture = DecodePicture(second, clip.packets[packetIndex - 1], &timing);
				Require(Signature(secondPicture) == TopperTest::referencePictures[packetIndex - 1],
					"second concurrent picture matches frozen I420/RGB oracle");
			}
			if (firstFrame.ready)
				Require(Signature(CopyPicture(firstFrame)) == TopperTest::referencePictures[packetIndex],
					"first borrowed picture remains exact through another session's decode");
		}
		CheckDrain(first);
		CheckDrain(second);
		Require(first.Reset() && second.Reset(), "both completed playbacks reset");
	}
	DecodePicture(first, clip.packets.front(), &timing);
	Require(first.Reset(), "reset before EOF");
	Require(Signature(DecodePicture(first, clip.packets.front(), &timing)) == TopperTest::referencePictures.front(),
		"active reset restarts at the exact first picture");
	Kiki::TopperVideoDecoder::Frame retainedFrame;
	Require(second.Decode(clip.packets.front().data(), clip.packets.front().size(), &retainedFrame), "retain another session's planes");
	first.Close();
	Require(Signature(CopyPicture(retainedFrame)) == TopperTest::referencePictures.front(), "other session close preserves planes");
	Require(first.Open(absentReferenceDirectory, &error), error);
	Require(Signature(DecodePicture(first, clip.packets.front(), &timing)) == TopperTest::referencePictures.front(), "closed decoder reopens cleanly");
	/* Captured OpenH264 behavior: a truncated I or P slice succeeds without
	 * publishing an incomplete picture. A complete sync packet then recovers
	 * both directly and after an explicit reset. */
	for (bool hasPreviousPicture : {false, true}) {
		first.Close();
		Require(first.Open(absentReferenceDirectory, &error), error);
		Bytes damagedPacket;
		if (hasPreviousPicture) {
			DecodePicture(first, clip.packets.front(), &timing);
			const Bytes& predictedSlice = TopperTest::pictureNals[1];
			damagedPacket = {0, 0, 0, 1};
			damagedPacket.insert(damagedPacket.end(), predictedSlice.begin(), predictedSlice.begin() + predictedSlice.size() / 2);
		} else {
			damagedPacket = clip.packets.front();
			damagedPacket.resize(damagedPacket.size() - TopperTest::pictureNals.front().size() + TopperTest::pictureNals.front().size() / 2);
		}
		Kiki::TopperVideoDecoder::Frame incompleteFrame;
		Require(first.Decode(damagedPacket.data(), damagedPacket.size(), &incompleteFrame) && !incompleteFrame.ready,
			"incomplete slice is accepted without publishing a damaged picture");
		Require(Signature(DecodePicture(first, clip.packets.front(), &timing)) == TopperTest::referencePictures.front(),
			"complete sync picture recovers after an incomplete slice");
		Require(first.Reset(), "reset after incomplete input");
		Require(Signature(DecodePicture(first, clip.packets.front(), &timing)) == TopperTest::referencePictures.front(),
			"explicit reset preserves sync-picture recovery");
	}
	std::puts("PASS FFmpeg topper: frozen I420/RGB oracle, immediate pictures, three replays, drain/reset, concurrent ownership and reopen");
}

#if KIKI_TEST_OPENH264_REFERENCE
void Compare(const TopperTest::Clip& clip, const std::filesystem::path& pluginDirectory)
{
	Kiki::OpenH264Decoder reference;
	Kiki::FfmpegH264Decoder candidate;
	std::string error;
	Require(reference.Open(pluginDirectory, &error), error);
	Require(candidate.Open(pluginDirectory, &error), error);
	std::array<Measurements, 2> measurements;
	/* Every paired comparison below uses complete bytes. Store compact replay
	 * signatures so an optional long local clip does not retain gigabytes of
	 * decoded pictures just to check later resets and independent sessions. */
	std::vector<PictureSignature> firstPlayback;
	Picture firstPicture;
	for (unsigned playbackIndex = 0; playbackIndex < 3; ++playbackIndex) {
		for (size_t packetIndex = 0; packetIndex < clip.packets.size(); ++packetIndex) {
			const Picture expected = DecodePicture(reference, clip.packets[packetIndex], &measurements[0]);
			const Picture actual = DecodePicture(candidate, clip.packets[packetIndex], &measurements[1]);
			Require(actual == expected, "FFmpeg must match every visible I420 and converted RGB byte");
			if (playbackIndex == 0)
				firstPlayback.push_back(Signature(expected));
			else
				Require(Signature(actual) == firstPlayback[packetIndex], "replay must preserve every picture");
			if (packetIndex == 0 && playbackIndex == 0) {
				firstPicture = expected;
				measurements[0].firstFrameMilliseconds = measurements[0].decodeMilliseconds;
				measurements[1].firstFrameMilliseconds = measurements[1].decodeMilliseconds;
			}
		}
		CheckDrain(reference);
		CheckDrain(candidate);
		Require(reference.Reset() && candidate.Reset(), "reset after EOF");
	}
	const std::array<Measurements, 2> pairedMeasurements = measurements;
	/* Reset before EOF must discard the previous playback without preventing
	 * immediate output from the next SPS/PPS/IDR packet. */
	DecodePicture(reference, clip.packets.front(), &measurements[0]);
	DecodePicture(candidate, clip.packets.front(), &measurements[1]);
	Require(reference.Reset() && candidate.Reset(), "reset active decoding");
	Require(DecodePicture(reference, clip.packets.front(), &measurements[0]) == firstPicture &&
		DecodePicture(candidate, clip.packets.front(), &measurements[1]) == firstPicture, "reset before EOF restarts cleanly");
	/* Two independent candidate sessions run at different positions. Closing
	 * one must not invalidate the other session's decoder-owned planes. */
	Kiki::FfmpegH264Decoder concurrent;
	Require(concurrent.Open(pluginDirectory, &error), error);
	Require(candidate.Reset(), "restart first concurrent session");
	for (size_t packetIndex = 0; packetIndex < clip.packets.size(); ++packetIndex) {
		Require(Signature(DecodePicture(candidate, clip.packets[packetIndex], &measurements[1])) == firstPlayback[packetIndex], "first concurrent stream");
		if (packetIndex < clip.packets.size() / 2)
			Require(Signature(DecodePicture(concurrent, clip.packets[packetIndex], &measurements[1])) == firstPlayback[packetIndex], "second concurrent stream");
	}
	Kiki::TopperVideoDecoder::Frame heldFrame;
	Require(concurrent.Reset() && concurrent.Decode(clip.packets.front().data(), clip.packets.front().size(), &heldFrame), "retain second session frame");
	candidate.Close();
	Require(CopyPicture(heldFrame) == firstPicture, "closing another decoder preserves retained planes");
	Require(candidate.Open(pluginDirectory, &error), error);
	Require(DecodePicture(candidate, clip.packets.front(), &measurements[1]) == firstPicture, "close and reopen");
	std::printf("topper parity: frames=%zu cycles=3 exact_i420=yes exact_rgb=yes concurrent=yes "
		"openh264_decode_ms=%.3f ffmpeg_decode_ms=%.3f openh264_first_ms=%.3f ffmpeg_first_ms=%.3f\n",
		clip.packets.size(), pairedMeasurements[0].decodeMilliseconds, pairedMeasurements[1].decodeMilliseconds,
		pairedMeasurements[0].firstFrameMilliseconds, pairedMeasurements[1].firstFrameMilliseconds);
}
#endif

void Measure(const TopperTest::Clip& clip, const std::filesystem::path& pluginDirectory,
	const std::string& backend, uint32_t playbackCount)
{
	std::unique_ptr<Kiki::TopperVideoDecoder> decoder;
#if KIKI_TEST_OPENH264_REFERENCE
	if (backend == "reference")
		decoder = std::make_unique<Kiki::OpenH264Decoder>();
	else
#endif
	if (backend == "ffmpeg")
		decoder = std::make_unique<Kiki::FfmpegH264Decoder>();
	else
		throw std::runtime_error("measurement backend must be reference or ffmpeg");
	/* MP4 reads, demuxing and Annex-B construction already finished. Allocate
	 * the reusable RGB output before timing; neither comparison, hashing nor
	 * caller-buffer copies occur in the measured loop. The adapter's own
	 * required packet copy remains part of its real decoding cost. */
	Bytes convertedPixels(static_cast<size_t>(clip.video.width) * clip.video.height * 3);
	std::string error;
	const auto startupStarted = Clock::now();
	Require(decoder->Open(pluginDirectory, &error), error);
	const double startupMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - startupStarted).count();
	double firstFrameMilliseconds = 0;
	double decodeMilliseconds = 0;
	double conversionMilliseconds = 0;
	double lifecycleMilliseconds = 0;
	uint64_t completedFrames = 0;
	for (uint32_t playbackIndex = 0; playbackIndex < playbackCount; ++playbackIndex) {
		uint64_t framesThisPlayback = 0;
		for (const Bytes& packet : clip.packets) {
			Kiki::TopperVideoDecoder::Frame frame;
			const auto frameStarted = Clock::now();
			const bool decoded = decoder->Decode(packet.data(), packet.size(), &frame);
			const auto decodeFinished = Clock::now();
			Require(decoded && frame.ready, "measured no-B packet must produce its picture immediately");
			Require(frame.width == static_cast<int>(clip.video.width) && frame.height == static_cast<int>(clip.video.height),
				"measured output dimensions must match the selected clip");
			Kiki::ConvertI420ToSrgb888(frame.plane, frame.stride, frame.width, frame.height, convertedPixels.data());
			const auto conversionFinished = Clock::now();
			decodeMilliseconds += std::chrono::duration<double, std::milli>(decodeFinished - frameStarted).count();
			conversionMilliseconds += std::chrono::duration<double, std::milli>(conversionFinished - decodeFinished).count();
			if (completedFrames == 0)
				firstFrameMilliseconds = std::chrono::duration<double, std::milli>(conversionFinished - frameStarted).count();
			++completedFrames;
			++framesThisPlayback;
		}
		Require(framesThisPlayback == clip.packets.size(), "measurement completed every expected picture");
		Kiki::TopperVideoDecoder::Frame frame;
		const auto lifecycleStarted = Clock::now();
		Require(decoder->Flush(&frame) && !frame.ready, "measured no-B clip has no missing delayed output");
		Require(decoder->Reset(), "measured playback loop resets successfully");
		lifecycleMilliseconds += std::chrono::duration<double, std::milli>(Clock::now() - lifecycleStarted).count();
	}
	Require(completedFrames == static_cast<uint64_t>(playbackCount) * clip.packets.size(), "equal-work measurement frame count");
	std::printf("{\"mode\":\"topper-measure\",\"backend\":\"%s\",\"width\":%u,\"height\":%u,"
		"\"cycles\":%u,\"packets_per_cycle\":%zu,\"frames\":%" PRIu64 ","
		"\"startup_ms\":%.6f,\"first_frame_ms\":%.6f,\"decode_total_ms\":%.6f,"
		"\"conversion_total_ms\":%.6f,\"decode_convert_total_ms\":%.6f,\"lifecycle_ms\":%.6f}\n",
		backend.c_str(), clip.video.width, clip.video.height, playbackCount, clip.packets.size(), completedFrames,
		startupMilliseconds, firstFrameMilliseconds, decodeMilliseconds, conversionMilliseconds,
		decodeMilliseconds + conversionMilliseconds, lifecycleMilliseconds);
}

uint32_t ParsePlaybackCount(const char* text)
{
	uint32_t count = 0;
	const char* end = text + std::strlen(text);
	const auto parsed = std::from_chars(text, end, count);
	Require(parsed.ec == std::errc() && parsed.ptr == end && count > 0, "cycles must be a positive uint32 value");
	return count;
}

#if KIKI_TEST_OPENH264_REFERENCE
void CaptureReference(const std::filesystem::path& pluginDirectory)
{
	const TopperTest::Clip clip = TopperTest::ReadClip(TopperTest::MakeMovie());
	Kiki::OpenH264Decoder decoder;
	std::string error;
	Require(decoder.Open(pluginDirectory, &error), error);
	Measurements timing;
	std::puts("// OpenH264 reference for the synthetic TopperH264Frames.h fixture.");
	for (const Bytes& packet : clip.packets) {
		const PictureSignature signature = Signature(DecodePicture(decoder, packet, &timing));
		std::printf("{ %d, %d, UINT64_C(0x%016" PRIx64 "), UINT64_C(0x%016" PRIx64 ") },\n",
			signature.width, signature.height, signature.planeHash, signature.rgbHash);
	}
	CheckDrain(decoder);
}

void CheckEncodedRecovery(const std::filesystem::path& pluginDirectory)
{
	const TopperTest::Clip clip = TopperTest::ReadClip(TopperTest::MakeMovie());
	Kiki::OpenH264Decoder reference;
	Kiki::FfmpegH264Decoder candidate;
	std::string error;
	Require(reference.Open(pluginDirectory, &error) && candidate.Open(pluginDirectory, &error), error);
	Measurements timing;
	const Picture cleanKeyframe = DecodePicture(reference, clip.packets.front(), &timing);
	Require(DecodePicture(candidate, clip.packets.front(), &timing) == cleanKeyframe, "clean keyframe matches before damage tests");
	const Bytes missingParameters = TopperTest::Join({{0, 0, 0, 1}, TopperTest::pictureNals.front()});
	const Bytes truncatedSlice(TopperTest::pictureNals.front().begin(),
		TopperTest::pictureNals.front().begin() + TopperTest::pictureNals.front().size() / 2);
	const Bytes truncatedPicture = TopperTest::Join({{0, 0, 0, 1}, TopperTest::sequenceParameters,
		{0, 0, 0, 1}, TopperTest::pictureParameters, {0, 0, 0, 1}, truncatedSlice});
	Bytes damagedSlice = TopperTest::pictureNals[1];
	const Bytes truncatedPredictedSlice(damagedSlice.begin(), damagedSlice.begin() + damagedSlice.size() / 2);
	const Bytes truncatedPrediction = TopperTest::Join({{0, 0, 0, 1}, truncatedPredictedSlice});
	std::fill(damagedSlice.begin() + damagedSlice.size() / 2, damagedSlice.end(), 0xff);
	const Bytes damagedPrediction = TopperTest::Join({{0, 0, 0, 1}, damagedSlice});
	struct DamagedInput {
		const char* name;
		const Bytes* packet;
		bool needsPreviousPicture;
		bool mustReject;
	};
	const std::array<DamagedInput, 4> cases {{
		{"missing-parameter-sets", &missingParameters, false, true},
		{"truncated-initial-slice", &truncatedPicture, false, false},
		{"truncated-predicted-slice", &truncatedPrediction, true, false},
		{"damaged-predicted-slice", &damagedPrediction, true, false},
	}};
	bool allCasesMatch = true;
	for (const DamagedInput& input : cases) {
		/* Flush is allowed to retain parsed SPS/PPS; use newly opened decoders
		 * so the no-parameter-set case really has no previous configuration. */
		reference.Close();
		candidate.Close();
		Require(reference.Open(pluginDirectory, &error) && candidate.Open(pluginDirectory, &error), error);
		if (input.needsPreviousPicture) {
			Require(DecodePicture(reference, clip.packets.front(), &timing) == cleanKeyframe &&
				DecodePicture(candidate, clip.packets.front(), &timing) == cleanKeyframe, "valid reference picture before damaged prediction");
		}
		Kiki::TopperVideoDecoder::Frame referenceFrame, candidateFrame;
		const bool referenceDecoded = reference.Decode(input.packet->data(), input.packet->size(), &referenceFrame);
		const bool candidateDecoded = candidate.Decode(input.packet->data(), input.packet->size(), &candidateFrame);
		const bool referencePictureReady = referenceFrame.ready;
		const bool candidatePictureReady = candidateFrame.ready;
		const bool outputMatches = referenceFrame.ready == candidateFrame.ready &&
			(!referenceFrame.ready || CopyPicture(referenceFrame) == CopyPicture(candidateFrame));
		const bool damagedOutcomeMatches = referenceDecoded == candidateDecoded && outputMatches &&
			(!input.mustReject || (!referenceDecoded && !candidateDecoded));
		/* A complete next sync picture must recover without replacing the
		 * decoder family. Repeat after RESET to cover explicit failure cleanup. */
		const bool referenceRecovered = reference.Decode(clip.packets.front().data(), clip.packets.front().size(), &referenceFrame);
		const bool candidateRecovered = candidate.Decode(clip.packets.front().data(), clip.packets.front().size(), &candidateFrame);
		const bool keyframeRecovered = referenceRecovered && candidateRecovered && referenceFrame.ready && candidateFrame.ready &&
			CopyPicture(referenceFrame) == cleanKeyframe && CopyPicture(candidateFrame) == cleanKeyframe;
		const bool resetSucceeded = reference.Reset() && candidate.Reset();
		const bool referenceAfterReset = reference.Decode(clip.packets.front().data(), clip.packets.front().size(), &referenceFrame);
		const bool candidateAfterReset = candidate.Decode(clip.packets.front().data(), clip.packets.front().size(), &candidateFrame);
		const bool resetRecovered = resetSucceeded && referenceAfterReset && candidateAfterReset &&
			referenceFrame.ready && candidateFrame.ready && CopyPicture(referenceFrame) == cleanKeyframe && CopyPicture(candidateFrame) == cleanKeyframe;
		std::printf("topper damaged input: case=%s reference_decode=%d ffmpeg_decode=%d reference_ready=%d ffmpeg_ready=%d damaged_output_equal=%d "
			"next_keyframe_exact=%d reset_keyframe_exact=%d\n", input.name, referenceDecoded, candidateDecoded,
			referencePictureReady, candidatePictureReady, outputMatches, keyframeRecovered, resetRecovered);
		allCasesMatch = damagedOutcomeMatches && keyframeRecovered && resetRecovered && allCasesMatch;
	}
	Require(allCasesMatch, "encoded-damage behavior or keyframe recovery differs from OpenH264; see per-case results");
	std::puts("PASS topper encoded recovery: actual damaged access units and following sync/RESET pictures match OpenH264");
}
#endif
} // namespace

int main(int argumentCount, char** arguments)
{
	try {
		if (argumentCount == 2 && std::string(arguments[1]) == "--fixture") {
			CheckFfmpegFixture();
			return 0;
		}
#if KIKI_TEST_OPENH264_REFERENCE
		if (argumentCount == 3 && std::string(arguments[1]) == "--damage-reference") {
			CheckEncodedRecovery(arguments[2]);
			return 0;
		}
		if (argumentCount == 3 && std::string(arguments[1]) == "--capture-reference") {
			CaptureReference(arguments[2]);
			return 0;
		}
#endif
		if (argumentCount >= 2 && std::string(arguments[1]) == "--measure") {
			Require(argumentCount == 5 || argumentCount == 6,
				"Usage: kiki_topper_decoder_parity_test --measure reference|ffmpeg <OpenH264 directory> <MP4> [cycles]");
			const TopperTest::Clip clip = TopperTest::ReadClip(std::filesystem::path(arguments[4]));
			Require(!clip.packets.empty(), "measured clip must contain packets");
			const uint32_t playbackCount = argumentCount == 6 ? ParsePlaybackCount(arguments[5]) : 3;
			Measure(clip, arguments[3], arguments[2], playbackCount);
			return 0;
		}
#if KIKI_TEST_OPENH264_REFERENCE
		Require(argumentCount == 2 || argumentCount == 3,
			"Usage: kiki_topper_decoder_parity_test <OpenH264 directory> [local no-B H.264 MP4]");
		const TopperTest::Clip clip = argumentCount == 3
			? TopperTest::ReadClip(std::filesystem::path(arguments[2]))
			: TopperTest::ReadClip(TopperTest::MakeMovie());
		Require(!clip.packets.empty(), "clip must contain packets");
		CheckInvalidRequests(arguments[1]);
		Compare(clip, arguments[1]);
		return 0;
#else
		throw std::runtime_error("Use --fixture or --measure ffmpeg; OpenH264 comparisons require KIKI_TEST_OPENH264_REFERENCE=1");
#endif
	} catch (const std::exception& error) {
		std::fprintf(stderr, "FAIL topper decoder parity: %s\n", error.what());
		return 1;
	}
}
