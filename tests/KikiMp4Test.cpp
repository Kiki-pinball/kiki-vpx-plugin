// license:GPLv3+
//
// Headless test for the MP4 demuxer. Builds tiny valid (and deliberately
// broken) BMFF files in memory so no external fixtures are needed.

#include "KikiMp4.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

using Kiki::Mp4Video;

namespace {

using Bytes = std::vector<uint8_t>;

void Check(bool condition, const char* message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}

void Append(Bytes& out, const Bytes& more)
{
	out.insert(out.end(), more.begin(), more.end());
}

Bytes Cat(std::initializer_list<Bytes> parts)
{
	Bytes out;
	for (const Bytes& part : parts)
		Append(out, part);
	return out;
}

Bytes U16(uint32_t v)
{
	return { uint8_t(v >> 8), uint8_t(v) };
}

Bytes U32(uint32_t v)
{
	return { uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v) };
}

Bytes U64(uint64_t v)
{
	return Cat({ U32(uint32_t(v >> 32)), U32(uint32_t(v)) });
}

Bytes MakeBox(const char* type, const Bytes& payload)
{
	Bytes out = U32(uint32_t(payload.size() + 8));
	out.insert(out.end(), type, type + 4);
	Append(out, payload);
	return out;
}

Bytes FullBox(const char* type, uint8_t version, const Bytes& payload)
{
	return MakeBox(type, Cat({ { version, 0, 0, 0 }, payload }));
}

Bytes AvcC(const Bytes& sps, const Bytes& pps, uint8_t lengthSizeMinusOne)
{
	Bytes payload = { 1, 0x64, 0x00, 0x28, uint8_t(0xFC | lengthSizeMinusOne), 0xE1 };
	Append(payload, U16(uint32_t(sps.size())));
	Append(payload, sps);
	payload.push_back(1);
	Append(payload, U16(uint32_t(pps.size())));
	Append(payload, pps);
	return MakeBox("avcC", payload);
}

Bytes VisualSampleEntry(const char* type, uint16_t width, uint16_t height, const Bytes& children)
{
	/* ISO 14496-12 VisualSampleEntry: fixed 78 bytes before child boxes. */
	Bytes fields(78, 0);
	fields[7] = 1;					// data_reference_index
	fields[24] = uint8_t(width >> 8);
	fields[25] = uint8_t(width);
	fields[26] = uint8_t(height >> 8);
	fields[27] = uint8_t(height);
	fields[28] = 0x00; fields[29] = 0x48;		// horizresolution 72dpi
	fields[32] = 0x00; fields[33] = 0x48;		// vertresolution 72dpi
	fields[41] = 1;					// frame_count
	fields[75] = 24;				// depth
	fields[76] = fields[77] = 0xFF;			// pre_defined -1
	return MakeBox(type, Cat({ fields, children }));
}

Bytes Hdlr(const char* handler)
{
	Bytes payload = U32(0);				// pre_defined
	payload.insert(payload.end(), handler, handler + 4);
	Append(payload, Cat({ U32(0), U32(0), U32(0), { 0 } }));
	return FullBox("hdlr", 0, payload);
}

Bytes Mdhd(uint32_t timescale)
{
	return FullBox("mdhd", 0,
		Cat({ U32(0), U32(0), U32(timescale), U32(0), U16(0x55C4), U16(0) }));
}

Bytes Stts(std::initializer_list<std::pair<uint32_t, uint32_t>> runs)
{
	Bytes payload = U32(uint32_t(runs.size()));
	for (const auto& run : runs)
		Append(payload, Cat({ U32(run.first), U32(run.second) }));
	return FullBox("stts", 0, payload);
}

Bytes Ctts(uint8_t version, std::initializer_list<std::pair<uint32_t, int32_t>> runs)
{
	Bytes payload = U32(uint32_t(runs.size()));
	for (const auto& run : runs)
		Append(payload, Cat({ U32(run.first), U32(uint32_t(run.second)) }));
	return FullBox("ctts", version, payload);
}

