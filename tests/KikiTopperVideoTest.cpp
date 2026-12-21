// license:GPLv3+
#include "KikiTopperVideo.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// Only the pure conversion half runs headlessly; playback needs the decoder
// binary and VPX and is covered by the manual in-player checklist.
namespace Kiki {
void LPILog_CPP(const char*, int, unsigned int, const std::string&) { }
} // namespace Kiki

namespace {
void Check(bool condition, const char* message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}

struct Image {
	std::vector<uint8_t> y, u, v;
	int width, height;

	Image(int w, int h, uint8_t fillY, uint8_t fillU, uint8_t fillV)
		: y(static_cast<size_t>(w) * h, fillY),
		  u(static_cast<size_t>(w / 2) * (h / 2), fillU),
		  v(static_cast<size_t>(w / 2) * (h / 2), fillV),
		  width(w), height(h)
	{
	}
	std::vector<uint8_t> Convert() const
	{
		const uint8_t* planes[3] = { y.data(), u.data(), v.data() };
		const int strides[3] = { width, width / 2, width / 2 };
		std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
		Kiki::ConvertI420ToSrgb888(planes, strides, width, height, rgb.data());
		return rgb;
	}
};
} // namespace

int main()
{
	{
		const std::vector<uint8_t> black = Image(4, 4, 16, 128, 128).Convert();
		Check(black[0] == 0 && black[1] == 0 && black[2] == 0, "601 limited black");
		const std::vector<uint8_t> white = Image(4, 4, 235, 128, 128).Convert();
		Check(white[0] == 255 && white[1] == 255 && white[2] == 255, "601 limited white");
		const std::vector<uint8_t> gray = Image(4, 4, 126, 128, 128).Convert();
		Check(gray[0] == 128 && gray[1] == 128 && gray[2] == 128, "601 mid gray");
		const std::vector<uint8_t> red = Image(4, 4, 81, 90, 240).Convert();
		Check(red[0] == 255 && red[1] == 0 && red[2] == 0, "601 primary red clamps clean");
		const std::vector<uint8_t> blue = Image(4, 4, 41, 240, 110).Convert();
		Check(blue[2] > 220 && blue[0] < 30 && blue[1] < 30, "601 primary blue");
	}
	{
		// 720 lines selects BT.709; the same chroma then maps differently.
		Image tall601(2, 718, 100, 200, 100);
		Image tall709(2, 720, 100, 200, 100);
		const std::vector<uint8_t> rgb601 = tall601.Convert();
		const std::vector<uint8_t> rgb709 = tall709.Convert();
		Check(rgb601[2] != rgb709[2] || rgb601[1] != rgb709[1],
			"709 kicks in at 720 lines");
		const std::vector<uint8_t> white709 = Image(2, 720, 235, 128, 128).Convert();
		Check(white709[0] == 255 && white709[1] == 255 && white709[2] == 255,
			"709 limited white");
	}
	{
		// 4:2:0 chroma: each U/V sample covers a 2x2 block.
		Image image(4, 2, 126, 128, 128);
		image.u[0] = 240; // left 2x2 block gets strong blue chroma
		const std::vector<uint8_t> rgb = image.Convert();
		Check(rgb[2] > rgb[0], "left block picked up the chroma");
		Check(rgb[0 + 3] == rgb[0] && rgb[2 + 3] == rgb[2], "chroma shared within the block");
		const size_t right = 2 * 3;
		Check(rgb[right] == 128 && rgb[right + 2] == 128, "right block untouched");
		const size_t secondRow = static_cast<size_t>(4) * 3;
		Check(rgb[secondRow + 2] == rgb[2], "second row shares the block chroma");
	}
	std::puts("PASS topper video: I420 conversion in both matrices");
	return 0;
}
