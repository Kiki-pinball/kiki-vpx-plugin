// license:GPLv3+
#include "KikiTopperScene.h"
#include "KikiJson.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

namespace Kiki {
namespace {
bool Rect(const JsonValue& object, const char* key, TopperPhotoRect* result)
{
	const auto* value = object.Find(key);
	if (!value || value->kind != JsonValue::Kind::Array || value->items.size() != 4)
		return false;
	float parts[4];
	for (size_t index = 0; index < 4; ++index) {
		const auto& part = value->items[index];
		if (part.kind != JsonValue::Kind::Number || !std::isfinite(part.number)) return false;
		parts[index] = static_cast<float>(part.number);
	}
	if (parts[0] < 0 || parts[1] < 0 || parts[2] <= 0 || parts[3] <= 0 ||
		parts[0] + parts[2] > 1.00001f || parts[1] + parts[3] > 1.00001f) return false;
	*result = { parts[0], parts[1], parts[2], parts[3] };
	return true;
}
bool String(const JsonValue& object, const char* key, std::string* out)
{
	const auto* value = object.Find(key);
	if (!value || value->kind != JsonValue::Kind::String || value->text.empty()) return false;
	*out = value->text;
	return true;
}
VPXTexture ReadTexture(VPXPluginAPI* api, const std::filesystem::path& root, const std::string& name)
{
	const auto path = root / std::filesystem::path(reinterpret_cast<const char8_t*>(name.c_str()));
	std::ifstream file(path, std::ios::binary | std::ios::ate);
	const auto size = file.tellg();
	if (size <= 0 || size > 256 * 1024 * 1024) return nullptr;
	std::vector<uint8_t> bytes(static_cast<size_t>(size));
	file.seekg(0);
	if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) return nullptr;
	return api->CreateTexture(bytes.data(), static_cast<int>(bytes.size()));
}
void Draw(VPXRenderContext2D* ctx, VPXPluginAPI* api, VPXTexture texture,
	float alpha, float red, float green, float blue, float x, float y, float width, float height)
{
	const auto* info = api->GetTextureInfo(texture);
	if (!info || alpha <= 0) return;
	ctx->DrawImage(ctx, texture, red, green, blue, alpha,
		0, 0, static_cast<float>(info->width), static_cast<float>(info->height),
		0, 0, 0, x, y, width, height);
}
float Smooth(float value)
{
	value = std::clamp(value, 0.f, 1.f);
	return value * value * (3.f - 2.f * value);
}
} // namespace

