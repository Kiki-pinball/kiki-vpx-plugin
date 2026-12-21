// license:GPLv3+
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Kiki {

/* Byte source for the demuxer so tests can feed in-memory data. Reads
 * `size` bytes at absolute `offset` into `into`; returns false on a short
 * or failed read. */
using Mp4Reader = std::function<bool(uint64_t offset, void* into, size_t size)>;

struct Mp4Sample {
	uint64_t fileOffset = 0;
	uint32_t size = 0;
	/* Decode timestamp and the ctts composition offset, both already
	 * converted from track timescale units to milliseconds. */
	uint64_t decodeTimeMs = 0;
	int64_t compositionOffsetMs = 0;
	/* From stss; every sample is a sync sample when the box is absent. */
	bool syncSample = true;
};

struct Mp4Video {
	uint32_t width = 0;
	uint32_t height = 0;
	/* avcC NAL length field size minus one (0, 1 or 3), for AvccToAnnexB. */
	uint32_t lengthSizeMinusOne = 3;
	std::vector<std::vector<uint8_t>> sps;
	std::vector<std::vector<uint8_t>> pps;
	/* Samples in decode order; presentation time is decodeTimeMs +
	 * compositionOffsetMs. */
	std::vector<Mp4Sample> samples;
};

/* Parses the first AVC (avc1/avc3) video track of a non-fragmented MP4/MOV.
 * All reads are bounded by fileSize. Returns false with a one-line reason
 * for fragmented files (moof present), files without an AVC track, a
 * missing/malformed avcC, or malformed/truncated boxes. */
bool ParseMp4Video(const Mp4Reader& read, uint64_t fileSize, Mp4Video* out, std::string* error);

/* Rewrites one sample's AVCC length-prefixed payload into Annex-B
 * start-code form appended to *out; returns false on malformed lengths. */
bool AvccToAnnexB(const uint8_t* data, size_t size, uint32_t lengthSizeMinusOne,
	std::vector<uint8_t>* out);

} // namespace Kiki
