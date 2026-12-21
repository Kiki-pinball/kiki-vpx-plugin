// license:GPLv3+
//
// The LED-topper source for VPX's Topper window: a JSON layout supplies the
// artwork and per-LED positions, and this draws the
// artwork with a tinted glow quad per lamp at its live output level. Glows
// use standard alpha blending (DrawImage has no additive mode), so
// overlapping glows saturate toward the brighter one instead of summing.

#include "KikiCommon.h"
#include "KikiJson.h"
#include "KikiTopperLayout.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <format>
#include <fstream>
#include <iterator>

namespace Kiki {

namespace {

constexpr int GLOW_SPRITE_EDGE = 128;

bool ParseColor(const std::string& text, uint8_t* r, uint8_t* g, uint8_t* b)
{
	if (text.size() != 7 || text[0] != '#')
		return false;
	uint32_t value = 0;
	for (size_t i = 1; i < 7; ++i) {
		const char c = text[i];
		value <<= 4;
		if (c >= '0' && c <= '9')
			value |= static_cast<uint32_t>(c - '0');
		else if (c >= 'a' && c <= 'f')
			value |= static_cast<uint32_t>(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			value |= static_cast<uint32_t>(c - 'A' + 10);
		else
			return false;
	}
	*r = static_cast<uint8_t>(value >> 16);
	*g = static_cast<uint8_t>((value >> 8) & 0xFF);
	*b = static_cast<uint8_t>(value & 0xFF);
	return true;
}

bool NumberField(const JsonValue& object, std::string_view key, double* out)
{
	const JsonValue* value = object.Find(key);
	if (!value || value->kind != JsonValue::Kind::Number)
		return false;
	*out = value->number;
	return true;
}

bool ParseLampSpot(const JsonValue& entry, size_t index, TopperLampSpot* out, std::string* error)
{
	auto fail = [&](const char* what) {
		if (error)
			*error = std::format("lamp entry {}: {}", index, what);
		return false;
	};
	if (entry.kind != JsonValue::Kind::Object)
		return fail("not an object");
	double mono = 0, red = 0, green = 0, blue = 0;
	const bool hasMono = NumberField(entry, "lamp", &mono);
	const bool hasRgb = NumberField(entry, "r", &red) && NumberField(entry, "g", &green) &&
		NumberField(entry, "b", &blue);
	if (hasMono == hasRgb)
		return fail("needs either a \"lamp\" number or all of \"r\", \"g\" and \"b\"");
	if (hasMono)
		out->lamp = static_cast<int>(mono);
	else {
		out->red = static_cast<int>(red);
		out->green = static_cast<int>(green);
		out->blue = static_cast<int>(blue);
	}
	double x = 0, y = 0;
	if (!NumberField(entry, "x", &x) || !NumberField(entry, "y", &y))
		return fail("needs numeric \"x\" and \"y\"");
	out->x = std::clamp(static_cast<float>(x), 0.f, 1.f);
	out->y = std::clamp(static_cast<float>(y), 0.f, 1.f);
	double radius = 0;
	if (NumberField(entry, "radius", &radius))
		out->radius = std::clamp(static_cast<float>(radius), 0.001f, 0.5f);
	if (const JsonValue* color = entry.Find("color")) {
		if (color->kind != JsonValue::Kind::String ||
			!ParseColor(color->text, &out->colorR, &out->colorG, &out->colorB))
			return fail("has a malformed \"color\" (expected \"#RRGGBB\")");
	}
	if (const JsonValue* name = entry.Find("name"); name && name->kind == JsonValue::Kind::String)
		out->name = name->text;
	return true;
}

} // namespace

bool ParseTopperLayout(const std::string& jsonText, TopperLayout* out, std::string* error)
{
	JsonValue document;
	if (!ParseJson(jsonText, &document, error))
		return false;
	if (document.kind != JsonValue::Kind::Object) {
		if (error)
			*error = "layout document is not an object";
		return false;
	}
	*out = TopperLayout {};
	double version = 1;
	NumberField(document, "version", &version);
	out->version = static_cast<int>(version);
	const JsonValue* image = document.Find("image");
	if (!image || image->kind != JsonValue::Kind::String || image->text.empty()) {
		if (error)
			*error = "layout needs a non-empty \"image\"";
		return false;
	}
	out->image = image->text;
	if (const JsonValue* lamps = document.Find("lamps")) {
		if (lamps->kind != JsonValue::Kind::Array) {
			if (error)
				*error = "\"lamps\" is not an array";
			return false;
		}
		for (size_t i = 0; i < lamps->items.size(); ++i) {
			TopperLampSpot spot;
			if (!ParseLampSpot(lamps->items[i], i, &spot, error))
				return false;
			out->lamps.push_back(std::move(spot));
		}
	}
	return true;
}

GlowDraw GlowFromLevels(const TopperLampSpot& spot, int mono, int red, int green, int blue)
{
	auto unit = [](int level) { return std::clamp(level, 0, 255) / 255.f; };
	GlowDraw draw;
	if (spot.IsRgb()) {
		draw.r = unit(red);
		draw.g = unit(green);
		draw.b = unit(blue);
		draw.alpha = std::max({ draw.r, draw.g, draw.b });
	} else {
		draw.r = spot.colorR / 255.f;
		draw.g = spot.colorG / 255.f;
		draw.b = spot.colorB / 255.f;
		draw.alpha = unit(mono);
	}
	return draw;
}

void BuildGlowSprite(int edge, std::vector<uint8_t>* rgba)
{
	rgba->assign(static_cast<size_t>(edge) * edge * 4u, 0);
	const float center = (edge - 1) * 0.5f;
	const float extent = edge * 0.5f;
	for (int y = 0; y < edge; ++y) {
		for (int x = 0; x < edge; ++x) {
			const float dx = (x - center) / extent;
			const float dy = (y - center) / extent;
			const float t = std::clamp(1.f - std::sqrt(dx * dx + dy * dy), 0.f, 1.f);
			const float falloff = t * t * t * (t * (t * 6.f - 15.f) + 10.f);
			uint8_t* pixel = rgba->data() + (static_cast<size_t>(y) * edge + x) * 4u;
			pixel[0] = pixel[1] = pixel[2] = 255;
			pixel[3] = static_cast<uint8_t>(falloff * 255.f + 0.5f);
		}
	}
}

bool TopperLayoutSession::EnsureLoaded(VPXPluginAPI* vpxApi, const std::filesystem::path& layoutPath)
{
	if (layoutPath == loadedPath_)
		return !loadFailed_;
	Release(vpxApi);
	loadedPath_ = layoutPath;
	loadFailed_ = true; // cleared on success; any early return stays latched
	std::ifstream input(layoutPath, std::ios::binary);
	if (!input) {
		LOGE(std::format("Kiki topper layout not found: {}", layoutPath.string()));
		return false;
	}
	const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
	std::string error;
	if (!ParseTopperLayout(text, &layout_, &error)) {
		LOGE(std::format("Kiki topper layout {}: {}", layoutPath.string(), error));
		return false;
	}
	if (layout_.version == 2) {
		if (!scene_.Load(vpxApi, layoutPath, text, &error)) {
			LOGE(std::format("Kiki topper scene {}: {}", layoutPath.string(), error));
			return false;
		}
		loadFailed_ = false;
		LOGI(std::format("Kiki photo topper {}", layoutPath.string()));
		return true;
	}
	std::filesystem::path imagePath;
	try {
		imagePath = std::filesystem::path(reinterpret_cast<const char8_t*>(layout_.image.c_str()));
		if (imagePath.is_relative())
			imagePath = layoutPath.parent_path() / imagePath;
	} catch (const std::exception&) {
		LOGE(std::format("Kiki topper layout {}: malformed image path", layoutPath.string()));
		return false;
	}
	std::ifstream imageInput(imagePath, std::ios::binary);
	if (!imageInput) {
		LOGE(std::format("Kiki topper artwork not found: {}", imagePath.string()));
		return false;
	}
	std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(imageInput)),
		std::istreambuf_iterator<char>());
	artwork_ = bytes.empty() ? nullptr
		: vpxApi->CreateTexture(bytes.data(), static_cast<int>(bytes.size()));
	if (!artwork_) {
		LOGE(std::format(
			"Kiki topper artwork could not be decoded (PNG, JPG or WebP expected): {}",
			imagePath.string()));
		return false;
	}
	if (layout_.version > 1 && !versionNoticeLogged_) {
		LOGW(std::format("Kiki topper layout {} is version {}; drawing the artwork only",
			layoutPath.string(), layout_.version));
		versionNoticeLogged_ = true;
	}
	BuildGlowSprite(GLOW_SPRITE_EDGE, &glowPixels_);
	loadFailed_ = false;
	LOGI(std::format("Kiki topper layout {} ({} lamps)", layoutPath.string(), layout_.lamps.size()));
	return true;
}