Bytes Stsc(std::initializer_list<std::pair<uint32_t, uint32_t>> runs)
{
	Bytes payload = U32(uint32_t(runs.size()));
	for (const auto& run : runs)
		Append(payload, Cat({ U32(run.first), U32(run.second), U32(1) }));
	return FullBox("stsc", 0, payload);
}

Bytes Stsz(const std::vector<uint32_t>& sizes)
{
	Bytes payload = Cat({ U32(0), U32(uint32_t(sizes.size())) });
	for (uint32_t size : sizes)
		Append(payload, U32(size));
	return FullBox("stsz", 0, payload);
}

Bytes Stco(const std::vector<uint32_t>& offsets)
{
	Bytes payload = U32(uint32_t(offsets.size()));
	for (uint32_t offset : offsets)
		Append(payload, U32(offset));
	return FullBox("stco", 0, payload);
}

Bytes Co64(const std::vector<uint64_t>& offsets)
{
	Bytes payload = U32(uint32_t(offsets.size()));
	for (uint64_t offset : offsets)
		Append(payload, U64(offset));
	return FullBox("co64", 0, payload);
}

Bytes Stss(const std::vector<uint32_t>& samples)
{
	Bytes payload = U32(uint32_t(samples.size()));
	for (uint32_t sample : samples)
		Append(payload, U32(sample));
	return FullBox("stss", 0, payload);
}

Bytes VideoTrak(const Bytes& sampleEntry, uint32_t timescale, const Bytes& tables)
{
	Bytes stsd = FullBox("stsd", 0, Cat({ U32(1), sampleEntry }));
	Bytes stbl = MakeBox("stbl", Cat({ stsd, tables }));
	Bytes minf = MakeBox("minf", stbl);
	Bytes mdia = MakeBox("mdia", Cat({ Mdhd(timescale), Hdlr("vide"), minf }));
	return MakeBox("trak", mdia);
}

const Bytes testSps = { 0x67, 0x64, 0x00, 0x28, 0xAC, 0xD9, 0x40 };
const Bytes testPps = { 0x68, 0xEE, 0x3C, 0x80 };

Bytes AvcEntry()
{
	return VisualSampleEntry("avc1", 640, 360, AvcC(testSps, testPps, 3));
}

Bytes Ftyp()
{
	return MakeBox("ftyp",
		Cat({ { 'i', 's', 'o', 'm' }, U32(0x200), { 'i', 's', 'o', 'm', 'a', 'v', 'c', '1' } }));
}

bool Parse(const Bytes& file, Mp4Video* video, std::string* error)
{
	Kiki::Mp4Reader read = [&file](uint64_t offset, void* into, size_t size) {
		if (offset > file.size() || file.size() - offset < size)
			return false;
		std::memcpy(into, file.data() + offset, size);
		return true;
	};
	return Kiki::ParseMp4Video(read, file.size(), video, error);
}

void TestMinimalFile()
{
	Bytes ftyp = Ftyp();
	Bytes mdat = MakeBox("mdat", Bytes(60, 0xAB));
	uint32_t mdatPayload = uint32_t(ftyp.size()) + 8;
	Bytes tables = Cat({ Stts({ { 3, 40 } }), Stsc({ { 1, 3 } }), Stsz({ 10, 20, 30 }),
		Stco({ mdatPayload }) });
	Bytes file = Cat({ ftyp, mdat, MakeBox("moov", VideoTrak(AvcEntry(), 1000, tables)) });

	Mp4Video video;
	std::string error;
	Check(Parse(file, &video, &error), "minimal file parses");
	Check(video.width == 640 && video.height == 360, "width/height from the sample entry");
	Check(video.lengthSizeMinusOne == 3, "lengthSizeMinusOne from avcC");
	Check(video.sps.size() == 1 && video.sps[0] == testSps, "SPS bytes match");
	Check(video.pps.size() == 1 && video.pps[0] == testPps, "PPS bytes match");
	Check(video.samples.size() == 3, "three samples");
	const uint32_t sizes[3] = { 10, 20, 30 };
	const uint64_t offsets[3] = { mdatPayload, mdatPayload + 10u, mdatPayload + 30u };
	const uint64_t times[3] = { 0, 40, 80 };
	for (int i = 0; i < 3; ++i) {
		Check(video.samples[i].size == sizes[i], "sample size");
		Check(video.samples[i].fileOffset == offsets[i], "sample offset within the chunk");
		Check(video.samples[i].decodeTimeMs == times[i], "decode time in ms");
		Check(video.samples[i].compositionOffsetMs == 0, "no ctts means zero offset");
		Check(video.samples[i].syncSample, "no stss means all samples sync");
	}
	std::printf("PASS minimal MP4 parses with correct samples\n");
}

