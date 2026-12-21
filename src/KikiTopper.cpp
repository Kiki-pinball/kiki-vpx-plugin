// license:GPLv3+
//
// The Topper window renderer. VPX asks every plugin for ancillary window
// renderers (VPXPI_MSG_GET_AUX_RENDERER); when the active table names a
// topper image, this plugin answers for the Topper window and draws that
// image with the runtime's second display (a machine's topper LCD) laid into
// the rectangle of the topper's own screen. A panel that a machine mounts
// turned is rotated by TopperScreenRotation before it is drawn, so it shows
// upright inside the topper.

#include "plugins/MsgPlugin.h"
#include "plugins/PluginStrings.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/LoggingPlugin.h"
#include "plugins/VPXPlugin.h"

#include "KikiCommon.h"
#include "KikiPlugin.h"
#include "KikiRuntime.h"
#include "KikiSetup.h"
#include "KikiTopper.h"
#include "KikiTopperLayout.h"
#include "KikiTopperVideo.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace Kiki {

namespace {

const MsgPluginAPI* topperMsgApi = nullptr;
VPXPluginAPI* topperVpxApi = nullptr;
unsigned int topperEndpointId = 0;
unsigned int getAuxRendererMsgId = 0;
unsigned int auxRendererChangedMsgId = 0;

MSGPI_STRING_VAL_SETTING(topperImageProp, "TopperImage", "Topper image",
	"Image of the machine's topper drawn in VPX's Topper window, relative to the table folder (empty: no Kiki topper)",
	true, "", 1024);
MSGPI_STRING_VAL_SETTING(topperScreenRectProp, "TopperScreenRect", "Topper screen rectangle",
	"x,y,width,height of the topper's screen inside the topper image, in image pixels (empty: centred)",
	true, "", 64);
MSGPI_INT_VAL_SETTING(topperScreenRotationProp, "TopperScreenRotation", "Topper screen rotation",
	"Degrees the runtime's second display is turned clockwise before it is drawn (0, 90, 180 or 270)",
	true, 0, 270, 90);
MSGPI_STRING_VAL_SETTING(topperLayoutProp, "TopperLayout", "Topper layout",
	"Kiki topper layout JSON drawn with live LED states, relative to the table folder (empty: none)",
	true, "", 1024);
MSGPI_STRING_VAL_SETTING(topperVideoProp, "TopperVideo", "Topper video",
	"Looping H.264 MP4 of the machine's topper, relative to the table folder (empty: none)",
	true, "", 1024);

std::filesystem::path TableFolder()
{
	if (!topperVpxApi)
		return {};
	VPXTableInfo info;
	memset(&info, 0, sizeof(info));
	topperVpxApi->GetTableInfo(&info);
	if (!info.path || !info.path[0])
		return {};
	try {
		return PluginStrings::PathFromNative(info.path).parent_path();
	} catch (const std::exception&) {
		return {};
	}
}

/* Resolves a table-relative path setting once per value; the same relative
 * setting may name a different file in the next table, so game end clears
 * these caches. */
struct PathCache {
	std::string setting;
	std::filesystem::path path;

