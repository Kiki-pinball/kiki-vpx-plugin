// license:GPLv3+
#include "KikiDisplayRegions.h"
#include "KikiScoreView.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static void Check(bool value, const char* message)
{
	if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static void CheckScoreView()
{
	using Kiki::ScoreViewBuffer;
	const auto size = ScoreViewBuffer::Size(1360, 768);
	Check(size.width * 9 == size.height * 16, "stock Nixie LCD layout matches exactly");
	ScoreViewBuffer panel;
	std::vector<uint8_t> frame(1360 * 768 * 3);
	for (size_t i = 0; i < frame.size(); ++i) frame[i] = uint8_t(1 + i % 251);
	panel.Prepare(1360, 768, frame);
	panel.Publish();
	const auto* first = panel.Pixels(frame);
	for (size_t y = 0; y < size.height; ++y) {
		const auto* row = first + y * size.width * 3;
		if (y >= 3 && y < 771)
			Check(!std::memcmp(row + 8 * 3, frame.data() + (y - 3) * 1360 * 3, 1360 * 3), "all panel pixels preserved");
		for (size_t x = 0; x < size.width; ++x)
			if (y < 3 || y >= 771 || x < 8 || x >= 1368)
				Check(!(row[x*3] | row[x*3+1] | row[x*3+2]), "black LCD border");
	}
	Check(first == panel.Pixels(frame), "reuse unchanged frame");
	const auto offset = (3 * size.width + 8) * 3;
	for (int i = 90; i <= 99; ++i) {
		frame[0] = uint8_t(i);
		panel.Prepare(1360, 768, frame);
		panel.Publish();
		Check(first[offset] == 1, "producer never overwrites stalled consumer");
	}
	const auto* next = panel.Pixels(frame);
	Check(first[offset] == 1 && next[offset] == 99, "prior frame survives next update");
	for (const auto native : {ScoreViewBuffer::Dimensions{1920,1080}, {1280,720}, {128,32}, {800,480}}) {
		const auto out = ScoreViewBuffer::Size(native.width, native.height);
		panel.Prepare(native.width, native.height, frame);
		panel.Publish();
		Check(out.width == native.width && out.height == native.height &&
			panel.Pixels(frame) == frame.data(), "other panels unchanged");
	}
}

int main()
{
	CheckScoreView();
	Kiki::DisplayRegions regions;
	std::string error;
	const std::string config = R"({"version":1,"source":3,"size":[8,6],"regions":[
		{"id":100,"rect":[2,1,3,2]},{"id":101,"rect":[7,5,1,1]}]})";
	Check(regions.Configure(config, &error), "accept table-authored regions");
	Check(!regions.Ready() && regions.Frame(100) == nullptr, "no fabricated frame before source arrives");
	std::vector<uint8_t> pixels(8*6*3);
	for (size_t pixel = 0; pixel < 48; ++pixel) {
		pixels[pixel*3] = uint8_t(pixel % 8);
		pixels[pixel*3+1] = uint8_t(pixel / 8);
		pixels[pixel*3+2] = uint8_t(pixel);
	}
	Check(!regions.Publish(1, 8, 6, pixels), "main display cannot feed projector regions");
	Check(regions.Publish(3, 8, 6, pixels), "publish source");
	const auto* first = regions.Frame(100);
	const auto sequence = regions.Sequence();
	const std::vector<uint8_t> expected {2,1,10, 3,1,11, 4,1,12, 2,2,18, 3,2,19, 4,2,20};
	Check(std::vector<uint8_t>(first, first+18) == expected, "crop exact rows with top-left origin and RGB order");
	Check(regions.Frame(101)[0] == 7 && regions.Frame(101)[1] == 5, "last source pixel is addressable");
	Check(regions.Frame(163) == nullptr, "unknown ID is absent");
	std::fill(pixels.begin(), pixels.end(), 42);
	Check(regions.Publish(3, 8, 6, pixels), "publish changed frame");
	Check(regions.Sequence() != sequence && regions.Frame(100)[0] == 42 && regions.Frame(101)[0] == 42,
		"regions advance together");
	Check(std::vector<uint8_t>(first, first+18) == expected, "prior frame stays alive through next publication");
	Check(!regions.Publish(3, 9, 6, pixels) && !regions.Ready() && !regions.Frame(100),
		"dimension mismatch hides stale pixels");
	Check(!regions.Publish(3, 8, 6, std::span(pixels).first(143)), "reject truncated source");
	Check(regions.Publish(3, 8, 6, pixels), "source can recover");
	regions.Reset();
	Check(!regions.Frame(100) && regions.Definitions().size() == 2, "restart clears frames but retains authored definitions");
	for (const auto& bad : {
		R"({"version":1,"source":2,"size":[8,6],"regions":[{"id":100,"rect":[0,0,1,1]}]})",
		R"({"version":1,"source":3,"size":[8,6],"regions":[{"id":3,"rect":[0,0,1,1]}]})",
		R"({"version":1,"source":3,"size":[8,6],"regions":[{"id":100,"rect":[7,5,2,1]}]})",
		R"({"version":1,"source":3,"size":[8,6],"regions":[{"id":100,"rect":[0,0,0,1]}]})",
		R"({"version":1,"source":3,"size":[8,6],"regions":[{"id":100,"rect":[-1,0,1,1]}]})",
		R"({"version":1,"source":3,"size":[8,6],"regions":[{"id":100,"rect":[0.5,0,1,1]}]})",
		R"({"version":1,"source":3,"size":[8,6],"regions":[{"id":100,"rect":[0,0,1,1]},{"id":100,"rect":[1,1,1,1]}]})",
		R"({"version":1,"source":3,"size":[8192,8192],"regions":[{"id":100,"rect":[0,0,8192,8192]}]})"
	}) {
		Check(!regions.Configure(bad, &error), "reject malformed definition");
		Check(regions.Definitions().size() == 2, "invalid replacement is atomic");
	}
	Check(regions.Configure("", &error) && regions.Definitions().empty(), "next table can clear configuration");
	Check(regions.Configure(R"({"version":1,"source":1,"size":[8,6],"regions":[{"id":163,"rect":[0,0,8,6]}]})", &error),
		"main RGB display and final reserved ID are supported");
	Check(!regions.Publish(3, 8, 6, pixels) && regions.Publish(1, 8, 6, pixels),
		"main-display regions use only the selected source");
	Check(std::vector<uint8_t>(regions.Frame(163), regions.Frame(163) + pixels.size()) == pixels,
		"full native rectangle preserves the last row and column");
	const auto map = [&](const char* corners) {
		return regions.Configure(std::string(R"({"version":1,"source":3,"size":[4,4],"regions":[{"id":100,"size":[3,3],"quad":)") + corners + "}]}", &error);
	};
	std::vector<uint8_t> grid(4*4*3);
	for (unsigned y = 0; y < 4; ++y)
		for (unsigned x = 0; x < 4; ++x) {
			grid[(y*4+x)*3] = uint8_t(x*20);
			grid[(y*4+x)*3+1] = uint8_t(y*30);
		}
	Check(map("[0,0,3,0,3,3,0,3]") && regions.Publish(3, 4, 4, grid), "map full source including final pixel centres");
	Check(regions.Frame(100)[12] == 30 && regions.Frame(100)[13] == 45 && regions.Frame(100)[24] == 60,
		"bilinear centre interpolation and far edge are correct");
	Check(map("[1,0,2,0,3,3,0,3]") && regions.Publish(3, 4, 4, grid), "rectify a perspective trapezoid");
	Check(regions.Frame(100)[12] == 30 && regions.Frame(100)[13] == 23,
		"perspective centre differs from a linear stretch");
	Check(map("[3,0,0,0,0,3,3,3]") && regions.Publish(3, 4, 4, grid) && regions.Frame(100)[0] == 60,
		"authored corner order can mirror a surface");
	for (const char* corners : {"[0,0,3,3,3,0,0,3]", "[0,0,0,0,3,3,0,3]", "[-1,0,3,0,3,3,0,3]", "[0,0,4,0,4,3,0,3]"})
		Check(!map(corners) && regions.Frame(100)[0] == 60, "invalid quad does not disturb current pixels");
	std::puts("display region tests passed");
}