void TestCtts()
{
	Bytes ftyp = Ftyp();
	Bytes mdat = MakeBox("mdat", Bytes(60, 0));
	uint32_t mdatPayload = uint32_t(ftyp.size()) + 8;
	Bytes base = Cat({ Stts({ { 3, 40 } }), Stsc({ { 1, 3 } }), Stsz({ 10, 20, 30 }),
		Stco({ mdatPayload }) });

	Bytes v0 = Cat({ base, Ctts(0, { { 1, 0 }, { 1, 80 }, { 1, 40 } }) });
	Mp4Video video;
	std::string error;
	Check(Parse(Cat({ ftyp, mdat, MakeBox("moov", VideoTrak(AvcEntry(), 1000, v0)) }),
		&video, &error), "ctts v0 file parses");
	Check(video.samples[0].compositionOffsetMs == 0 && video.samples[1].compositionOffsetMs == 80
		&& video.samples[2].compositionOffsetMs == 40, "ctts v0 offsets applied");

	Bytes v1 = Cat({ base, Ctts(1, { { 1, 40 }, { 2, -40 } }) });
	video = {};
	Check(Parse(Cat({ ftyp, mdat, MakeBox("moov", VideoTrak(AvcEntry(), 1000, v1)) }),
		&video, &error), "ctts v1 file parses");
	Check(video.samples[0].compositionOffsetMs == 40 && video.samples[1].compositionOffsetMs == -40
		&& video.samples[2].compositionOffsetMs == -40, "ctts v1 negative offsets applied");
	std::printf("PASS ctts v0 and v1 composition offsets\n");
}

void TestStss()
{
	Bytes ftyp = Ftyp();
	Bytes mdat = MakeBox("mdat", Bytes(60, 0));
	uint32_t mdatPayload = uint32_t(ftyp.size()) + 8;
	Bytes tables = Cat({ Stts({ { 3, 40 } }), Stsc({ { 1, 3 } }), Stsz({ 10, 20, 30 }),
		Stco({ mdatPayload }), Stss({ 2 }) });
	Mp4Video video;
	std::string error;
	Check(Parse(Cat({ ftyp, mdat, MakeBox("moov", VideoTrak(AvcEntry(), 1000, tables)) }),
		&video, &error), "stss file parses");
	Check(!video.samples[0].syncSample && video.samples[1].syncSample
		&& !video.samples[2].syncSample, "stss marks only sample 2 sync");
	std::printf("PASS stss sync sample flags\n");
}

void TestTwoChunksCo64()
{
	Bytes ftyp = Ftyp();
	Bytes mdat = MakeBox("mdat", Bytes(300, 0));
	Bytes tables = Cat({ Stts({ { 4, 40 } }), Stsc({ { 1, 1 }, { 2, 3 } }),
		Stsz({ 10, 10, 10, 10 }), Co64({ 100, 200 }) });
	Mp4Video video;
	std::string error;
	Check(Parse(Cat({ ftyp, mdat, MakeBox("moov", VideoTrak(AvcEntry(), 1000, tables)) }),
		&video, &error), "two-chunk co64 file parses");
	Check(video.samples.size() == 4, "four samples across two chunks");
	const uint64_t offsets[4] = { 100, 200, 210, 220 };
	for (int i = 0; i < 4; ++i)
		Check(video.samples[i].fileOffset == offsets[i], "per-sample offsets across chunks");
	std::printf("PASS stsc runs across two co64 chunks\n");
}