	const std::filesystem::path& Resolve(const char* value)
	{
		if (strcmp(value, setting.c_str()) == 0)
			return path;
		setting = value;
		path.clear();
		if (!value[0])
			return path;
		try {
			std::filesystem::path resolved = PathFromUtf8(value);
			if (resolved.is_relative())
				resolved = TableFolder() / resolved;
			path = std::move(resolved);
		} catch (const std::exception&) {
		}
		return path;
	}
	void Clear()
	{
		setting.clear();
		path.clear();
	}
};

/* Everything below is touched from VPX's render thread only (Render), except
 * the game-end release, which the state mutex serializes. */
std::mutex topperMutex;
std::atomic<int> previewState {-1};
PathCache imageCache;
PathCache layoutCache;
PathCache videoCache;
std::filesystem::path loadedImagePath;
VPXTexture imageTexture = nullptr;
bool imageLoadFailed = false;
VPXTexture frameTexture = nullptr;
unsigned int lastFrameId = 0;
std::vector<uint8_t> rotatedFrame;
TopperLayoutSession layoutSession;
TopperVideoSession videoSession;
AncillaryRendererDef rendererDef;

const std::filesystem::path& ConfiguredImagePath()
{
	return imageCache.Resolve(topperImageProp_Val);
}

void ReleaseTextures()
{
	if (topperVpxApi) {
		if (imageTexture)
			topperVpxApi->DeleteTexture(imageTexture);
		if (frameTexture)
			topperVpxApi->DeleteTexture(frameTexture);
	}
	previewState.store(-1);
	imageTexture = nullptr;
	frameTexture = nullptr;
	// The same relative setting may name different files in the next table.
	imageCache.Clear();
	layoutCache.Clear();
	videoCache.Clear();
	layoutSession.Release(topperVpxApi);
	videoSession.Stop(topperVpxApi);
	loadedImagePath.clear();
	imageLoadFailed = false;
	lastFrameId = 0;
}

/* Loads the topper image once per path; a failed load is logged once and
 * leaves the window to VPX's other renderers. */
bool EnsureImage(const std::filesystem::path& path)
{
	if (imageTexture && path == loadedImagePath)
		return true;
	if (imageLoadFailed && path == loadedImagePath)
		return false;
	if (imageTexture) {
		topperVpxApi->DeleteTexture(imageTexture);
		imageTexture = nullptr;
	}
	loadedImagePath = path;
	imageLoadFailed = false;
	std::ifstream input(path, std::ios::binary);
	if (!input) {
		LOGE(std::format("Kiki topper image not found: {}", path.string()));
		imageLoadFailed = true;
		return false;
	}
	std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
	if (bytes.empty())
		imageTexture = nullptr;
	else
		imageTexture = topperVpxApi->CreateTexture(bytes.data(), static_cast<int>(bytes.size()));
	if (!imageTexture) {
		LOGE(std::format("Kiki topper image could not be decoded (PNG, JPG or WebP expected): {}", path.string()));
		imageLoadFailed = true;
		return false;
	}
	const VPXTextureInfo* info = topperVpxApi->GetTextureInfo(imageTexture);
	LOGI(std::format("Kiki topper image {} ({}x{})", path.string(),
		info ? info->width : 0u, info ? info->height : 0u));
	return true;
}

int NormalizedRotation()
{
	int rotation = topperScreenRotationProp_Val % 360;
	if (rotation < 0)
		rotation += 360;
	return (rotation / 90) * 90;
}

/* Copies the runtime's sRGB888 frame into rotatedFrame, turned clockwise by
 * the configured multiple of 90 degrees; returns the drawn width and height. */
void RotateFrame(const uint8_t* src, uint32_t width, uint32_t height, int rotation,
	uint32_t& outWidth, uint32_t& outHeight)
{
	const bool swap = (rotation == 90 || rotation == 270);
	outWidth = swap ? height : width;
	outHeight = swap ? width : height;
	rotatedFrame.resize(static_cast<size_t>(outWidth) * outHeight * 3u);
	if (rotation == 0) {
		memcpy(rotatedFrame.data(), src, rotatedFrame.size());
		return;
	}
	for (uint32_t y = 0; y < height; ++y) {
		const uint8_t* row = src + static_cast<size_t>(y) * width * 3u;
		for (uint32_t x = 0; x < width; ++x) {
			uint32_t dx, dy;
			switch (rotation) {
			case 90: dx = height - 1u - y; dy = x; break;
			case 180: dx = width - 1u - x; dy = height - 1u - y; break;
			default: dx = y; dy = width - 1u - x; break; // 270
			}
			uint8_t* dst = rotatedFrame.data() + (static_cast<size_t>(dy) * outWidth + dx) * 3u;
			dst[0] = row[x * 3u];
			dst[1] = row[x * 3u + 1u];
			dst[2] = row[x * 3u + 2u];
		}
	}
}

bool ParseRect(float imageWidth, float imageHeight, float& x, float& y, float& w, float& h)
{
	float values[4];
	int count = 0;
	const char* cursor = topperScreenRectProp_Val;
	while (count < 4 && *cursor) {
		char* end = nullptr;
		values[count] = strtof(cursor, &end);
		if (end == cursor)
			break;
		count++;
		cursor = end;
		while (*cursor == ',' || *cursor == ' ')
			cursor++;
	}
	if (count == 4 && values[2] > 0.f && values[3] > 0.f) {
		x = values[0]; y = values[1]; w = values[2]; h = values[3];
		return true;
	}
	// Centred portrait or landscape box, 40% of the image height tall.
	const int rotation = NormalizedRotation();
	const float aspect = (rotation == 90 || rotation == 270) ? 480.f / 800.f : 800.f / 480.f;
	h = imageHeight * 0.4f;
	w = h * aspect;
	x = (imageWidth - w) * 0.5f;
	y = (imageHeight - h) * 0.5f;
	return false;
}

/* The VENOM-style source: the topper artwork with the runtime's second
 * display composited into the rectangle of the topper's own screen.
 * Runs under topperMutex on VPX's render thread. */
int RenderImageWithInsert(VPXRenderContext2D* ctx)
{
	const std::filesystem::path& image = ConfiguredImagePath();
	if (image.empty() || !EnsureImage(image))
		return 0;
	const VPXTextureInfo* info = topperVpxApi->GetTextureInfo(imageTexture);
	if (!info || info->width == 0 || info->height == 0)
		return 0;
	const float imageWidth = static_cast<float>(info->width);
	const float imageHeight = static_cast<float>(info->height);
	ctx->srcWidth = imageWidth;
	ctx->srcHeight = imageHeight;
	ctx->DrawImage(ctx, imageTexture, 1.f, 1.f, 1.f, 1.f,
		0.f, 0.f, imageWidth, imageHeight,
		0.f, 0.f, 0.f,
		0.f, 0.f, imageWidth, imageHeight);

	KikiRuntime& runtime = Runtime();
	if (!runtime.InsertDisplayAvailable())
		return 1;
	const uint32_t width = runtime.InsertDisplayWidth();
	const uint32_t height = runtime.InsertDisplayHeight();
	if (width == 0 || height == 0)
		return 1;
	const DisplayFrame frame = runtime.InsertRenderFrame();
	if (!frame.frame)
		return 1;
	uint32_t drawWidth = 0, drawHeight = 0;
	if (frame.frameId != lastFrameId || !frameTexture) {
		RotateFrame(static_cast<const uint8_t*>(frame.frame), width, height, NormalizedRotation(),
			drawWidth, drawHeight);
		topperVpxApi->UpdateTexture(&frameTexture, static_cast<int>(drawWidth), static_cast<int>(drawHeight),
			VPXTEXFMT_sRGB8, rotatedFrame.data());
		lastFrameId = frame.frameId;
	}
	if (!frameTexture)
		return 1;
	const VPXTextureInfo* frameInfo = topperVpxApi->GetTextureInfo(frameTexture);
	if (!frameInfo)
		return 1;
	float x, y, w, h;
	ParseRect(imageWidth, imageHeight, x, y, w, h);
	ctx->DrawImage(ctx, frameTexture, 1.f, 1.f, 1.f, 1.f,
		0.f, 0.f, static_cast<float>(frameInfo->width), static_cast<float>(frameInfo->height),
		0.f, 0.f, 0.f,
		x, y, w, h);
	return 1;
}

int RenderLayout(VPXRenderContext2D* ctx);
int RenderVideo(VPXRenderContext2D* ctx);

int MSGPIAPI RenderTopper(VPXRenderContext2D* ctx, void*)
{
	if (ctx->window != VPXWINDOW_Topper || !topperVpxApi)
		return 0;
	std::lock_guard<std::mutex> lock(topperMutex);
	switch (ResolveTopperSource(topperVideoProp_Val, topperLayoutProp_Val, topperImageProp_Val)) {
	case TopperSource::Video:
		return RenderVideo(ctx);
	case TopperSource::Layout:
		return RenderLayout(ctx);
	case TopperSource::Image:
		return RenderImageWithInsert(ctx);
	default:
		return 0;
	}
}

void MSGPIAPI OnGetAuxRenderer(const unsigned int, void*, void* msgData)
{
	auto* msg = static_cast<GetAncillaryRendererMsg*>(msgData);
	if (msg->window != VPXWINDOW_Topper)
		return;
	if (ResolveTopperSource(topperVideoProp_Val, topperLayoutProp_Val, topperImageProp_Val)
			== TopperSource::None)
		return;
	if (msg->count < msg->maxEntryCount)
		msg->entries[msg->count] = rendererDef;
	msg->count++;
}

int RenderLayout(VPXRenderContext2D* ctx)
{
	const std::filesystem::path& layout = layoutCache.Resolve(topperLayoutProp_Val);
	if (layout.empty())
		return 0;
	/* Lamp levels come straight from the in-process runtime; its state is
	 * internally locked, so per-frame sampling needs no extra guard. */
	return layoutSession.Render(ctx, topperVpxApi, layout,
		[](int lamp) { return Runtime().Lamp(lamp); },
		[](const std::string& id) { return Runtime().SwitchStateId(id); }, previewState.load());
}

int RenderVideo(VPXRenderContext2D* ctx)
{
	const std::filesystem::path& video = videoCache.Resolve(topperVideoProp_Val);
	if (video.empty())
		return 0;
	return videoSession.Render(ctx, topperVpxApi, video, PluginDirectory());
}

} // namespace

