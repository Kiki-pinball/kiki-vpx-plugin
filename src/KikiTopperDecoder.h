// license:GPLv3+
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace Kiki {

/* One H.264 session owned by a topper playback worker. Each input is a
 * complete Annex-B access unit; the supported topper format has no B frames.
 * No decoder selection or fallback occurs inside this interface. */
class TopperVideoDecoder {
public:
	virtual ~TopperVideoDecoder() = default;
	TopperVideoDecoder() = default;
	TopperVideoDecoder(const TopperVideoDecoder&) = delete;
	TopperVideoDecoder& operator=(const TopperVideoDecoder&) = delete;

	/* Visible I420 planes belong to the decoder until its next Decode, Flush,
	 * Reset or Close. Row padding is not part of the displayed picture. */
	struct Frame {
		const uint8_t* plane[3] = {};
		int stride[3] = {};
		int width = 0;
		int height = 0;
		bool ready = false;
	};

	virtual bool Open(const std::filesystem::path& pluginDirectory, std::string* error) = 0;
	virtual void Close() = 0;
	virtual bool IsOpen() const = 0;
	virtual bool Reset() = 0;
	virtual bool Decode(const uint8_t* data, size_t size, Frame* frame) = 0;
	virtual bool Flush(Frame* frame) = 0;
};

} // namespace Kiki