bool ParseTopperScene(const std::string& text, TopperSceneDefinition* out, std::string* error)
{
	JsonValue document;
	if (!ParseJson(text, &document, error)) return false;
	auto fail = [&](const char* message) { if (error) *error = message; return false; };
	*out = {};
	if (document.kind != JsonValue::Kind::Object || !String(document, "image", &out->image) ||
		!Rect(document, "crop", &out->crop) || !String(document, "closedSwitch", &out->closedSwitch))
		return fail("photo scene needs image, crop [x,y,w,h], and closedSwitch");
	if (const auto* width = document.Find("width")) {
		if (width->kind != JsonValue::Kind::Number || !std::isfinite(width->number) ||
			width->number < 256 || width->number > 4096 || std::floor(width->number) != width->number)
			return fail("photo scene width must be an integer from 256 to 4096");
		out->width = static_cast<int>(width->number);
	}
	if (const auto* darkening = document.Find("lightDarkening")) {
		if (darkening->kind != JsonValue::Kind::Number || !std::isfinite(darkening->number) ||
			darkening->number < 0 || darkening->number > 1) return fail("lightDarkening must be 0..1");
		out->lightDarkening = float(darkening->number);
	}
	if (const auto* duration = document.Find("transitionMs")) {
		if (duration->kind != JsonValue::Kind::Number || !std::isfinite(duration->number) ||
			duration->number < 50 || duration->number > 2000) return fail("transitionMs must be 50..2000");
		out->transitionMs = static_cast<float>(duration->number);
	}
	if (const auto* states = document.Find("states")) {
		if (states->kind != JsonValue::Kind::Array || states->items.size() > 16)
			return fail("states must be an array of at most 16 entries");
		for (const auto& entry : states->items) {
			TopperPhotoState state;
			if (!String(entry, "image", &state.image) || !String(entry, "switch", &state.switchId) ||
				!Rect(entry, "source", &state.source) || !Rect(entry, "destination", &state.destination))
				return fail("state needs image, switch, source and destination rectangles");
			if (state.switchId == out->closedSwitch || std::any_of(out->states.begin(), out->states.end(),
				[&](const auto& other) { return other.switchId == state.switchId; }))
				return fail("state switch IDs must be unique");
			out->states.push_back(std::move(state));
		}
	}
	if (const auto* letters = document.Find("letters")) {
		if (letters->kind != JsonValue::Kind::Array || letters->items.size() > 64)
			return fail("letters must be an array of at most 64 entries");
		for (const auto& entry : letters->items) {
			TopperPhotoLetter letter;
			const auto* lamp = entry.Find("lamp");
			if (!lamp || lamp->kind != JsonValue::Kind::Number || !std::isfinite(lamp->number) ||
				lamp->number < 0 || lamp->number >= 1024 || std::floor(lamp->number) != lamp->number ||
				!Rect(entry, "rect", &letter.rect)) return fail("letter needs lamp ID 0..1023 and rect");
			letter.lamp = static_cast<int>(lamp->number);
			out->letters.push_back(letter);
		}
	}
	if (const auto* lights = document.Find("lights")) {
		if (lights->kind != JsonValue::Kind::Array || lights->items.size() > 64)
			return fail("lights must be an array of at most 64 entries");
		for (const auto& entry : lights->items) {
			TopperPhotoLight light;
			if (!Rect(entry, "rect", &light.rect)) return fail("light needs a normalized rect");
			const auto validLamp = [](const JsonValue* value) {
				return value && value->kind == JsonValue::Kind::Number && std::isfinite(value->number) &&
					value->number >= 0 && value->number < 1024 && std::floor(value->number) == value->number;
			};
			const auto* lamp = entry.Find("lamp");
			const auto* rgb = entry.Find("rgb");
			if (lamp && rgb) return fail("light must select lamp or rgb, not both");
			if (rgb) {
				if (rgb->kind != JsonValue::Kind::Array || rgb->items.size() != 3)
					return fail("rgb needs three lamp IDs in red, green, blue order");
				light.rgb = true;
				for (size_t channel = 0; channel < 3; ++channel) {
					if (!validLamp(&rgb->items[channel])) return fail("invalid RGB lamp ID");
					light.lamps[channel] = int(rgb->items[channel].number);
				}
			} else {
				if (!validLamp(lamp)) return fail("light needs lamp ID 0..1023 or rgb");
				light.lamps.fill(int(lamp->number));
			}
			if (const auto* color = entry.Find("color")) {
				if (light.rgb || color->kind != JsonValue::Kind::Array || color->items.size() != 3)
					return fail("color is three 0..1 components for a monochrome lamp only");
				for (size_t channel = 0; channel < 3; ++channel) {
					const auto& part = color->items[channel];
					if (part.kind != JsonValue::Kind::Number || !std::isfinite(part.number) || part.number < 0 || part.number > 1)
						return fail("invalid light color");
					light.color[channel] = float(part.number);
				}
			}
			if (const auto* state = entry.Find("state")) {
				if (state->kind != JsonValue::Kind::Number || !std::isfinite(state->number) ||
					state->number < 0 || state->number > out->states.size() || std::floor(state->number) != state->number)
					return fail("light state must identify the base photo or a declared state");
				light.state = int(state->number);
			}
			if (const auto* spread = entry.Find("spread")) {
				if (spread->kind != JsonValue::Kind::Number || !std::isfinite(spread->number) ||
					spread->number < 1 || spread->number > 4) return fail("light spread must be 1..4");
				light.spread = float(spread->number);
			}
			out->lights.push_back(light);
		}
	}
	return true;
}

