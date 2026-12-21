// license:GPLv3+
#include "KikiTopperLayout.h"

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>

// The parse and math halves are pure; session rendering needs VPX and the
// runtime and is covered by the manual in-player checklist.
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

bool ParseFails(const char* json, std::string* error)
{
	Kiki::TopperLayout layout;
	error->clear();
	const bool ok = Kiki::ParseTopperLayout(json, &layout, error);
	if (!ok)
		Check(!error->empty(), "failures carry an error message");
	return !ok;
}
} // namespace

int main()
{
	Kiki::TopperLayout layout;
	std::string error;
	Check(Kiki::ParseTopperLayout(
		"{\"version\": 1, \"profileId\": \"EXAMPLE_LE/1.00.0\", \"image\": \"topper.png\","
		" \"future\": {\"ignored\": true},"
		" \"lamps\": ["
		"  {\"lamp\": 225, \"x\": 0.25, \"y\": 0.5, \"color\": \"#FF9000\","
		"   \"name\": \"Back Left\", \"future\": 1},"
		"  {\"r\": 810, \"g\": 811, \"b\": 812, \"x\": 2.0, \"y\": -1.0, \"radius\": 0.1}]}",
		&layout, &error), error.c_str());
	Check(layout.version == 1 && layout.image == "topper.png", "header fields");
	Check(layout.lamps.size() == 2, "two lamp entries");
	const Kiki::TopperLampSpot& mono = layout.lamps[0];
	Check(!mono.IsRgb() && mono.lamp == 225 && mono.name == "Back Left", "mono identity");
	Check(mono.colorR == 0xFF && mono.colorG == 0x90 && mono.colorB == 0x00, "mono color");
	Check(mono.x == 0.25f && mono.y == 0.5f && mono.radius == 0.03f,
		"position kept, radius defaulted");
	const Kiki::TopperLampSpot& rgb = layout.lamps[1];
	Check(rgb.IsRgb() && rgb.red == 810 && rgb.green == 811 && rgb.blue == 812, "rgb identity");
	Check(rgb.x == 1.f && rgb.y == 0.f && rgb.radius == 0.1f, "coordinates clamped to 0..1");

	Check(Kiki::ParseTopperLayout("{\"image\": \"a.png\"}", &layout, &error),
		"lamps and version are optional");
	Check(layout.version == 1 && layout.lamps.empty(), "version defaults to 1");
	Check(Kiki::ParseTopperLayout("{\"version\": 2, \"image\": \"a.png\", \"lamps\": []}",
		&layout, &error) && layout.version == 2, "newer versions still parse");

	Check(ParseFails("[]", &error), "non-object document");
	Check(ParseFails("{\"version\": 1}", &error), "missing image");
	Check(ParseFails("{\"image\": \"\"}", &error), "empty image");
	Check(ParseFails("{\"image\": \"a.png\", \"lamps\": {}}", &error), "lamps not an array");
	Check(ParseFails("{\"image\": \"a.png\", \"lamps\": [{\"x\": 0, \"y\": 0}]}", &error),
		"entry without lamp ids");
	Check(ParseFails(
		"{\"image\": \"a.png\", \"lamps\": [{\"lamp\": 1, \"r\": 2, \"g\": 3, \"b\": 4,"
		" \"x\": 0, \"y\": 0}]}", &error), "entry with both mono and rgb ids");
	Check(ParseFails("{\"image\": \"a.png\", \"lamps\": [{\"lamp\": 1, \"x\": 0}]}", &error),
		"entry missing y");
	Check(ParseFails(
		"{\"image\": \"a.png\", \"lamps\": [{\"lamp\": 1, \"x\": 0, \"y\": 0,"
		" \"color\": \"red\"}]}", &error), "malformed color");
	Check(error.find("lamp entry 0") != std::string::npos, "errors name the entry");

	Kiki::TopperLampSpot monoSpot;
	monoSpot.lamp = 5;
	monoSpot.colorR = 200;
	monoSpot.colorG = 100;
	monoSpot.colorB = 50;
	const Kiki::GlowDraw off = Kiki::GlowFromLevels(monoSpot, 0, 0, 0, 0);
	Check(off.alpha == 0.f, "unlit mono lamp is transparent");
	const Kiki::GlowDraw half = Kiki::GlowFromLevels(monoSpot, 128, 0, 0, 0);
	Check(std::fabs(half.alpha - 128.f / 255.f) < 1e-6f, "mono level drives opacity");
	Check(std::fabs(half.r - 200.f / 255.f) < 1e-6f && std::fabs(half.b - 50.f / 255.f) < 1e-6f,
		"mono color stays constant while dimming");
	Kiki::TopperLampSpot rgbSpot;
	rgbSpot.red = 1;
	rgbSpot.green = 2;
	rgbSpot.blue = 3;
	const Kiki::GlowDraw tinted = Kiki::GlowFromLevels(rgbSpot, 0, 255, 64, 0);
	Check(tinted.r == 1.f && std::fabs(tinted.g - 64.f / 255.f) < 1e-6f && tinted.b == 0.f,
		"rgb channels become the tint");
	Check(tinted.alpha == 1.f, "rgb opacity follows the brightest channel");
	Check(Kiki::GlowFromLevels(rgbSpot, 0, -10, 300, 0).alpha == 1.f, "levels are clamped");

	std::vector<uint8_t> glow;
	Kiki::BuildGlowSprite(8, &glow);
	Check(glow.size() == 8u * 8u * 4u, "sprite size");
	auto alphaAt = [&](int x, int y) { return glow[(static_cast<size_t>(y) * 8 + x) * 4 + 3]; };
	Check(glow[0] == 255 && glow[1] == 255 && glow[2] == 255, "sprite is white");
	Check(alphaAt(3, 3) > 200, "center is opaque");
	Check(alphaAt(0, 0) == 0, "corner is transparent");
	Check(alphaAt(3, 3) >= alphaAt(1, 3) && alphaAt(1, 3) >= alphaAt(0, 3),
		"falloff is monotonic");

	std::puts("PASS topper layout: schema, glow math and sprite");
	return 0;
}
