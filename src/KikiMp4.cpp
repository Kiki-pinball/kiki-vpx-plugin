// license:GPLv3+
//
// Minimal ISO BMFF (MP4/MOV) demuxer for the topper video. It extracts the
// first AVC (avc1/avc3) video track's sample stream and SPS/PPS parameter
// sets so the H.264 decoder can consume Annex-B NALs. Only plain
// non-fragmented files are handled: a looping topper clip never needs
// fragmented movies, edit lists or multiple sample descriptions, and
// keeping the walk single-pass keeps failure modes easy to report.

#include "KikiMp4.h"

#include <cstring>
#include <format>
#include <utility>

namespace Kiki {

namespace {

/* Sample tables of a topper clip are tiny; a box larger than this is either
 * corrupt or not something this demuxer should buffer in memory. */
constexpr uint64_t boxSanityCap = 64ull * 1024 * 1024;

uint16_t ReadU16(const uint8_t* p)
{
	return uint16_t(uint32_t(p[0]) << 8 | p[1]);
}

uint32_t ReadU32(const uint8_t* p)
{
	return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

uint64_t ReadU64(const uint8_t* p)
{
	return uint64_t(ReadU32(p)) << 32 | ReadU32(p + 4);
}

bool Fail(std::string& error, std::string message)
{
	error = std::move(message);
	return false;
}

/* Millisecond conversion always works on absolute tick counts, never on
 * per-delta values, so rounding cannot accumulate drift across samples. */
uint64_t TicksToMs(uint64_t ticks, uint32_t timescale)
{
	return (ticks * 1000 + timescale / 2) / timescale;
}

int64_t SignedTicksToMs(int64_t ticks, uint32_t timescale)
{
	return ticks >= 0 ? int64_t(TicksToMs(uint64_t(ticks), timescale))
		: -int64_t(TicksToMs(uint64_t(-ticks), timescale));
}

struct Box {
	std::string type;
	const uint8_t* data = nullptr;
	size_t size = 0;
};

/* Iterates the child boxes of an in-memory byte range, handling the 32-bit,
 * 64-bit (size==1) and to-end-of-parent (size==0) header forms. */
class BoxScanner {
public:
	BoxScanner(const uint8_t* data, size_t size) : m_data(data), m_size(size) {}

	/* Returns 1 with a box, 0 at a clean end, -1 with `error` set when the
	 * next header is malformed. */
	int Next(Box* box, std::string& error)
	{
		if (m_offset == m_size)
			return 0;
		if (m_size - m_offset < 8) {
			Fail(error, "truncated box header");
			return -1;
		}
		uint64_t boxSize = ReadU32(m_data + m_offset);
		std::string type(reinterpret_cast<const char*>(m_data + m_offset + 4), 4);
		uint64_t headerSize = 8;
		if (boxSize == 1) {
			if (m_size - m_offset < 16) {
				Fail(error, std::format("box '{}' has a truncated largesize", type));
				return -1;
			}
			boxSize = ReadU64(m_data + m_offset + 8);
			headerSize = 16;
		} else if (boxSize == 0) {
			boxSize = m_size - m_offset;
		}
		if (boxSize < headerSize || boxSize > m_size - m_offset) {
			Fail(error, std::format("box '{}' has an invalid size", type));
			return -1;
		}
		box->type = std::move(type);
		box->data = m_data + m_offset + headerSize;
		box->size = size_t(boxSize - headerSize);
		m_offset += size_t(boxSize);
		return 1;
	}

private:
	const uint8_t* m_data;
	size_t m_size;
	size_t m_offset = 0;
};

/* Finds the first direct child of the given type. Returns false only on a
 * malformed header; `found` reports absence so optional boxes can be
 * treated as merely missing. */
bool FindChild(const Box& parent, const char* type, Box* out, bool* found, std::string& error)
{
	*found = false;
	BoxScanner scanner(parent.data, parent.size);
	Box child;
	int result = 0;
	while ((result = scanner.Next(&child, error)) > 0) {
		if (child.type == type) {
			*out = std::move(child);
			*found = true;
			return true;
		}
	}
	return result == 0;
}

bool RequireChild(const Box& parent, const char* type, Box* out, std::string& error)
{
	bool found = false;
	if (!FindChild(parent, type, out, &found, error))
		return false;
	if (!found)
		return Fail(error, std::format("video track is missing the '{}' box", type));
	return true;
}

bool ParseAvcC(const Box& avcC, Mp4Video* out, std::string& error)
{
	if (avcC.size < 7)
		return Fail(error, "malformed 'avcC' box");
	out->lengthSizeMinusOne = avcC.data[4] & 3;
	size_t offset = 5;
	uint32_t spsCount = avcC.data[offset++] & 0x1F;
	for (uint32_t i = 0; i < spsCount; ++i) {
		if (avcC.size - offset < 2)
			return Fail(error, "truncated 'avcC' box");
		uint16_t length = ReadU16(avcC.data + offset);
		offset += 2;
		if (avcC.size - offset < length)
			return Fail(error, "truncated 'avcC' box");
		out->sps.emplace_back(avcC.data + offset, avcC.data + offset + length);
		offset += length;
	}
	if (avcC.size - offset < 1)
		return Fail(error, "truncated 'avcC' box");
	uint32_t ppsCount = avcC.data[offset++];
	for (uint32_t i = 0; i < ppsCount; ++i) {
		if (avcC.size - offset < 2)
			return Fail(error, "truncated 'avcC' box");
		uint16_t length = ReadU16(avcC.data + offset);
		offset += 2;
		if (avcC.size - offset < length)
			return Fail(error, "truncated 'avcC' box");
		out->pps.emplace_back(avcC.data + offset, avcC.data + offset + length);
		offset += length;
	}
	return true;
}

bool ParseMdhdTimescale(const Box& mdia, uint32_t* timescale, std::string& error)
{
	Box mdhd;
	if (!RequireChild(mdia, "mdhd", &mdhd, error))
		return false;
	if (mdhd.size < 4)
		return Fail(error, "malformed 'mdhd' box");
	uint8_t version = mdhd.data[0];
	/* Version 1 widens the creation/modification times to 64 bits, pushing
	 * the timescale from offset 12 to 20. */
	size_t offset = version == 1 ? 20 : 12;
	if (version > 1 || mdhd.size < offset + 4)
		return Fail(error, "malformed 'mdhd' box");
	*timescale = ReadU32(mdhd.data + offset);
	if (*timescale == 0)
		return Fail(error, "'mdhd' timescale is zero");
	return true;
}

struct SttsRun {
	uint32_t count;
	uint32_t delta;
};

struct CttsRun {
	uint32_t count;
	int64_t offset;
};

struct StscRun {
	uint32_t firstChunk;
	uint32_t samplesPerChunk;
};

/* Checks that a full box holds `count` fixed-size entries after `headerSize`
 * payload bytes; the 64-bit product guards against a forged huge count. */
bool CheckEntries(const Box& box, uint64_t headerSize, uint64_t count, uint64_t entrySize,
	std::string& error)
{
	if (box.size < headerSize || (box.size - headerSize) / entrySize < count)
		return Fail(error, std::format("truncated '{}' box", box.type));
	return true;
}

bool ParseSampleTables(const Box& stbl, uint32_t timescale, uint64_t fileSize, Mp4Video* out,
	std::string& error)
{
	Box stts, stsz;
	if (!RequireChild(stbl, "stts", &stts, error) || !RequireChild(stbl, "stsz", &stsz, error))
		return false;

	if (stsz.size < 12)
		return Fail(error, "malformed 'stsz' box");
	uint32_t uniformSize = ReadU32(stsz.data + 4);
	uint32_t sampleCount = ReadU32(stsz.data + 8);
	if (sampleCount == 0)
		return Fail(error, "video track has zero samples");
	if (uniformSize == 0 && !CheckEntries(stsz, 12, sampleCount, 4, error))
		return false;

	if (stts.size < 8)
		return Fail(error, "malformed 'stts' box");
	uint32_t sttsCount = ReadU32(stts.data + 4);
	if (!CheckEntries(stts, 8, sttsCount, 8, error))
		return false;
	std::vector<SttsRun> sttsRuns(sttsCount);
	uint64_t sttsTotal = 0;
	for (uint32_t i = 0; i < sttsCount; ++i) {
		sttsRuns[i] = { ReadU32(stts.data + 8 + i * 8), ReadU32(stts.data + 12 + i * 8) };
		sttsTotal += sttsRuns[i].count;
	}
	/* Verify agreement before expanding any per-sample vector so a forged
	 * stsz count cannot drive a huge allocation. */
	if (sttsTotal != sampleCount)
		return Fail(error, "'stts' sample count does not match 'stsz'");

	Box ctts;
	bool haveCtts = false;
	if (!FindChild(stbl, "ctts", &ctts, &haveCtts, error))
		return false;
	std::vector<CttsRun> cttsRuns;
	if (haveCtts) {
		if (ctts.size < 8)
			return Fail(error, "malformed 'ctts' box");
		uint8_t version = ctts.data[0];
		if (version > 1)
			return Fail(error, "malformed 'ctts' box");
		uint32_t count = ReadU32(ctts.data + 4);
		if (!CheckEntries(ctts, 8, count, 8, error))
			return false;
		cttsRuns.resize(count);
		for (uint32_t i = 0; i < count; ++i) {
			uint32_t raw = ReadU32(ctts.data + 12 + i * 8);
			cttsRuns[i] = { ReadU32(ctts.data + 8 + i * 8),
				version == 1 ? int64_t(int32_t(raw)) : int64_t(raw) };
		}
	}

	Box stsc;
	if (!RequireChild(stbl, "stsc", &stsc, error))
		return false;
	if (stsc.size < 8)
		return Fail(error, "malformed 'stsc' box");
	uint32_t stscCount = ReadU32(stsc.data + 4);
	if (stscCount == 0)
		return Fail(error, "malformed 'stsc' box");
	if (!CheckEntries(stsc, 8, stscCount, 12, error))
		return false;
	std::vector<StscRun> stscRuns(stscCount);
	for (uint32_t i = 0; i < stscCount; ++i) {
		stscRuns[i] = { ReadU32(stsc.data + 8 + i * 12), ReadU32(stsc.data + 12 + i * 12) };
		if (stscRuns[i].samplesPerChunk == 0 || (i == 0 && stscRuns[i].firstChunk != 1)
			|| (i > 0 && stscRuns[i].firstChunk <= stscRuns[i - 1].firstChunk))
			return Fail(error, "malformed 'stsc' box");
	}

	Box chunkBox;
	bool haveStco = false;
	if (!FindChild(stbl, "stco", &chunkBox, &haveStco, error))
		return false;
	bool largeOffsets = false;
	if (!haveStco) {
		if (!FindChild(stbl, "co64", &chunkBox, &haveStco, error))
			return false;
		largeOffsets = true;
	}
	if (!haveStco)
		return Fail(error, "video track is missing the 'stco'/'co64' box");
	if (chunkBox.size < 8)
		return Fail(error, std::format("malformed '{}' box", chunkBox.type));
	uint32_t chunkCount = ReadU32(chunkBox.data + 4);
	if (!CheckEntries(chunkBox, 8, chunkCount, largeOffsets ? 8 : 4, error))
		return false;

	/* Expand decode times and composition offsets per sample up front so
	 * the chunk walk below stays a simple flat pass. */
	std::vector<uint64_t> decodeTicks;
	decodeTicks.reserve(sampleCount);
	uint64_t ticks = 0;
	for (const SttsRun& run : sttsRuns)
		for (uint32_t i = 0; i < run.count; ++i) {
			decodeTicks.push_back(ticks);
			ticks += run.delta;
		}
	std::vector<int64_t> compositionTicks(sampleCount, 0);
	if (haveCtts) {
		uint64_t sample = 0;
		for (const CttsRun& run : cttsRuns)
			for (uint32_t i = 0; i < run.count && sample < sampleCount; ++i)
				compositionTicks[sample++] = run.offset;
		if (sample < sampleCount)
			return Fail(error, "'ctts' does not cover all samples");
	}

	out->samples.reserve(sampleCount);
	size_t runIndex = 0;
	uint64_t sampleIndex = 0;
	for (uint32_t chunk = 0; chunk < chunkCount; ++chunk) {
		while (runIndex + 1 < stscRuns.size() && stscRuns[runIndex + 1].firstChunk <= chunk + 1)
			++runIndex;
		uint32_t samplesInChunk = stscRuns[runIndex].samplesPerChunk;
		if (sampleIndex + samplesInChunk > sampleCount)
			return Fail(error, "'stsc'/'stco' cover more samples than 'stsz'");
		uint64_t offset = largeOffsets ? ReadU64(chunkBox.data + 8 + chunk * 8)
			: ReadU32(chunkBox.data + 8 + chunk * 4);
		for (uint32_t i = 0; i < samplesInChunk; ++i, ++sampleIndex) {
			Mp4Sample sample;
			sample.fileOffset = offset;
			sample.size = uniformSize ? uniformSize
				: ReadU32(stsz.data + 12 + size_t(sampleIndex) * 4);
			sample.decodeTimeMs = TicksToMs(decodeTicks[size_t(sampleIndex)], timescale);
			sample.compositionOffsetMs =
				SignedTicksToMs(compositionTicks[size_t(sampleIndex)], timescale);
			if (sample.size > fileSize || sample.fileOffset > fileSize - sample.size)
				return Fail(error, "sample data extends beyond the file size");
			offset += sample.size;
			out->samples.push_back(sample);
		}
	}
	if (sampleIndex != sampleCount)
		return Fail(error, "'stsc'/'stco' cover fewer samples than 'stsz'");

	Box stss;
	bool haveStss = false;
	if (!FindChild(stbl, "stss", &stss, &haveStss, error))
		return false;
	if (haveStss) {
		if (stss.size < 8)
			return Fail(error, "malformed 'stss' box");
		uint32_t count = ReadU32(stss.data + 4);
		if (!CheckEntries(stss, 8, count, 4, error))
			return false;
		for (Mp4Sample& sample : out->samples)
			sample.syncSample = false;
		for (uint32_t i = 0; i < count; ++i) {
			uint32_t index = ReadU32(stss.data + 8 + i * 4);
			if (index == 0 || index > sampleCount)
				return Fail(error, "'stss' sample index out of range");
			out->samples[index - 1].syncSample = true;
		}
	}
	return true;
}

enum class TrakResult { skip, parsed, malformed };

TrakResult ParseTrak(const Box& trak, uint64_t fileSize, Mp4Video* out, std::string& error)
{
	Box mdia, hdlr;
	bool found = false;
	if (!FindChild(trak, "mdia", &mdia, &found, error))
		return TrakResult::malformed;
	if (!found)
		return TrakResult::skip;
	if (!FindChild(mdia, "hdlr", &hdlr, &found, error))
		return TrakResult::malformed;
	/* handler_type sits after the full-box header and pre_defined field. */
	if (!found || hdlr.size < 12 || std::memcmp(hdlr.data + 8, "vide", 4) != 0)
		return TrakResult::skip;

	Box minf, stbl, stsd;
	if (!RequireChild(mdia, "minf", &minf, error) || !RequireChild(minf, "stbl", &stbl, error)
		|| !RequireChild(stbl, "stsd", &stsd, error))
		return TrakResult::malformed;
	if (stsd.size < 8) {
		Fail(error, "malformed 'stsd' box");
		return TrakResult::malformed;
	}
	/* stsd payload: version/flags + entry_count, then sample entry boxes.
	 * Only an AVC entry qualifies; other codecs make the track skippable so
	 * a later AVC track can still win. */
	BoxScanner entries(stsd.data + 8, stsd.size - 8);
	Box entry;
	int result = 0;
	bool haveAvc = false;
	while ((result = entries.Next(&entry, error)) > 0)
		if (entry.type == "avc1" || entry.type == "avc3") {
			haveAvc = true;
			break;
		}
	if (result < 0)
		return TrakResult::malformed;
	if (!haveAvc)
		return TrakResult::skip;

	/* ISO 14496-12 VisualSampleEntry: 8 bytes SampleEntry fields, 16 bytes
	 * pre_defined/reserved, width/height, then 50 more fixed bytes before
	 * the child boxes start at offset 78. */
	if (entry.size < 78) {
		Fail(error, std::format("malformed '{}' sample entry", entry.type));
		return TrakResult::malformed;
	}
	out->width = ReadU16(entry.data + 24);
	out->height = ReadU16(entry.data + 26);
	Box entryChildren { entry.type, entry.data + 78, entry.size - 78 };
	Box avcC;
	if (!FindChild(entryChildren, "avcC", &avcC, &found, error))
		return TrakResult::malformed;
	if (!found) {
		Fail(error, std::format("'{}' sample entry has no 'avcC' configuration", entry.type));
		return TrakResult::malformed;
	}
	uint32_t timescale = 0;
	if (!ParseAvcC(avcC, out, error) || !ParseMdhdTimescale(mdia, &timescale, error)
		|| !ParseSampleTables(stbl, timescale, fileSize, out, error))
		return TrakResult::malformed;
	return TrakResult::parsed;
}

bool ParseImpl(const Mp4Reader& read, uint64_t fileSize, Mp4Video* out, std::string& error)
{
	/* Walk every top-level box first: moof can trail moov, and the demuxer
	 * must refuse fragmented files rather than play their first fragment. */
	uint64_t moovOffset = 0;
	uint64_t moovSize = 0;
	bool haveMoov = false;
	uint64_t offset = 0;
	while (offset < fileSize) {
		if (fileSize - offset < 8)
			return Fail(error, "truncated box header at end of file");
		uint8_t header[16];
		if (!read(offset, header, 8))
			return Fail(error, "read failed for a box header");
		uint64_t boxSize = ReadU32(header);
		std::string type(reinterpret_cast<const char*>(header) + 4, 4);
		uint64_t headerSize = 8;
		if (boxSize == 1) {
			if (fileSize - offset < 16 || !read(offset + 8, header + 8, 8))
				return Fail(error, std::format("box '{}' has a truncated largesize", type));
			boxSize = ReadU64(header + 8);
			headerSize = 16;
		} else if (boxSize == 0) {
			boxSize = fileSize - offset;
		}
		if (boxSize < headerSize || boxSize > fileSize - offset)
			return Fail(error, std::format("box '{}' extends beyond the file size", type));
		if (type == "moof")
			return Fail(error, "fragmented MP4 is not supported");
		if (type == "moov" && !haveMoov) {
			haveMoov = true;
			moovOffset = offset + headerSize;
			moovSize = boxSize - headerSize;
		}
		offset += boxSize;
	}
	if (!haveMoov)
		return Fail(error, "no 'moov' box found");
	if (moovSize > boxSanityCap)
		return Fail(error, "box 'moov' exceeds the 64 MiB sanity cap");
	std::vector<uint8_t> moov(static_cast<size_t>(moovSize), 0);
	if (moovSize != 0 && !read(moovOffset, moov.data(), moov.size()))
		return Fail(error, "read failed for the 'moov' box");

	Box moovBox { "moov", moov.data(), moov.size() };
	BoxScanner scanner(moovBox.data, moovBox.size);
	Box child;
	int result = 0;
	while ((result = scanner.Next(&child, error)) > 0) {
		if (child.type != "trak")
			continue;
		Mp4Video video;
		switch (ParseTrak(child, fileSize, &video, error)) {
		case TrakResult::parsed:
			*out = std::move(video);
			return true;
		case TrakResult::malformed:
			return false;
		case TrakResult::skip:
			break;
		}
	}
	if (result < 0)
		return false;
	return Fail(error, "no avc1/avc3 video track found; only H.264 video is supported");
}

} // namespace

bool ParseMp4Video(const Mp4Reader& read, uint64_t fileSize, Mp4Video* out, std::string* error)
{
	std::string reason;
	if (ParseImpl(read, fileSize, out, reason))
		return true;
	if (error)
		*error = std::move(reason);
	return false;
}

bool AvccToAnnexB(const uint8_t* data, size_t size, uint32_t lengthSizeMinusOne,
	std::vector<uint8_t>* out)
{
	if (lengthSizeMinusOne != 0 && lengthSizeMinusOne != 1 && lengthSizeMinusOne != 3)
		return false;
	size_t lengthSize = lengthSizeMinusOne + 1;
	size_t offset = 0;
	while (offset < size) {
		if (size - offset < lengthSize)
			return false;
		uint32_t nalSize = 0;
		for (size_t i = 0; i < lengthSize; ++i)
			nalSize = nalSize << 8 | data[offset + i];
		offset += lengthSize;
		if (nalSize == 0 || nalSize > size - offset)
			return false;
		static const uint8_t startCode[4] = { 0, 0, 0, 1 };
		out->insert(out->end(), startCode, startCode + 4);
		out->insert(out->end(), data + offset, data + offset + nalSize);
		offset += nalSize;
	}
	return true;
}

} // namespace Kiki