bool SampleTopperPhoto(const VPXTextureInfo& source, const TopperPhotoRect& crop,
	int width, int height, std::vector<uint8_t>* rgba)
{
	const int channels = source.format == VPXTEXFMT_sRGB8 ? 3 : source.format == VPXTEXFMT_sRGBA8 ? 4 : 0;
	if (!channels || !source.data || !source.width || !source.height || width <= 0 || height <= 0 ||
		width > 4096 || height > 4096) return false;
	rgba->resize(static_cast<size_t>(width) * height * 4);
	const auto* pixels = static_cast<const uint8_t*>(source.data);
	for (int row = 0; row < height; ++row) {
		const float sy = std::clamp((crop.y + crop.height * (row + .5f) / height) * source.height - .5f,
			0.f, static_cast<float>(source.height - 1));
		const int top = static_cast<int>(sy), bottom = std::min(top + 1, static_cast<int>(source.height) - 1);
		for (int column = 0; column < width; ++column) {
			const float sx = std::clamp((crop.x + crop.width * (column + .5f) / width) * source.width - .5f,
				0.f, static_cast<float>(source.width - 1));
			const int left = static_cast<int>(sx), right = std::min(left + 1, static_cast<int>(source.width) - 1);
			for (int channel = 0; channel < 4; ++channel) {
				float value = 255;
				if (channel < channels) {
					auto at = [&](int x, int y) { return pixels[(static_cast<size_t>(y) * source.width + x) * channels + channel]; };
					value = std::lerp(std::lerp(float(at(left, top)), float(at(right, top)), sx - left),
						std::lerp(float(at(left, bottom)), float(at(right, bottom)), sx - left), sy - top);
				}
				(*rgba)[(static_cast<size_t>(row) * width + column) * 4 + channel] = static_cast<uint8_t>(value + .5f);
			}
		}
	}
	return true;
}

float TopperLetterMask(uint8_t red, uint8_t green, uint8_t blue)
{
	// Restrict to neutral highlights: gold coins and the green outline are not lettering.
	const float low = float(std::min({ red, green, blue }));
	const float high = float(std::max({ red, green, blue }));
	return Smooth((low - 85.f) / 115.f) * (1.f - Smooth((high - low - 25.f) / 60.f));
}

int SelectTopperPhotoState(const TopperSceneDefinition& scene,
	const std::function<bool(const std::string&)>& contact, int previous)
{
	if (!contact) return previous;
	int selected = contact(scene.closedSwitch) ? 0 : -1;
	for (size_t index = 0; index < scene.states.size(); ++index) {
		if (!contact(scene.states[index].switchId)) continue;
		if (selected >= 0) return previous; // conflicting contacts must not select arbitrary art
		selected = static_cast<int>(index) + 1;
	}
	return selected < 0 ? previous : selected; // retain the endpoint while the mechanism travels
}