void TestFragmentedFails()
{
	Bytes file = Cat({ Ftyp(), MakeBox("moof", {}) });
	Mp4Video video;
	std::string error;
	Check(!Parse(file, &video, &error), "moof file rejected");
	Check(error.find("fragmented") != std::string::npos, "error mentions fragmented");
	std::printf("PASS fragmented MP4 rejected: %s\n", error.c_str());
}

void TestHevcOnlyFails()
{
	Bytes entry = VisualSampleEntry("hvc1", 640, 360, {});
	Bytes file = Cat({ Ftyp(), MakeBox("moov", VideoTrak(entry, 1000, {})) });
	Mp4Video video;
	std::string error;
	Check(!Parse(file, &video, &error), "hvc1-only file rejected");
	Check(error.find("H.264") != std::string::npos, "error mentions H.264");
	std::printf("PASS hvc1-only track rejected: %s\n", error.c_str());
}

void TestMalformedFails()
{
	/* A moov whose declared size runs past the end of the file. */
	Bytes truncated = Cat({ Ftyp(), U32(100), { 'm', 'o', 'o', 'v' } });
	Mp4Video video;
	std::string error;
	Check(!Parse(truncated, &video, &error), "truncated box rejected");
	Check(error.find("moov") != std::string::npos, "error names the truncated box");
	std::printf("PASS truncated box rejected: %s\n", error.c_str());

	/* stts describes 2 samples but stsz lists 3. */
	Bytes ftyp = Ftyp();
	Bytes mdat = MakeBox("mdat", Bytes(60, 0));
	uint32_t mdatPayload = uint32_t(ftyp.size()) + 8;
	Bytes tables = Cat({ Stts({ { 2, 40 } }), Stsc({ { 1, 3 } }), Stsz({ 10, 20, 30 }),
		Stco({ mdatPayload }) });
	error.clear();
	Check(!Parse(Cat({ ftyp, mdat, MakeBox("moov", VideoTrak(AvcEntry(), 1000, tables)) }),
		&video, &error), "stts/stsz mismatch rejected");
	Check(error.find("stts") != std::string::npos, "error names stts");
	std::printf("PASS inconsistent sample tables rejected: %s\n", error.c_str());

	/* stsc has no entries while stco declares a chunk. */
	tables = Cat({ Stts({ { 3, 40 } }), Stsc({}), Stsz({ 10, 20, 30 }), Stco({ mdatPayload }) });
	error.clear();
	Check(!Parse(Cat({ ftyp, mdat, MakeBox("moov", VideoTrak(AvcEntry(), 1000, tables)) }),
		&video, &error), "empty stsc rejected");
	Check(error.find("stsc") != std::string::npos, "error names stsc");
	std::printf("PASS empty stsc rejected: %s\n", error.c_str());
}

