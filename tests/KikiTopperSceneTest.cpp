// license:GPLv3+
#include "KikiTopperScene.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#endif

namespace {
struct Texture {
	std::vector<uint8_t> pixels;
	VPXTextureInfo info {};
};
std::set<Texture*> textures;
std::vector<uint8_t> canvas;
int canvasWidth = 0, canvasHeight = 0;
void Check(bool ok, const char* message) {
	if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
void MSGPIAPI Update(VPXTexture* handle, int width, int height, VPXTextureFormat format, const void* pixels)
{
	if (!*handle) { *handle = new Texture; textures.insert(static_cast<Texture*>(*handle)); }
	auto* texture = static_cast<Texture*>(*handle);
	texture->pixels.assign(static_cast<const uint8_t*>(pixels), static_cast<const uint8_t*>(pixels) + size_t(width) * height * 4);
	texture->info = { unsigned(width), unsigned(height), format, texture->pixels.data() };
}
VPXTextureInfo* MSGPIAPI Info(VPXTexture handle) { return &static_cast<Texture*>(handle)->info; }
void MSGPIAPI Delete(VPXTexture handle) {
	auto* texture = static_cast<Texture*>(handle); Check(textures.erase(texture) == 1, "delete each texture once"); delete texture;
}
VPXTexture MSGPIAPI Create(uint8_t* bytes, int count)
{
#ifdef _WIN32
	IWICImagingFactory* factory = nullptr; IWICStream* stream = nullptr;
	IWICBitmapDecoder* decoder = nullptr; IWICBitmapFrameDecode* frame = nullptr;
	IWICFormatConverter* converter = nullptr; VPXTexture texture = nullptr;
	HRESULT status = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
	if (SUCCEEDED(status)) status = factory->CreateStream(&stream);
	if (SUCCEEDED(status)) status = stream->InitializeFromMemory(bytes, DWORD(count));
	if (SUCCEEDED(status)) status = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnLoad, &decoder);
	if (SUCCEEDED(status)) status = decoder->GetFrame(0, &frame);
	if (SUCCEEDED(status)) status = factory->CreateFormatConverter(&converter);
	if (SUCCEEDED(status)) status = converter->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
		nullptr, 0, WICBitmapPaletteTypeCustom);
	UINT width = 0, height = 0;
	if (SUCCEEDED(status)) status = converter->GetSize(&width, &height);
	std::vector<uint8_t> data(size_t(width) * height * 4);
	if (SUCCEEDED(status)) status = converter->CopyPixels(nullptr, width * 4, UINT(data.size()), data.data());
	if (SUCCEEDED(status)) Update(&texture, int(width), int(height), VPXTEXFMT_sRGBA8, data.data());
	if (converter) converter->Release(); if (frame) frame->Release(); if (decoder) decoder->Release();
	if (stream) stream->Release(); if (factory) factory->Release();
	return texture;
#else
	(void)bytes; (void)count; return nullptr;
#endif
}
void MSGPIAPI Draw(VPXRenderContext2D* ctx, VPXTexture handle, float red, float green, float blue, float alpha,
	float, float, float, float, float, float, float, float x, float y, float width, float height)
{
	const auto* texture = Info(handle);
	if (canvasWidth != int(ctx->srcWidth) || canvasHeight != int(ctx->srcHeight)) {
		canvasWidth = int(ctx->srcWidth); canvasHeight = int(ctx->srcHeight);
		canvas.assign(size_t(canvasWidth) * canvasHeight * 3, 0);
	}
	const float tint[3] { red, green, blue };
	for (int row = std::max(0, int(y)); row < std::min(canvasHeight, int(y + height)); ++row)
		for (int column = std::max(0, int(x)); column < std::min(canvasWidth, int(x + width)); ++column) {
			const int sx = std::clamp(int((column - x) / width * texture->width), 0, int(texture->width) - 1);
			const int sy = std::clamp(int((row - y) / height * texture->height), 0, int(texture->height) - 1);
			const auto* pixel = static_cast<uint8_t*>(texture->data) + (size_t(sy) * texture->width + sx) * 4;
			const float opacity = alpha * pixel[3] / 255.f;
			for (int channel = 0; channel < 3; ++channel) {
				auto& dest = canvas[(size_t(row) * canvasWidth + column) * 3 + channel];
				dest = uint8_t(std::clamp(std::lerp(float(dest), pixel[channel] * tint[channel], opacity), 0.f, 255.f));
			}
		}
}
void Save(const std::filesystem::path& path) {
	std::ofstream out(path, std::ios::binary);
	out << "P6\n" << canvasWidth << " " << canvasHeight << "\n255\n";
	out.write(reinterpret_cast<char*>(canvas.data()), std::streamsize(canvas.size()));
	Check(bool(out), "preview write");
}
VPXTexture MSGPIAPI Synthetic(uint8_t* bytes, int count)
{
	if (count != 1 || (bytes[0] != 'B' && bytes[0] != 'G')) return nullptr;
	const uint8_t base[] {255,255,255,255};
	const uint8_t gold[] {200,20,10,255};
	VPXTexture texture = nullptr;
	Update(&texture, 1, 1, VPXTEXFMT_sRGBA8, bytes[0] == 'B' ? base : gold);
	return texture;
}
void ExerciseSession(std::string definition)
{
	const auto directory = std::filesystem::temp_directory_path() /
		("kiki-photo-scene-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::create_directory(directory);
	std::ofstream(directory / "base.jpg") << 'B';
	std::ofstream(directory / "gold.jpg") << 'G';
	definition.insert(1, "\"width\":256,");
	VPXPluginAPI api {}; api.CreateTexture = Synthetic; api.GetTextureInfo = Info;
	api.UpdateTexture = Update; api.DeleteTexture = Delete;
	VPXRenderContext2D ctx {}; ctx.DrawImage = Draw;
	Kiki::TopperSceneSession scene; std::string error;
	Check(scene.Load(&api, directory / "scene.json", definition, &error), error.c_str());
	std::string selected = "T3"; int brightness = 0;
	auto contact = [&](const std::string& id) { return id == selected; };
	auto lamp = [&](int id) { Check(id == 324, "letter reads specified channel"); return brightness; };
	auto pixel = [&](int x, int y) { return canvas[(size_t(y) * canvasWidth + x) * 3]; };
	scene.Render(&ctx, &api, lamp, contact, 0);
	Check(canvasWidth == 256 && canvasHeight == 128, "crop aspect ratio");
	Check(pixel(38, 115) == 42 && pixel(128, 50) == 255, "only unlit glyph masked");
	selected = "T1"; scene.Render(&ctx, &api, lamp, contact, 10);
	Check(pixel(128, 50) == 255, "transition starts without jump");
	scene.Render(&ctx, &api, lamp, contact, 150);
	const int halfway = pixel(128, 50);
	Check(halfway > 200 && halfway < 255, "weighted midpoint");
	selected = "T3"; scene.Render(&ctx, &api, lamp, contact, 150);
	Check(pixel(128, 50) == halfway, "interrupted transition retains current mixture");
	scene.Render(&ctx, &api, lamp, contact, 430);
	Check(pixel(128, 50) == 255, "reverse transition completes");
	selected = "T1"; scene.Render(&ctx, &api, lamp, contact, 440);
	scene.Render(&ctx, &api, lamp, contact, 720);
	Check(pixel(128, 50) == 200 && pixel(10, 10) == 255, "state changes only its patch");
	selected.clear(); brightness = 255; scene.Render(&ctx, &api, lamp, contact, 730);
	Check(pixel(128, 50) == 200 && pixel(38, 115) == 255, "transit holds and letter lights");
	brightness = 0; scene.Render(&ctx, &api, lamp, contact, 740);
	Check(pixel(38, 115) == 42, "letter clears without stale glow");
	selected = "T3";
	scene.Render(&ctx, &api, lamp, contact, 800, 1);
	scene.Render(&ctx, &api, lamp, contact, 1080, 1);
	Check(pixel(128, 50) == 200, "preview overrides closed contact");
	selected.clear();
	scene.Render(&ctx, &api, lamp, contact, 1100);
	scene.Render(&ctx, &api, lamp, contact, 1380);
	Check(pixel(128, 50) == 255, "automatic resumes last machine state during travel");
	selected = "T1";
	scene.Render(&ctx, &api, lamp, contact, 1400, 0);
	scene.Render(&ctx, &api, lamp, contact, 1680, 0);
	Check(pixel(128, 50) == 255, "base preview ignores open contact");
	scene.Render(&ctx, &api, lamp, contact, 1700, 99);
	scene.Render(&ctx, &api, lamp, contact, 1980, 99);
	Check(pixel(128, 50) == 200, "out-of-layout preview falls back to machine");
	std::filesystem::remove(directory / "gold.jpg");
	Check(!scene.Load(&api, directory / "scene.json", definition, &error), "missing state fails reload");
	Check(textures.empty() && scene.Render(&ctx, &api, lamp, contact, 750) == 0, "partial load releases everything");
	scene.Release(&api); scene.Release(&api);
	std::filesystem::remove(directory / "base.jpg");
	std::filesystem::remove(directory);
}
void ExerciseLights()
{
	const auto directory = std::filesystem::temp_directory_path() /
		("kiki-photo-lights-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::create_directory(directory);
	std::ofstream(directory / "base.jpg") << 'B';
	std::ofstream(directory / "gold.jpg") << 'G';
	const std::string text = R"({"image":"base.jpg","crop":[0,0,1,1],"width":256,"closedSwitch":"T3",
		"states":[{"image":"gold.jpg","switch":"T1","source":[0,0,1,1],"destination":[0,0,1,1]}],
		"lights":[{"rgb":[301,302,303],"rect":[0.25,0.25,0.5,0.5]},
		{"lamp":344,"color":[1,0.5,0.1],"rect":[0,0,0.25,0.25]},
		{"lamp":345,"rect":[0.75,0.75,0.25,0.25],"state":1}]})";
	VPXPluginAPI api {}; api.CreateTexture = Synthetic; api.GetTextureInfo = Info;
	api.UpdateTexture = Update; api.DeleteTexture = Delete;
	VPXRenderContext2D ctx {}; ctx.DrawImage = Draw;
	Kiki::TopperSceneSession scene; std::string error;
	Check(scene.Load(&api, directory / "scene.json", text, &error), error.c_str());
	std::array<int, 1024> lamps {};
	auto lamp = [&](int id) { Check(id >= 0 && id < 1024, "bounded lighting channel"); return lamps[id]; };
	auto contact = [](const std::string& id) { return id == "T3"; };
	auto pixel = [&](int x, int y, int channel) { return canvas[(size_t(y) * canvasWidth + x) * 3 + channel]; };
	scene.Render(&ctx, &api, lamp, contact, 0);
	const int unlit = pixel(128, 128, 0);
	Check(unlit < 80 && pixel(245, 20, 0) == 255, "unlit regions dim without changing surrounding photograph");
	for (int channel = 0; channel < 3; ++channel) {
		lamps.fill(0); lamps[301 + channel] = 255;
		scene.Render(&ctx, &api, lamp, contact, 10 + channel);
		Check(pixel(128, 128, channel) > 245 && pixel(128, 128, (channel + 1) % 3) < 5,
			"each RGB channel renders independently without yellow/white or blue/purple contamination");
	}
	lamps.fill(0); lamps[303] = 128;
	scene.Render(&ctx, &api, lamp, contact, 20);
	Check(pixel(128, 128, 2) > unlit && pixel(128, 128, 2) < 220, "partial output preserves intensity");
	lamps.fill(255); scene.Render(&ctx, &api, lamp, contact, 30);
	Check(pixel(128, 128, 0) == pixel(128, 128, 1) && pixel(128, 128, 1) == pixel(128, 128, 2),
		"equal RGB outputs produce neutral white");
	Check(pixel(32, 32, 0) > 245, "monochrome light preserves bright photographic detail");
	lamps.fill(0); scene.Render(&ctx, &api, lamp, contact, 40);
	Check(pixel(128, 128, 0) == unlit, "off clears previous illumination");
	Check(pixel(224, 224, 0) == 255, "state-specific region leaves closed image alone");
	lamps[344] = 255;
	scene.Render(&ctx, &api, lamp, contact, 50, 1);
	scene.Render(&ctx, &api, lamp, contact, 190, 1);
	Check(pixel(32, 32, 0) > 245, "fixed torch does not dim midway through a chest transition");
	scene.Render(&ctx, &api, lamp, contact, 330, 1);
	lamps[303] = 255; scene.Render(&ctx, &api, lamp, contact, 335, 1);
	Check(pixel(128, 128, 2) >= 198 && pixel(128, 128, 2) <= 201,
		"RGB detail comes from the open photo, never a ghost of the closed chest");
	lamps[303] = 0;
	const int openUnlit = pixel(224, 224, 0);
	lamps[345] = 255; scene.Render(&ctx, &api, lamp, contact, 340, 1);
	Check(pixel(224, 224, 0) > openUnlit, "state-specific region lights the open image");
	for (const std::string bad : {R"({"lamp":1024,"rect":[0,0,1,1]})",
		R"({"rgb":[1,2],"rect":[0,0,1,1]})", R"({"lamp":1,"rgb":[1,2,3],"rect":[0,0,1,1]})",
		R"({"lamp":1,"state":2,"rect":[0,0,1,1]})", R"({"lamp":1,"color":[1,-1,0],"rect":[0,0,1,1]})"}) {
		Kiki::TopperSceneDefinition parsed;
		const auto begin = text.find("\"lights\"");
		Check(!Kiki::ParseTopperScene(text.substr(0, begin) + "\"lights\":[" + bad + "]}", &parsed, &error), "invalid light definition rejected");
	}
	scene.Release(&api); scene.Release(&api);
	Check(textures.empty(), "lighting textures released");
	std::string softened = text;
	softened.insert(1, "\"lightDarkening\":0.195,");
	const auto rgbStart = softened.find("\"rgb\"");
	softened.insert(rgbStart, "\"spread\":2.4,");
	Check(scene.Load(&api, directory / "scene.json", softened, &error), error.c_str());
	lamps.fill(0); scene.Render(&ctx, &api, lamp, contact, 0);
	Check(pixel(128, 128, 0) >= 204 && pixel(128, 128, 0) <= 206, "75 percent less decorative darkening");
	Check(pixel(50, 128, 0) == 255, "wide spill does not enlarge unlit darkening");
	lamps[303] = 255; scene.Render(&ctx, &api, lamp, contact, 10);
	Check(pixel(50, 128, 2) > pixel(50, 128, 0) + 80, "RGB light spills beyond its original rectangle");
	Check(std::abs(pixel(63, 128, 0) - pixel(64, 128, 0)) < 8, "no cutoff at the old rectangle edge");
	Check(pixel(0, 128, 0) > pixel(50, 128, 0), "spill tapers toward its wider edge");
	for (const std::string field : {"\"lightDarkening\":-0.1,", "\"lightDarkening\":1.1,"}) {
		auto invalid = text; invalid.insert(1, field);
		Kiki::TopperSceneDefinition parsed;
		Check(!Kiki::ParseTopperScene(invalid, &parsed, &error), "invalid darkening rejected");
	}
	for (const std::string field : {"\"spread\":0.5,", "\"spread\":5,"}) {
		auto invalid = text; invalid.insert(invalid.find("\"rgb\""), field);
		Kiki::TopperSceneDefinition parsed;
		Check(!Kiki::ParseTopperScene(invalid, &parsed, &error), "invalid spread rejected");
	}
	scene.Release(&api);
	api.UpdateTexture = [](VPXTexture* handle, int width, int height, VPXTextureFormat format, const void* pixels) {
		static int calls = 0;
		if (++calls == 2) return; // lose the first halo after allocating its detail
		Update(handle, width, height, format, pixels);
	};
	Check(!scene.Load(&api, directory / "scene.json", text, &error) && textures.empty(),
		"partial lighting allocation failure releases every texture");

	std::filesystem::remove(directory / "base.jpg"); std::filesystem::remove(directory / "gold.jpg");
	std::filesystem::remove(directory);
}
} // namespace

