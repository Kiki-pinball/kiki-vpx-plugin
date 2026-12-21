// license:GPLv3+
#include "KikiFfmpegH264.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
#include <libavutil/pixfmt.h>
}

#include <climits>
#include <cstdio>
#include <cstring>

namespace Kiki {

FfmpegH264Decoder::~FfmpegH264Decoder()
{
	Close();
}

bool FfmpegH264Decoder::Open(const std::filesystem::path&, std::string* error)
{
	Close();
	const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_H264);
	if (!codec) {
		if (error)
			*error = "the pinned FFmpeg build has no H.264 decoder";
		return false;
	}
	codecContext_ = avcodec_alloc_context3(codec);
	decodedFrame_ = av_frame_alloc();
	inputPacket_ = av_packet_alloc();
	if (!codecContext_ || !decodedFrame_ || !inputPacket_) {
		if (error)
			*error = "could not allocate the FFmpeg H.264 decoder";
		Close();
		return false;
	}
	/* Frame threading holds a complete picture until later packets arrive.
	 * Slice threading preserves the topper's one-access-unit latency while
	 * allowing parallel work inside a picture. */
	codecContext_->thread_count = 0;
	codecContext_->thread_type = FF_THREAD_SLICE;
	const int status = avcodec_open2(codecContext_, codec, nullptr);
	if (status < 0) {
		if (error) {
			char explanation[AV_ERROR_MAX_STRING_SIZE] {};
			av_strerror(status, explanation, sizeof(explanation));
			*error = std::string("could not open the FFmpeg H.264 decoder: ") + explanation;
		}
		Close();
		return false;
	}
	return true;
}

void FfmpegH264Decoder::Close()
{
	av_packet_free(&inputPacket_);
	av_frame_free(&decodedFrame_);
	avcodec_free_context(&codecContext_);
	draining_ = false;
}

bool FfmpegH264Decoder::Reset()
{
	if (!codecContext_)
		return false;
	avcodec_flush_buffers(codecContext_);
	av_frame_unref(decodedFrame_);
	av_packet_unref(inputPacket_);
	draining_ = false;
	return true;
}

bool FfmpegH264Decoder::ReceiveFrame(Frame* frame)
{
	const int status = avcodec_receive_frame(codecContext_, decodedFrame_);
	if (status == AVERROR(EAGAIN) || status == AVERROR_EOF)
		return true;
	if (status < 0 || (decodedFrame_->format != AV_PIX_FMT_YUV420P &&
		decodedFrame_->format != AV_PIX_FMT_YUVJ420P) ||
		decodedFrame_->width <= 0 || decodedFrame_->height <= 0)
		return false;
#if KIKI_TEST_OPENH264_REFERENCE
	if (decodedFrame_->decode_error_flags || (decodedFrame_->flags & AV_FRAME_FLAG_CORRUPT))
		std::fprintf(stderr, "topper FFmpeg damaged frame: flags=0x%x decode_errors=0x%x picture_type=%d output_number=%lld\n",
			decodedFrame_->flags, decodedFrame_->decode_error_flags, decodedFrame_->pict_type,
			static_cast<long long>(codecContext_->frame_num));
#endif
	/* OpenH264 withholds pictures whose slice decoding did not complete.
	 * FFmpeg can return those pictures after concealing the missing region.
	 * Preserve the topper's previous displayed picture until a complete one
	 * arrives; other accepted/concealed output remains eligible. */
	if (decodedFrame_->decode_error_flags & FF_DECODE_ERROR_DECODE_SLICES)
		return true;
	frame->width = decodedFrame_->width;
	frame->height = decodedFrame_->height;
	for (size_t planeIndex = 0; planeIndex < 3; ++planeIndex) {
		const int planeWidth = planeIndex == 0 ? frame->width : (frame->width + 1) / 2;
		if (!decodedFrame_->data[planeIndex] || decodedFrame_->linesize[planeIndex] < planeWidth)
			return false;
		frame->plane[planeIndex] = decodedFrame_->data[planeIndex];
		frame->stride[planeIndex] = decodedFrame_->linesize[planeIndex];
	}
	frame->ready = true;
	return true;
}

bool FfmpegH264Decoder::Decode(const uint8_t* data, size_t size, Frame* frame)
{
	if (!frame)
		return false;
	*frame = {};
	if (!codecContext_ || !data || size == 0 || size > INT_MAX || draining_)
		return false;
	av_frame_unref(decodedFrame_);
	av_packet_unref(inputPacket_);
	/* av_new_packet owns the bytes and supplies FFmpeg's required zeroed
	 * padding. Callers may immediately reuse or release their input buffer. */
	if (av_new_packet(inputPacket_, static_cast<int>(size)) < 0)
		return false;
	std::memcpy(inputPacket_->data, data, size);
	const int status = avcodec_send_packet(codecContext_, inputPacket_);
	av_packet_unref(inputPacket_);
	return status >= 0 && ReceiveFrame(frame);
}

bool FfmpegH264Decoder::Flush(Frame* frame)
{
	if (!frame)
		return false;
	*frame = {};
	if (!codecContext_)
		return false;
	av_frame_unref(decodedFrame_);
	if (!draining_) {
		const int status = avcodec_send_packet(codecContext_, nullptr);
		if (status < 0 && status != AVERROR_EOF)
			return false;
		draining_ = true;
	}
	return ReceiveFrame(frame);
}

} // namespace Kiki