bool TopperSceneSession::PrepareLights(VPXPluginAPI* api, int state, std::vector<uint8_t>& pixels)
{
	for (size_t index = 0; index < definition_.lights.size(); ++index) {
		const auto& definition = definition_.lights[index];
		if (definition.state >= 0 && definition.state != state) continue;
		Light light;
		light.definition = int(index);
		// RGB spill can cross the moving chest even when its emitter is fixed.
		light.state = definition.rgb ? state : definition.state;
		const float centerX = (definition.rect.x + .5f * definition.rect.width) * width_;
		const float centerY = (definition.rect.y + .5f * definition.rect.height) * height_;
		const float radiusX = .5f * definition.rect.width * width_;
		const float radiusY = .5f * definition.rect.height * height_;
		light.x = std::max(0, int(std::floor(centerX - radiusX * definition.spread)));
		light.y = std::max(0, int(std::floor(centerY - radiusY * definition.spread)));
		light.width = std::min(width_, int(std::ceil(centerX + radiusX * definition.spread))) - light.x;
		light.height = std::min(height_, int(std::ceil(centerY + radiusY * definition.spread))) - light.y;
		if (light.width <= 0 || light.height <= 0) return false;
		const size_t count = size_t(light.width) * light.height;
		const bool capture = definition.rgb || definition.state >= 0 || state == 0;
		if (capture) {
			if (count > 8u * 1024 * 1024 - lightPixels_) return false;
			lightPixels_ += count;
		}
		std::vector<uint8_t> detail(count * 4), halo(count * 4, 255);
		for (int row = 0; row < light.height; ++row) for (int column = 0; column < light.width; ++column) {
			// Keep the original center even when the wider light meets an image edge.
			const float dx = (light.x + column + .5f - centerX) / radiusX;
			const float dy = (light.y + row + .5f - centerY) / radiusY;
			const float distance = dx * dx + dy * dy;
			const float core = Smooth((1.f - distance) * 2.f);
			const float tail = std::max(0.f, 1.f - distance / (definition.spread * definition.spread));
			const float feather = definition.spread == 1 ? core : tail * tail;
			auto* pixel = pixels.data() + (size_t(light.y + row) * width_ + light.x + column) * 4;
			const float highlight = float(std::max({pixel[0], pixel[1], pixel[2]}));
			const float mask = feather * Smooth((highlight - 25.f) / 130.f);
			const size_t offset = (size_t(row) * light.width + column) * 4;
			for (int channel = 0; channel < 3; ++channel) {
				// RGB regions remove the photo's baked tint; each live channel
				// then contributes independently, including blue with red/green off.
				detail[offset + channel] = definition.rgb ? uint8_t(highlight) : pixel[channel];
				// Spreading illumination must not spread the unlit dark patch.
				pixel[channel] = uint8_t(pixel[channel] * (1.f - definition_.lightDarkening *
					core * Smooth((highlight - 25.f) / 130.f)));
			}
			detail[offset + 3] = uint8_t(255.f * mask);
			// Keep spill on photographed scenery, away from the black cutout.
			halo[offset + 3] = uint8_t(32.f * feather * Smooth(highlight / 60.f));
		}
		// Fixed scenery uses one overlay across a crossfade, avoiding a brightness
		// dip from blending two copies of the same translucent light.
		if (!capture) continue;
		api->UpdateTexture(&light.detail, light.width, light.height, VPXTEXFMT_sRGBA8, detail.data());
		api->UpdateTexture(&light.halo, light.width, light.height, VPXTEXFMT_sRGBA8, halo.data());
		lights_.push_back(light);
		if (!light.detail || !light.halo) return false;
	}
	return true;
}

