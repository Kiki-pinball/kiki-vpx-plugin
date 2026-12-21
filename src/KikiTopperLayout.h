// license:GPLv3+
#pragma once

#include "plugins/VPXPlugin.h"
#include "KikiTopperScene.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Kiki {

/* One drawn LED of a topper. Mono lamps carry one factory-manual number and
 * a fixed color; RGB packages carry the manual numbers of their three
 * channel lamps, which the machine catalog splits into separate outputs. */
struct TopperLampSpot {
	int lamp = -1;
	int red = -1, green = -1, blue = -1;
	/* Position and glow radius normalized to the artwork: x and radius as a
	 * fraction of its width, y of its height. The layout carries no radius
	 * when the source file omits it, so the default lives here. */
	float x = 0.f, y = 0.f;
	float radius = 0.03f;
	uint8_t colorR = 255, colorG = 214, colorB = 170;
	std::string name;

	bool IsRgb() const { return lamp < 0; }
};

struct TopperLayout {
	int version = 1;
	std::string image;
	std::vector<TopperLampSpot> lamps;
};

/* Parses topper-layout.json (see the README's format notes). Strict about
 * the fields it understands, silent about unknown keys for forward-compatible
 * format extensions; a version above 1 parses but the caller draws the
 * artwork only. */
bool ParseTopperLayout(const std::string& jsonText, TopperLayout* out, std::string* error);

/* Tint and opacity for one lamp's glow quad from 0..255 output levels. The
 * color stays constant while the level drives the opacity, so a dimmed LED
 * fades instead of shifting hue. */
struct GlowDraw {
	float r = 0.f, g = 0.f, b = 0.f, alpha = 0.f;
};
GlowDraw GlowFromLevels(const TopperLampSpot& spot, int mono, int red, int green, int blue);

/* Radial white glow sprite, straight-alpha RGBA8 with a smootherstep
 * falloff, edge x edge pixels. */
void BuildGlowSprite(int edge, std::vector<uint8_t>* rgba);

/* Render-thread state for the layout source: the parsed layout, the artwork
 * texture and the shared glow sprite, cached per layout path with a failure
 * latch so a broken file logs once and then stays quiet. */
class TopperLayoutSession {
public:
	/* Returns 1 when it drew the topper, 0 when the window should fall back
	 * to VPX's other renderers. lampLevel maps a factory-manual lamp number
	 * to its current 0..255 output level. */
	int Render(VPXRenderContext2D* ctx, VPXPluginAPI* vpxApi,
		const std::filesystem::path& layoutPath, const std::function<int(int)>& lampLevel,
		const std::function<bool(const std::string&)>& contact = {}, int previewState = -1);
	/* Game end or plugin unload; safe to call repeatedly. */
	void Release(VPXPluginAPI* vpxApi);

private:
	bool EnsureLoaded(VPXPluginAPI* vpxApi, const std::filesystem::path& layoutPath);

	std::filesystem::path loadedPath_;
	bool loadFailed_ = false;
	bool versionNoticeLogged_ = false;
	TopperLayout layout_;
	TopperSceneSession scene_;
	VPXTexture artwork_ = nullptr;
	VPXTexture glow_ = nullptr;
	std::vector<uint8_t> glowPixels_;
};

} // namespace Kiki
