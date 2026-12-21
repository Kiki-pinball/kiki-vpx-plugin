// license:GPLv3+
#include "KikiTopper.h"
#include "KikiRuntime.h"
#include "plugins/MsgPlugin.h"
#include "plugins/VPXPlugin.h"

#include "KikiPlugin.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {
constexpr unsigned int getRendererId = 1;
constexpr unsigned int rendererChangedId = 2;
msgpi_msg_callback rendererProvider = nullptr;
void* rendererContext = nullptr;
MsgSettingDef* imageSetting = nullptr;
MsgSettingDef* layoutSetting = nullptr;
MsgSettingDef* videoSetting = nullptr;
std::vector<AncillaryRendererDef> renderers;
std::vector<std::string> errors;
bool released[3] = {};
int tableQueries = 0;
std::string tablePath;

void Check(bool condition, const char* message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}

unsigned int MSGPIAPI GetMsgId(const char*, const char* name)
{
	return strcmp(name, VPXPI_MSG_GET_AUX_RENDERER) == 0 ? getRendererId : rendererChangedId;
}

void MSGPIAPI Subscribe(unsigned int, unsigned int, msgpi_msg_callback callback, void* context)
{
	rendererProvider = callback;
	rendererContext = context;
}

void MSGPIAPI Unsubscribe(unsigned int, msgpi_msg_callback, void*)
{
	rendererProvider = nullptr;
}

// Model VPX's cached renderer list: only a change notification refreshes it.
void MSGPIAPI Broadcast(unsigned int, unsigned int id, void*)
{
	Check(id == rendererChangedId && !released[id] && !released[getRendererId],
		"renderer discovery must use live message IDs");
	GetAncillaryRendererMsg msg { VPXWINDOW_Topper, 0, 0, nullptr };
	if (rendererProvider)
		rendererProvider(getRendererId, rendererContext, &msg);
	renderers.resize(msg.count);
	msg = { VPXWINDOW_Topper, msg.count, 0, renderers.data() };
	if (rendererProvider)
		rendererProvider(getRendererId, rendererContext, &msg);
}

void MSGPIAPI Release(unsigned int id)
{
	released[id] = true;
}

void MSGPIAPI RegisterSetting(unsigned int, MsgSettingDef* setting)
{
	if (strcmp(setting->propId, "TopperImage") == 0) {
		imageSetting = setting;
		setting->stringDef.Set("missing-topper.png");
	} else if (strcmp(setting->propId, "TopperLayout") == 0) {
		layoutSetting = setting;
		setting->stringDef.Set("");
	} else if (strcmp(setting->propId, "TopperVideo") == 0) {
		videoSetting = setting;
		setting->stringDef.Set("");
	}
}

void MSGPIAPI GetTableInfo(VPXTableInfo* info)
{
	++tableQueries;
	info->path = tablePath.c_str();
}
} // namespace

// These tests stop at the missing-image fallback, before any runtime access.
namespace Kiki {
KikiRuntime& Runtime() { std::abort(); }
DisplayFrame KikiRuntime::InsertRenderFrame() { std::abort(); }
int KikiRuntime::Lamp(int) { std::abort(); }
bool KikiRuntime::SwitchStateId(const std::string&) { std::abort(); }
std::filesystem::path PluginDirectory() { return {}; }
void LPILog_CPP(const char*, int, unsigned int, const std::string& message)
{
	errors.push_back(message);
}
} // namespace Kiki