void TestAvccToAnnexB()
{
	std::vector<uint8_t> out;
	const uint8_t four[] = { 0, 0, 0, 2, 0xAA, 0xBB, 0, 0, 0, 1, 0xCC };
	Check(Kiki::AvccToAnnexB(four, sizeof(four), 3, &out), "4-byte lengths convert");
	const uint8_t fourExpected[] = { 0, 0, 0, 1, 0xAA, 0xBB, 0, 0, 0, 1, 0xCC };
	Check(out.size() == sizeof(fourExpected)
		&& std::memcmp(out.data(), fourExpected, out.size()) == 0,
		"start codes inserted before each NAL");

	out.clear();
	const uint8_t two[] = { 0, 3, 0xDD, 0xEE, 0xFF };
	Check(Kiki::AvccToAnnexB(two, sizeof(two), 1, &out), "2-byte lengths convert");
	const uint8_t twoExpected[] = { 0, 0, 0, 1, 0xDD, 0xEE, 0xFF };
	Check(out.size() == sizeof(twoExpected)
		&& std::memcmp(out.data(), twoExpected, out.size()) == 0, "2-byte length payload");

	out.clear();
	const uint8_t short1[] = { 0, 0, 0, 5, 0xAA };
	Check(!Kiki::AvccToAnnexB(short1, sizeof(short1), 3, &out), "truncated NAL rejected");
	const uint8_t zero[] = { 0, 0, 0, 0 };
	Check(!Kiki::AvccToAnnexB(zero, sizeof(zero), 3, &out), "zero-length NAL rejected");
	Check(!Kiki::AvccToAnnexB(four, sizeof(four), 2, &out), "lengthSizeMinusOne 2 rejected");
	std::printf("PASS AVCC to Annex-B conversion\n");
}

void TestLargesizeAndToEof()
{
	Bytes ftyp = Ftyp();
	Bytes mdat = MakeBox("mdat", Bytes(60, 0));
	uint32_t mdatPayload = uint32_t(ftyp.size()) + 8;
	Bytes tables = Cat({ Stts({ { 3, 40 } }), Stsc({ { 1, 3 } }), Stsz({ 10, 20, 30 }),
		Stco({ mdatPayload }) });
	Bytes trak = VideoTrak(AvcEntry(), 1000, tables);

	/* moov with a 64-bit largesize header. */
	Bytes large = Cat({ U32(1), { 'm', 'o', 'o', 'v' }, U64(trak.size() + 16), trak });
	Mp4Video video;
	std::string error;
	Check(Parse(Cat({ ftyp, mdat, large }), &video, &error), "largesize moov parses");
	Check(video.samples.size() == 3, "largesize moov yields samples");

	/* Final moov with size==0, running to end of file. */
	Bytes toEof = MakeBox("moov", trak);
	toEof[0] = toEof[1] = toEof[2] = toEof[3] = 0;
	video = {};
	Check(Parse(Cat({ ftyp, mdat, toEof }), &video, &error), "size==0 moov parses");
	Check(video.samples.size() == 3, "size==0 moov yields samples");
	std::printf("PASS largesize and to-end-of-file boxes\n");
}

void TestTimescaleRounding()
{
	/* 29.97 fps: delta 3003 at timescale 90000. The contract is that decode
	 * times convert absolute tick counts per sample (round to nearest), so
	 * rounding never drifts however long the clip runs. */
	Bytes ftyp = Ftyp();
	Bytes mdat = MakeBox("mdat", Bytes(5, 0));
	uint32_t mdatPayload = uint32_t(ftyp.size()) + 8;
	Bytes tables = Cat({ Stts({ { 5, 3003 } }), Stsc({ { 1, 5 } }), Stsz({ 1, 1, 1, 1, 1 }),
		Stco({ mdatPayload }) });
	Mp4Video video;
	std::string error;
	Check(Parse(Cat({ ftyp, mdat, MakeBox("moov", VideoTrak(AvcEntry(), 90000, tables)) }),
		&video, &error), "90000 timescale file parses");
	for (uint64_t i = 0; i < 5; ++i) {
		uint64_t ticks = i * 3003;
		uint64_t expected = (ticks * 1000 + 45000) / 90000;
		Check(video.samples[size_t(i)].decodeTimeMs == expected,
			"decode time rounds absolute ticks to nearest ms");
	}
	std::printf("PASS 90 kHz timescale rounding without drift\n");
}

} // namespace

int main()
{
	TestMinimalFile();
	TestCtts();
	TestStss();
	TestTwoChunksCo64();
	TestFragmentedFails();
	TestHevcOnlyFails();
	TestMalformedFails();
	TestAvccToAnnexB();
	TestLargesizeAndToEof();
	TestTimescaleRounding();
	std::printf("PASS KikiMp4Test\n");
	return 0;
}