int main(int argc, char** argv)
{
#ifdef _WIN32
	CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
	Kiki::TopperSceneDefinition definition; std::string error;
	const std::string valid = R"({"image":"base.jpg","crop":[0,0,1,0.5],"closedSwitch":"T3",
		"states":[{"image":"gold.jpg","switch":"T1","source":[0,0,1,1],"destination":[0.25,0,0.5,0.8]}],
		"letters":[{"lamp":324,"rect":[0.1,0.8,0.1,0.2]}]})";
	Check(Kiki::ParseTopperScene(valid, &definition, &error), error.c_str());
	Check(definition.letters[0].lamp == 324 && definition.width == 2048, "schema and defaults");
	std::set<std::string> contacts;
	auto contact = [&](const std::string& id) { return contacts.contains(id); };
	Check(Kiki::SelectTopperPhotoState(definition, contact, 1) == 1, "hold endpoint during travel");
	contacts = { "T3" }; Check(Kiki::SelectTopperPhotoState(definition, contact, 1) == 0, "closed contact");
	contacts = { "T1" }; Check(Kiki::SelectTopperPhotoState(definition, contact, 0) == 1, "gold contact");
	contacts = { "T1", "T3" }; Check(Kiki::SelectTopperPhotoState(definition, contact, 0) == 0, "conflict holds");
	for (const std::string bad : { "[0,0,-1,1]", "[0,0,2,1]", "[0,0,1]", "[0,0,1,\"x\"]" }) {
		auto text = valid; text.replace(text.find("[0,0,1,0.5]"), 11, bad);
		Check(!Kiki::ParseTopperScene(text, &definition, &error), "invalid crop rejected");
	}
	Check(Kiki::TopperLetterMask(245, 245, 245) > .99f, "white lettering selected");
	Check(Kiki::TopperLetterMask(20, 30, 25) == 0, "dark outlines excluded");
	Check(Kiki::TopperLetterMask(240, 170, 40) == 0, "gold scenery excluded");
	const uint8_t rgb[] { 255,0,0, 0,255,0, 0,0,255, 255,255,255 };
	VPXTextureInfo source { 2, 2, VPXTEXFMT_sRGB8, const_cast<uint8_t*>(rgb) };
	std::vector<uint8_t> sampled;
	Check(Kiki::SampleTopperPhoto(source, {}, 1, 1, &sampled), "RGB sampling");
	Check(sampled == std::vector<uint8_t>({128,128,128,255}), "bilinear center and opaque alpha");
	Check(Kiki::SampleTopperPhoto(source, {0,0,0.5f,0.5f}, 1, 1, &sampled) && sampled[0] == 255 && sampled[1] == 0,
		"crop selects source corner");
	Check(!Kiki::SampleTopperPhoto(source, {}, 50000, 1, &sampled), "oversized output rejected");
	ExerciseSession(valid);
	ExerciseLights();
	if (argc >= 3) {
		const std::filesystem::path layout(reinterpret_cast<const char8_t*>(argv[1]));
		std::ifstream file(layout); const std::string text((std::istreambuf_iterator<char>(file)), {});
		VPXPluginAPI api {}; api.CreateTexture = Create; api.GetTextureInfo = Info; api.UpdateTexture = Update; api.DeleteTexture = Delete;
		VPXRenderContext2D ctx {}; ctx.DrawImage = Draw;
		Kiki::TopperSceneSession session;
		Check(session.Load(&api, layout, text, &error), error.c_str());
		int selected = argc > 3 ? std::atoi(argv[3]) : 0;
		int lit = argc > 4 ? std::atoi(argv[4]) : 7;
		Kiki::TopperSceneDefinition previewDefinition;
		Check(Kiki::ParseTopperScene(text, &previewDefinition, &error), error.c_str());
		std::array<int, 1024> previewLights {};
		if (argc > 5 && std::string(argv[5]) == "lighting") {
			const std::string color = argc > 6 ? argv[6] : "scene";
			for (const auto& light : previewDefinition.lights) {
				if (!light.rgb) previewLights[light.lamps[0]] = color == "off" ? 0 : 255;
				else for (int channel = 0; channel < 3; ++channel) {
					const bool selectedChannel = color == "white" || (color == "red" && channel == 0) ||
						(color == "green" && channel == 1) || (color == "blue" && channel == 2);
					const int sceneColor[] {100, 160, 255};
					previewLights[light.lamps[channel]] = color == "scene" ? sceneColor[channel] : selectedChannel ? 255 : 0;
				}
			}
		}
		auto lamp = [&](int id) { return id >= 324 && id < 324 + lit ? 255 : previewLights[id]; };
		auto state = [&](const std::string& id) { return id == (selected == 1 ? "T1" : selected == 2 ? "T2" : "T3"); };
		if (argc > 5 && std::string(argv[5]) == "sequence") {
			std::filesystem::create_directories(argv[2]);
			for (int frame = 0; frame < 300; ++frame) {
				selected = frame < 60 ? 0 : frame < 135 ? 1 : frame < 225 ? 2 : 0;
				lit = std::min(13, frame / 14);
				session.Render(&ctx, &api, lamp, state, frame * 1000.0 / 30);
				char name[32]; std::snprintf(name, sizeof(name), "frame-%04d.ppm", frame);
				Save(std::filesystem::path(argv[2]) / name);
			}
		} else {
			session.Render(&ctx, &api, lamp, state, 1000); Save(argv[2]);
		}
		session.Release(&api); session.Release(&api);
		Check(textures.empty(), "release all photo and letter textures");
	}
	std::puts("PASS photo topper: schema, contact transitions, letter isolation, crop and sampling");
#ifdef _WIN32
	CoUninitialize();
#endif
}
