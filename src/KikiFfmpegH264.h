// license:GPLv3+
#pragma once

#include "KikiTopperDecoder.h"

struct AVCodecContext;
struct AVFrame;
struct AVPacket;

namespace Kiki {

/* Uses the same pinned FFmpeg build as the runtime. The plugin keeps its
 * existing demuxer and color conversion; this adapter only decodes I420. */
class FfmpegH264Decoder final : public TopperVideoDecoder {
public:
	~FfmpegH264Decoder() override;
	bool Open(const std::filesystem::path& pluginDirectory, std::string* error) override;
	void Close() override;
	bool IsOpen() const override { return codecContext_ != nullptr; }
	bool Reset() override;
	bool Decode(const uint8_t* data, size_t size, Frame* frame) override;
	bool Flush(Frame* frame) override;

private:
	bool ReceiveFrame(Frame* frame);
	AVCodecContext* codecContext_ = nullptr;
	AVFrame* decodedFrame_ = nullptr;
	AVPacket* inputPacket_ = nullptr;
	bool draining_ = false;
};

} // namespace Kiki