int main(int argc, char** argv)
{
	Check(argc == 2, "select unload, image-cache or sources");
	MsgPluginAPI msgApi {};
	msgApi.GetMsgID = GetMsgId;
	msgApi.SubscribeMsg = Subscribe;
	msgApi.UnsubscribeMsg = Unsubscribe;
	msgApi.BroadcastMsg = Broadcast;
	msgApi.ReleaseMsgID = Release;
	msgApi.RegisterSetting = RegisterSetting;
	VPXPluginAPI vpxApi {};
	vpxApi.GetTableInfo = GetTableInfo;
	tablePath = "topper-test-table-a/table.vpx";
	Check(!std::filesystem::exists("topper-test-table-a") &&
		!std::filesystem::exists("topper-test-table-b"), "fixture paths must not exist");
	Kiki::TopperLoad(&msgApi, &vpxApi, 7);
	Kiki::TopperRegisterSettings();
	Check(imageSetting && layoutSetting && videoSetting && renderers.size() == 1,
		"configured topper is discoverable");
	if (strcmp(argv[1], "sources") == 0) {
		using Kiki::ResolveTopperSource;
		using Kiki::TopperSource;
		Check(ResolveTopperSource("", "", "") == TopperSource::None &&
			ResolveTopperSource(nullptr, nullptr, nullptr) == TopperSource::None,
			"no configured source resolves to none");
		Check(ResolveTopperSource("", "", "i.png") == TopperSource::Image &&
			ResolveTopperSource("", "l.json", "i.png") == TopperSource::Layout &&
			ResolveTopperSource("v.mp4", "l.json", "i.png") == TopperSource::Video &&
			ResolveTopperSource("v.mp4", "", "") == TopperSource::Video,
			"video wins over layout wins over image");
		// The renderer offer must follow the same resolution across settings.
		imageSetting->stringDef.Set("");
		Broadcast(0, rendererChangedId, nullptr);
		Check(renderers.empty(), "no source offers no renderer");
		layoutSetting->stringDef.Set("topper-layout.json");
		Broadcast(0, rendererChangedId, nullptr);
		Check(renderers.size() == 1, "a layout source alone offers the renderer");
		videoSetting->stringDef.Set("topper.mp4");
		Broadcast(0, rendererChangedId, nullptr);
		Check(renderers.size() == 1, "multiple sources still offer one renderer");
		Kiki::TopperUnload();
		std::puts("PASS topper: source resolution and renderer gating");
		return 0;
	}
	if (strcmp(argv[1], "unload") == 0) {
		Kiki::TopperUnload();
		Check(renderers.empty(), "unload removes the cached callback from VPX");
		Check(released[getRendererId] && released[rendererChangedId], "unload releases both message IDs");
		std::puts("PASS topper: renderer removal");
		return 0;
	}
	Check(strcmp(argv[1], "image-cache") == 0, "unknown test case");
	VPXRenderContext2D ctx {};
	ctx.window = VPXWINDOW_Topper;
	auto render = [&]() { return renderers[0].Render(&ctx, renderers[0].context); };
	Check(render() == 0 && tableQueries == 1 && errors.size() == 1,
		"missing image resolves once and falls back to other renderers");
	for (int i = 0; i < 3; ++i)
		Check(render() == 0, "unchanged missing image still falls back");
	Check(tableQueries == 1 && errors.size() == 1, "unchanged frames reuse the path and failure cache");
	imageSetting->stringDef.Set("different-topper.png");
	Check(render() == 0 && tableQueries == 2 && errors.size() == 2,
		"changing the setting resolves a new image");
	imageSetting->stringDef.Set("");
	Check(render() == 0 && tableQueries == 2 && errors.size() == 2,
		"empty setting draws nothing and performs no table lookup");
	imageSetting->stringDef.Set("different-topper.png");
	Check(render() == 0 && tableQueries == 2 && errors.size() == 2,
		"re-enabling the same image reuses the cached path and failure");
	Check(Kiki::TopperPreviewState() == -1, "preview defaults to automatic");
	Kiki::SetTopperPreviewState(2);
	Check(Kiki::TopperPreviewState() == 2, "table sets preview state");
	Kiki::SetTopperPreviewState(99);
	Check(Kiki::TopperPreviewState() == -1, "invalid preview restores automatic");
	Kiki::SetTopperPreviewState(1);
	Kiki::TopperOnGameEnd();
	Check(Kiki::TopperPreviewState() == -1, "game end clears preview");
	tablePath = "topper-test-table-b/table.vpx";
	Check(render() == 0 && tableQueries == 3 && errors.size() == 3 &&
		errors.back().find("topper-test-table-b") != std::string::npos,
		"same setting in a new table resolves against the new table folder");
	Kiki::TopperUnload();
	std::puts("PASS topper: path caching, setting changes, and table reset");
	return 0;
}