int TopperLayoutSession::Render(VPXRenderContext2D* ctx, VPXPluginAPI* vpxApi,
	const std::filesystem::path& layoutPath, const std::function<int(int)>& lampLevel,
	const std::function<bool(const std::string&)>& contact, int previewState)
{
	if (!EnsureLoaded(vpxApi, layoutPath))
		return 0;
	if (layout_.version == 2) {
		const double now = std::chrono::duration<double, std::milli>(
			std::chrono::steady_clock::now().time_since_epoch()).count();
		return scene_.Render(ctx, vpxApi, lampLevel, contact, now, previewState);
	}
	const VPXTextureInfo* info = vpxApi->GetTextureInfo(artwork_);
	if (!info || info->width == 0 || info->height == 0)
		return 0;
	const float imageWidth = static_cast<float>(info->width);
	const float imageHeight = static_cast<float>(info->height);
	ctx->srcWidth = imageWidth;
	ctx->srcHeight = imageHeight;
	ctx->DrawImage(ctx, artwork_, 1.f, 1.f, 1.f, 1.f,
		0.f, 0.f, imageWidth, imageHeight,
		0.f, 0.f, 0.f,
		0.f, 0.f, imageWidth, imageHeight);
	if (layout_.version > 1)
		return 1;
	if (!glow_ && !glowPixels_.empty())
		vpxApi->UpdateTexture(&glow_, GLOW_SPRITE_EDGE, GLOW_SPRITE_EDGE, VPXTEXFMT_sRGBA8,
			glowPixels_.data());
	if (!glow_)
		return 1;
	for (const TopperLampSpot& spot : layout_.lamps) {
		const GlowDraw draw = spot.IsRgb()
			? GlowFromLevels(spot, 0, lampLevel(spot.red), lampLevel(spot.green),
				lampLevel(spot.blue))
			: GlowFromLevels(spot, lampLevel(spot.lamp), 0, 0, 0);
		if (draw.alpha < 1.f / 255.f)
			continue;
		const float radius = spot.radius * imageWidth;
		ctx->DrawImage(ctx, glow_, draw.r, draw.g, draw.b, draw.alpha,
			0.f, 0.f, static_cast<float>(GLOW_SPRITE_EDGE), static_cast<float>(GLOW_SPRITE_EDGE),
			0.f, 0.f, 0.f,
			spot.x * imageWidth - radius, spot.y * imageHeight - radius,
			radius * 2.f, radius * 2.f);
	}
	return 1;
}

void TopperLayoutSession::Release(VPXPluginAPI* vpxApi)
{
	scene_.Release(vpxApi);
	if (vpxApi) {
		if (artwork_)
			vpxApi->DeleteTexture(artwork_);
		if (glow_)
			vpxApi->DeleteTexture(glow_);
	}
	artwork_ = nullptr;
	glow_ = nullptr;
	glowPixels_.clear();
	layout_ = TopperLayout {};
	loadedPath_.clear();
	loadFailed_ = false;
	versionNoticeLogged_ = false;
}

} // namespace Kiki
