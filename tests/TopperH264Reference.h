// license:GPLv3+
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace TopperTest {

struct PictureSignature {
	int width;
	int height;
	uint64_t planeHash;
	uint64_t rgbHash;
	bool operator==(const PictureSignature&) const = default;
};

inline uint64_t HashBytes(const std::vector<uint8_t>& bytes)
{
	uint64_t hash = UINT64_C(14695981039346656037);
	for (uint8_t value : bytes)
		hash = (hash ^ value) * UINT64_C(1099511628211);
	return hash;
}

/* Captured from OpenH264 2.6 on 2026-10-26 after the full-byte FFmpeg/OpenH264
 * fixture comparison passed. The encoded source is TopperH264Frames.h.
 * FNV-1a64 covers visible Y, U, V rows without padding, then the unchanged
 * topper sRGB conversion. Required tests need no Cisco binary; optional
 * reference tests still compare every decoded plane and RGB byte directly. */
inline constexpr std::array<PictureSignature, 8> referencePictures {{
	{ 64, 64, UINT64_C(0xf3d03341891f0851), UINT64_C(0xf61c0e030d483b19) },
	{ 64, 64, UINT64_C(0x2e2b7c414c8ca9e8), UINT64_C(0xec758c130ac3f7a9) },
	{ 64, 64, UINT64_C(0x98a59bef5bda4141), UINT64_C(0xf9fc3cd23330ac2b) },
	{ 64, 64, UINT64_C(0xbfd456ed754c9317), UINT64_C(0x07f6d35787d4b08a) },
	{ 64, 64, UINT64_C(0xd7b8631025bfd7a5), UINT64_C(0x7fd74799fb9b3329) },
	{ 64, 64, UINT64_C(0x9428e3a31be4a0c5), UINT64_C(0xfa4622bfc98ad4f5) },
	{ 64, 64, UINT64_C(0x54c073cb5d729572), UINT64_C(0x2b6ae5e694b8c65a) },
	{ 64, 64, UINT64_C(0x802f6cc3eadbfc84), UINT64_C(0x36c5c117bdf52c78) },
}};

} // namespace TopperTest