TopperSource ResolveTopperSource(const char* video, const char* layout, const char* image)
{
	if (video && video[0])
		return TopperSource::Video;
	if (layout && layout[0])
		return TopperSource::Layout;
	if (image && image[0])
		return TopperSource::Image;
	return TopperSource::None;
}

void TopperLoad(const MsgPluginAPI* msgApi, VPXPluginAPI* vpxApi, unsigned int endpointId)
{
	topperMsgApi = msgApi;
	topperVpxApi = vpxApi;
	topperEndpointId = endpointId;
	rendererDef = {
		.id = "KikiTopper",
		.name = "Kiki topper",
		.description = "The machine's topper image with its topper screen driven by Kiki",
		.context = nullptr,
		.Render = &RenderTopper };
	getAuxRendererMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
	auxRendererChangedMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_AUX_RENDERER_CHG);
	msgApi->SubscribeMsg(endpointId, getAuxRendererMsgId, OnGetAuxRenderer, nullptr);
}

void TopperUnload()
{
	{
		std::lock_guard<std::mutex> lock(topperMutex);
		ReleaseTextures();
	}
	if (topperMsgApi) {
		topperMsgApi->UnsubscribeMsg(getAuxRendererMsgId, OnGetAuxRenderer, nullptr);
		// Drop VPX's cached Render callback before this library is unloaded.
		topperMsgApi->BroadcastMsg(topperEndpointId, auxRendererChangedMsgId, nullptr);
		topperMsgApi->ReleaseMsgID(getAuxRendererMsgId);
		topperMsgApi->ReleaseMsgID(auxRendererChangedMsgId);
	}
	topperMsgApi = nullptr;
	topperVpxApi = nullptr;
	topperEndpointId = 0;
}

