// license:GPLv3+
#pragma once

#include "KikiMp4.h"
#include "TopperH264Frames.h"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

namespace TopperTest {

using Bytes = std::vector<uint8_t>;

inline void Require(bool condition, const char* message)
{
	if (!condition)
		throw std::runtime_error(message);
}

inline void Require(bool condition, const std::string& message)
{
	if (!condition)
		throw std::runtime_error(message);
}

inline void Append(Bytes& destination, const Bytes& bytes)
{
	destination.insert(destination.end(), bytes.begin(), bytes.end());
}

inline Bytes Join(std::initializer_list<Bytes> parts)
{
	Bytes result;
	for (const Bytes& part : parts)
		Append(result, part);
	return result;
}

inline Bytes BigEndian32(uint32_t value)
{
	return { uint8_t(value >> 24), uint8_t(value >> 16), uint8_t(value >> 8), uint8_t(value) };
}

inline Bytes Box(const char* name, const Bytes& payload)
{
	Bytes result = BigEndian32(static_cast<uint32_t>(payload.size() + 8));
	result.insert(result.end(), name, name + 4);
	Append(result, payload);
	return result;
}

inline Bytes FullBox(const char* name, const Bytes& payload)
{
	return Box(name, Join({ { 0, 0, 0, 0 }, payload }));
}

inline Bytes MakeMovie(uint32_t frameDurationMs = 20)
{
	const Bytes configuration = Join({ { 1, sequenceParameters[1], sequenceParameters[2],
		sequenceParameters[3], 0xff, 0xe1, 0, uint8_t(sequenceParameters.size()) },
		sequenceParameters, { 1, 0, uint8_t(pictureParameters.size()) }, pictureParameters });
	Bytes visualEntry(78, 0);
	visualEntry[7] = 1;
	visualEntry[25] = 64;
	visualEntry[27] = 64;
	Append(visualEntry, Box("avcC", configuration));
	const uint32_t sampleCount = static_cast<uint32_t>(pictureNals.size());
	Bytes sampleSizes;
	Bytes encodedSamples;
	for (const Bytes& picture : pictureNals) {
		const Bytes encodedSample = Join({ BigEndian32(static_cast<uint32_t>(picture.size())), picture });
		Append(sampleSizes, BigEndian32(static_cast<uint32_t>(encodedSample.size())));
		Append(encodedSamples, encodedSample);
	}
	const Bytes sampleTable = Box("stbl", Join({
		FullBox("stsd", Join({ BigEndian32(1), Box("avc1", visualEntry) })),
		FullBox("stts", Join({ BigEndian32(1), BigEndian32(sampleCount), BigEndian32(frameDurationMs) })),
		FullBox("stsc", Join({ BigEndian32(1), BigEndian32(1), BigEndian32(sampleCount), BigEndian32(1) })),
		FullBox("stsz", Join({ BigEndian32(0), BigEndian32(sampleCount), sampleSizes })),
		FullBox("stss", Join({ BigEndian32(1), BigEndian32(1) })),
		FullBox("stco", Join({ BigEndian32(1), BigEndian32(8) }))
	}));
	const Bytes mediaHeader = FullBox("mdhd", Join({ BigEndian32(0), BigEndian32(0),
		BigEndian32(1000), BigEndian32(sampleCount * frameDurationMs), { 0, 0, 0, 0 } }));
	const Bytes handler = FullBox("hdlr", Join({ BigEndian32(0), { 'v', 'i', 'd', 'e' }, Bytes(13, 0) }));
	return Join({ Box("mdat", encodedSamples), Box("moov", Box("trak", Box("mdia",
		Join({ mediaHeader, handler, Box("minf", sampleTable) })))) });
}

struct Clip {
	Bytes bytes;
	Kiki::Mp4Video video;
	std::vector<Bytes> packets;
};

inline Clip ReadClip(Bytes bytes)
{
	Clip clip;
	clip.bytes = std::move(bytes);
	const Kiki::Mp4Reader read = [&clip](uint64_t offset, void* destination, size_t byteCount) {
		if (offset > clip.bytes.size() || byteCount > clip.bytes.size() - offset)
			return false;
		std::memcpy(destination, clip.bytes.data() + offset, byteCount);
		return true;
	};
	std::string error;
	Require(Kiki::ParseMp4Video(read, clip.bytes.size(), &clip.video, &error), error);
	for (size_t sampleIndex = 0; sampleIndex < clip.video.samples.size(); ++sampleIndex) {
		const Kiki::Mp4Sample& sample = clip.video.samples[sampleIndex];
		Require(sample.compositionOffsetMs == 0, "topper parity requires a no-B-frame clip");
		Bytes packet;
		if (sampleIndex == 0) {
			for (const auto& parameters : clip.video.sps)
				Append(packet, Join({ { 0, 0, 0, 1 }, parameters }));
			for (const auto& parameters : clip.video.pps)
				Append(packet, Join({ { 0, 0, 0, 1 }, parameters }));
		}
		Require(Kiki::AvccToAnnexB(clip.bytes.data() + sample.fileOffset, sample.size,
			clip.video.lengthSizeMinusOne, &packet), "fixture AVCC conversion");
		clip.packets.push_back(std::move(packet));
	}
	return clip;
}

inline Clip ReadClip(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	Require(file.is_open(), "could not open supplied MP4 clip");
	return ReadClip(Bytes(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()));
}

} // namespace TopperTest
