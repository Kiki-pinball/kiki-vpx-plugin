// license:GPLv3+
#pragma once

#include "plugins/VPXPlugin.h"
#include <array>
#include <functional>
#include <filesystem>
#include <string>
#include <vector>

namespace Kiki {

struct TopperPhotoRect {
	float x = 0, y = 0, width = 1, height = 1;
};
struct TopperPhotoState {
	std::string image, switchId;
	TopperPhotoRect source, destination;
};
struct TopperPhotoLetter {
	int lamp = 0;
	TopperPhotoRect rect;
};
struct TopperPhotoLight {
	std::array<int, 3> lamps {-1, -1, -1};
	std::array<float, 3> color {1, 1, 1};
	TopperPhotoRect rect;
	int state = -1;
	bool rgb = false;
	float spread = 1;
};
struct TopperSceneDefinition {
	std::string image, closedSwitch;
	TopperPhotoRect crop;
	int width = 2048;
	float transitionMs = 280;
	float lightDarkening = .78f;
	std::vector<TopperPhotoState> states;
	std::vector<TopperPhotoLetter> letters;
	std::vector<TopperPhotoLight> lights;
};
bool ParseTopperScene(const std::string& text, TopperSceneDefinition* out, std::string* error);

// Converts an original photograph into the presentation surface. Original files
// stay untouched; cropping, letter masks and compositing are renderer operations.
bool SampleTopperPhoto(const VPXTextureInfo& source, const TopperPhotoRect& crop,
	int width, int height, std::vector<uint8_t>* rgba);
float TopperLetterMask(uint8_t red, uint8_t green, uint8_t blue);
int SelectTopperPhotoState(const TopperSceneDefinition& scene,
	const std::function<bool(const std::string&)>& contact, int previous);

class TopperSceneSession {
public:
	bool Load(VPXPluginAPI* api, const std::filesystem::path& path,
		const std::string& text, std::string* error);
	int Render(VPXRenderContext2D* ctx, VPXPluginAPI* api,
		const std::function<int(int)>& lamp,
		const std::function<bool(const std::string&)>& contact, double nowMs, int previewState = -1);
	void Release(VPXPluginAPI* api);
private:
	struct Light {
		VPXTexture detail = nullptr, halo = nullptr;
		int definition = 0, state = 0, x = 0, y = 0, width = 0, height = 0;
	};
	bool PrepareLights(VPXPluginAPI* api, int state, std::vector<uint8_t>& pixels);
	struct Letter {
		VPXTexture mask = nullptr, halo = nullptr;
		int x = 0, y = 0, width = 0, height = 0;
		float previousLevel = 0;
		double pulseStarted = -10000;
	};
	TopperSceneDefinition definition_;
	int width_ = 0, height_ = 0, target_ = 0, automaticTarget_ = 0;
	double lastFrameMs_ = -1, transitionStarted_ = -10000;
	std::vector<VPXTexture> states_;
	std::vector<float> weights_, startWeights_;
	std::vector<Letter> letters_;
	std::vector<Light> lights_;
	size_t lightPixels_ = 0;
};
} // namespace Kiki