bool TopperSceneSession::Load(VPXPluginAPI* api, const std::filesystem::path& path,
	const std::string& text, std::string* error)
{
	Release(api);
	auto fail = [&](const std::string& message) { if (error) *error = message; Release(api); return false; };
	if (!ParseTopperScene(text, &definition_, error)) return false;
	VPXTexture source = ReadTexture(api, path.parent_path(), definition_.image);
	if (!source) return fail("could not load scene photograph: " + definition_.image);
	const auto* info = api->GetTextureInfo(source);
	width_ = definition_.width;
	height_ = info && info->width ? static_cast<int>(std::lround(width_ * definition_.crop.height *
		info->height / (definition_.crop.width * info->width))) : 0;
	std::vector<uint8_t> base;
	const bool sampled = info && SampleTopperPhoto(*info, definition_.crop, width_, height_, &base);
	api->DeleteTexture(source);
	if (!sampled) return fail("scene photograph must decode to RGB/RGBA with a bounded crop");
	for (const auto& definition : definition_.letters) {
		Letter letter;
		letter.x = int(definition.rect.x * width_); letter.y = int(definition.rect.y * height_);
		letter.width = std::max(1, int(definition.rect.width * width_));
		letter.height = std::max(1, int(definition.rect.height * height_));
		letter.width = std::min(letter.width, width_ - letter.x);
		letter.height = std::min(letter.height, height_ - letter.y);
		if (letter.width <= 0 || letter.height <= 0) return fail("letter rectangle has no output pixels");
		std::vector<uint8_t> mask(static_cast<size_t>(letter.width) * letter.height * 4, 255);
		for (int row = 0; row < letter.height; ++row) for (int column = 0; column < letter.width; ++column) {
			auto* pixel = base.data() + (static_cast<size_t>(letter.y + row) * width_ + letter.x + column) * 4;
			const float alpha = TopperLetterMask(pixel[0], pixel[1], pixel[2]);
			mask[(static_cast<size_t>(row) * letter.width + column) * 4 + 3] = uint8_t(alpha * 255);
			for (int channel = 0; channel < 3; ++channel)
				pixel[channel] = uint8_t(std::lerp(float(pixel[channel]), 42.f, alpha));
		}
		api->UpdateTexture(&letter.mask, letter.width, letter.height, VPXTEXFMT_sRGBA8, mask.data());
		// A small separable box blur follows each glyph's silhouette, not a rectangular badge.
		std::vector<uint8_t> horizontal = mask, halo = mask;
		const int radius = std::max(2, width_ / 300);
		for (int row = 0; row < letter.height; ++row) for (int column = 0; column < letter.width; ++column) {
			int sum = 0;
			for (int offset = -radius; offset <= radius; ++offset)
				if (column + offset >= 0 && column + offset < letter.width)
					sum += mask[(static_cast<size_t>(row) * letter.width + column + offset) * 4 + 3];
			horizontal[(static_cast<size_t>(row) * letter.width + column) * 4 + 3] = uint8_t(sum / (radius * 2 + 1));
		}
		for (int row = 0; row < letter.height; ++row) for (int column = 0; column < letter.width; ++column) {
			int sum = 0;
			for (int offset = -radius; offset <= radius; ++offset)
				if (row + offset >= 0 && row + offset < letter.height)
					sum += horizontal[(static_cast<size_t>(row + offset) * letter.width + column) * 4 + 3];
			halo[(static_cast<size_t>(row) * letter.width + column) * 4 + 3] = uint8_t(sum / (radius * 2 + 1));
		}
		api->UpdateTexture(&letter.halo, letter.width, letter.height, VPXTEXFMT_sRGBA8, halo.data());
		letters_.push_back(letter);
		if (!letter.mask || !letter.halo) return fail("could not create letter textures");
	}
	VPXTexture baseTexture = nullptr;
	auto unlitBase = base;
	if (!PrepareLights(api, 0, unlitBase)) return fail("could not create bounded scene lighting");
	api->UpdateTexture(&baseTexture, width_, height_, VPXTEXFMT_sRGBA8, unlitBase.data());
	states_.push_back(baseTexture);
	if (!baseTexture) return fail("could not create scene texture");
	for (const auto& state : definition_.states) {
		source = ReadTexture(api, path.parent_path(), state.image);
		if (!source) return fail("could not load state photograph: " + state.image);
		const int x = int(state.destination.x * width_), y = int(state.destination.y * height_);
		const int width = std::min(std::max(1, int(state.destination.width * width_)), width_ - x);
		const int height = std::min(std::max(1, int(state.destination.height * height_)), height_ - y);
		std::vector<uint8_t> patch;
		info = api->GetTextureInfo(source);
		const bool ok = info && SampleTopperPhoto(*info, state.source, width, height, &patch);
		api->DeleteTexture(source);
		if (!ok) return fail("could not sample state photograph");
		auto pixels = base;
		const float feather = std::max(2.f, width_ * .007f);
		for (int row = 0; row < height; ++row) for (int column = 0; column < width; ++column) {
			const float alpha = Smooth(std::min({ float(column), float(row), float(width - 1 - column),
				float(height - 1 - row) }) / feather);
			for (int channel = 0; channel < 3; ++channel) {
				auto& value = pixels[(static_cast<size_t>(y + row) * width_ + x + column) * 4 + channel];
				value = uint8_t(std::lerp(float(value), float(patch[(static_cast<size_t>(row) * width + column) * 4 + channel]), alpha));
			}
		}
		if (!PrepareLights(api, int(states_.size()), pixels)) return fail("could not create bounded state lighting");
		VPXTexture texture = nullptr;
		api->UpdateTexture(&texture, width_, height_, VPXTEXFMT_sRGBA8, pixels.data());
		states_.push_back(texture);
		if (!texture) return fail("could not create state texture");
	}
	// Emissive scenery (flames and eyes) stays visible over broad reflected RGB light.
	std::stable_sort(lights_.begin(), lights_.end(), [&](const Light& left, const Light& right) {
		return definition_.lights[left.definition].rgb > definition_.lights[right.definition].rgb;
	});
	weights_.assign(states_.size(), 0.f); weights_[0] = 1;
	startWeights_ = weights_;
	return true;
}