void TopperRegisterSettings()
{
	if (!topperMsgApi)
		return;
	topperMsgApi->RegisterSetting(topperEndpointId, &topperImageProp);
	topperMsgApi->RegisterSetting(topperEndpointId, &topperScreenRectProp);
	topperMsgApi->RegisterSetting(topperEndpointId, &topperScreenRotationProp);
	topperMsgApi->RegisterSetting(topperEndpointId, &topperLayoutProp);
	topperMsgApi->RegisterSetting(topperEndpointId, &topperVideoProp);
	/* The table's settings decide whether this renderer exists, so let VPX
	 * ask again now that they are known. */
	topperMsgApi->BroadcastMsg(topperEndpointId, auxRendererChangedMsgId, nullptr);
}

std::array<MsgSettingDef*, 5> TopperSettings()
{
	return { &topperVideoProp, &topperLayoutProp, &topperImageProp, &topperScreenRectProp, &topperScreenRotationProp };
}

int TopperPreviewState() { return previewState.load(); }

void SetTopperPreviewState(int state)
{
	previewState.store(state >= 0 && state <= 16 ? state : -1);
}

void TopperOnGameEnd()
{
	std::lock_guard<std::mutex> lock(topperMutex);
	ReleaseTextures();
}

} // namespace Kiki