int TopperSceneSession::Render(VPXRenderContext2D* ctx, VPXPluginAPI* api,
	const std::function<int(int)>& lamp,
	const std::function<bool(const std::string&)>& contact, double nowMs, int previewState)
{
	if (states_.empty()) return 0;
	// Track the machine even while previewing, so returning during travel
	// restores its last endpoint rather than holding the preview image.
	automaticTarget_ = SelectTopperPhotoState(definition_, contact, automaticTarget_);
	const int target = previewState >= 0 && size_t(previewState) < states_.size()
		? previewState : automaticTarget_;
	if (lastFrameMs_ < 0 || nowMs < lastFrameMs_) {
		target_ = target; weights_.assign(states_.size(), 0.f); weights_[target_] = 1;
		startWeights_ = weights_; transitionStarted_ = nowMs - definition_.transitionMs;
	} else if (target != target_) {
		startWeights_ = weights_; target_ = target; transitionStarted_ = nowMs;
	}
	const float progress = Smooth(float((nowMs - transitionStarted_) / definition_.transitionMs));
	for (size_t index = 0; index < weights_.size(); ++index)
		weights_[index] = std::lerp(startWeights_[index], index == size_t(target_) ? 1.f : 0.f, progress);
	ctx->srcWidth = float(width_); ctx->srcHeight = float(height_);
	float accumulated = 0;
	for (size_t index = 0; index < states_.size(); ++index) {
		accumulated += weights_[index];
		if (weights_[index] > .00001f)
			Draw(ctx, api, states_[index], weights_[index] / accumulated, 1, 1, 1, 0, 0, float(width_), float(height_));
	}
	for (const auto& light : lights_) {
		const auto& definition = definition_.lights[light.definition];
		const float weight = light.state < 0 ? 1.f : weights_[light.state];
		if (weight <= .00001f) continue;
		std::array<float, 3> color = definition.color;
		float level;
		if (definition.rgb) {
			for (size_t channel = 0; channel < 3; ++channel)
				color[channel] = std::clamp(lamp(definition.lamps[channel]), 0, 255) / 255.f;
			level = std::max({color[0], color[1], color[2]});
			if (level > 0) for (auto& channel : color) channel /= level;
		} else level = std::clamp(lamp(definition.lamps[0]), 0, 255) / 255.f;
		if (level <= 0) continue;
		Draw(ctx, api, light.halo, level * weight, color[0], color[1], color[2],
			float(light.x), float(light.y), float(light.width), float(light.height));
		Draw(ctx, api, light.detail, level * weight,
			definition.rgb ? color[0] : 1.f, definition.rgb ? color[1] : 1.f, definition.rgb ? color[2] : 1.f,
			float(light.x), float(light.y), float(light.width), float(light.height));
	}
	for (size_t index = 0; index < letters_.size(); ++index) {
		auto& letter = letters_[index];
		const float level = std::clamp(lamp(definition_.letters[index].lamp), 0, 255) / 255.f;
		if (lastFrameMs_ >= 0 && level > .5f && letter.previousLevel <= .5f) letter.pulseStarted = nowMs;
		letter.previousLevel = level;
		const float pulse = std::max(0.f, 1.f - float((nowMs - letter.pulseStarted) / 240));
		Draw(ctx, api, letter.halo, level * (.65f + .35f * pulse), 1, .48f, .06f,
			float(letter.x), float(letter.y), float(letter.width), float(letter.height));
		Draw(ctx, api, letter.mask, level, 1, .73f + .18f * pulse, .20f + .42f * pulse,
			float(letter.x), float(letter.y), float(letter.width), float(letter.height));
	}
	lastFrameMs_ = nowMs;
	return 1;
}

void TopperSceneSession::Release(VPXPluginAPI* api)
{
	if (api) {
		for (auto texture : states_) if (texture) api->DeleteTexture(texture);
		for (const auto& light : lights_) {
			if (light.detail) api->DeleteTexture(light.detail);
			if (light.halo) api->DeleteTexture(light.halo);
		}
		for (const auto& letter : letters_) {
			if (letter.mask) api->DeleteTexture(letter.mask);
			if (letter.halo) api->DeleteTexture(letter.halo);
		}
	}
	lights_.clear(); lightPixels_ = 0;
	states_.clear(); letters_.clear(); weights_.clear(); startWeights_.clear(); definition_ = {};
	width_ = height_ = target_ = automaticTarget_ = 0; lastFrameMs_ = -1; transitionStarted_ = -10000;
}
} // namespace Kiki
