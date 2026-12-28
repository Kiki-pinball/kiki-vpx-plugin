// license:GPLv3+
// Load the actual packaged adapter and exercise VPX's table-init -> game-start
// ordering, without a player window, emulator session, or game payload.
#include "plugins/PagedUIPlugin.h"
#include "plugins/ScriptablePlugin.h"
#include "plugins/VPXPlugin.h"
#include <kiki_host_catalog.h>
#define STRINGIFY_RAW(x) #x
#define STRINGIFY(x) STRINGIFY_RAW(x)

#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace {
void Check(bool value, const char* message)
{
	if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
struct Subscription { unsigned int id; msgpi_msg_callback callback; void* context; };
std::map<std::string, unsigned int> ids;
std::vector<Subscription> subscriptions;
// VPX dispatches worker completions on the host thread, even for zero delay.
// Calling the IC profile completion inline would make its worker join itself.
struct Pending { msgpi_timer_callback callback; void* context; };
std::mutex pendingMutex;
std::vector<Pending> pending;
void MSGPIAPI RunOnMainThread(unsigned int, double, msgpi_timer_callback callback, void* context)
{
	std::lock_guard lock(pendingMutex);
	pending.push_back({callback, context});
}
void MSGPIAPI Flush(unsigned int)
{
	std::vector<Pending> ready;
	{
		std::lock_guard lock(pendingMutex);
		ready.swap(pending);
	}
	for (const auto& item : ready) item.callback(item.context);
}
PagedUISheetDef sheet {};
ScriptClassDef* controller = nullptr;
ScriptablePluginAPI script {};
VPXPluginAPI vpx {};
std::string tablePath, contributed;
MsgSettingDef* pauseSetting = nullptr;
int pauseOverride = -1;
int refreshes = 0;
int fastFlippersOverride = -1;
MsgSettingDef* fastFlippersSetting = nullptr;
MsgSettingDef* exampleSetting = nullptr;
int exampleOverride = -1;
unsigned int MSGPIAPI GetMsg(const char* ns, const char* name)
{
	const std::string key = std::string(ns) + "/" + name;
	if (!ids.contains(key)) ids[key] = static_cast<unsigned int>(ids.size()+1);
	return ids.at(key);
}
void MSGPIAPI RegisterSheet(unsigned int, const PagedUISheetDef* value) { sheet = *value; }
void MSGPIAPI UnregisterSheet(unsigned int, const char*) { sheet = {}; }
void MSGPIAPI Refresh(unsigned int, const char*) { ++refreshes; }
PagedUIPluginAPI ui { 1, RegisterSheet, UnregisterSheet, Refresh };
void MSGPIAPI Broadcast(unsigned int, unsigned int id, void* data)
{
	if (id == GetMsg(VPXPI_NAMESPACE, VPXPI_MSG_GET_API)) *static_cast<VPXPluginAPI**>(data) = &vpx;
	else if (id == GetMsg(PAGEDUIPI_NAMESPACE, PAGEDUIPI_MSG_GET_API)) *static_cast<PagedUIPluginAPI**>(data) = &ui;
	else if (id == GetMsg(SCRIPTPI_NAMESPACE, SCRIPTPI_MSG_GET_API)) *static_cast<ScriptablePluginAPI**>(data) = &script;
}
void MSGPIAPI Subscribe(unsigned int, unsigned int id, msgpi_msg_callback callback, void* context)
{
	subscriptions.push_back({id,callback,context});
}
void MSGPIAPI Unsubscribe(unsigned int id, msgpi_msg_callback callback, void* context)
{
	std::erase_if(subscriptions, [&](const auto& s) { return s.id==id && s.callback==callback && s.context==context; });
}
void Event(const char* name)
{
	Flush(42);
	const auto id = GetMsg(VPXPI_NAMESPACE, name);
	for (const auto& s : subscriptions)
		if (s.id==id) s.callback(id,s.context,nullptr);
}
void MSGPIAPI RegisterSetting(unsigned int, MsgSettingDef* setting)
{
	if (std::strcmp(setting->propId, "PauseWithVPX") == 0) {
		pauseSetting = setting;
		setting->boolDef.Set(pauseOverride < 0 ? setting->boolDef.defVal : pauseOverride);
		return;
	}
	if (std::strcmp(setting->propId, "FixtureExample") == 0) {
		exampleSetting = setting;
		setting->boolDef.Set(exampleOverride < 0 ? setting->boolDef.defVal : exampleOverride);
		return;
	}
	if (std::strcmp(setting->propId, "FastFlippers") == 0) {
		fastFlippersSetting = setting;
		setting->boolDef.Set(fastFlippersOverride < 0 ? setting->boolDef.defVal : fastFlippersOverride);
		return;
	}
	switch (setting->type) {
	case MSGPI_SETTING_TYPE_INT: setting->intDef.Set(setting->intDef.defVal); break;
	case MSGPI_SETTING_TYPE_BOOL: setting->boolDef.Set(setting->boolDef.defVal); break;
	case MSGPI_SETTING_TYPE_STRING: setting->stringDef.Set(setting->stringDef.defVal); break;
	default: Check(false, "Unexpected setting type");
	}
}
bool Visible(const char* id)
{
	Check(sheet.GetItemCount && sheet.GetItems,"Settings sheet available");
	for (unsigned page = 0; page < sheet.GetPageCount(sheet.context); ++page) {
		PagedUIPageInfo info {};
		sheet.GetPageInfo(sheet.context,page,&info);
		std::vector<PagedUIItemDef> items(sheet.GetItemCount(sheet.context,info.id));
		sheet.GetItems(sheet.context,info.id,items.data());
		for (const auto& item : items)
			if (std::strcmp(item.id,id)==0) return !(item.flags & PAGEDUI_ITEMF_HIDDEN);
	}
	Check(false,id);
	return false;
}
bool ControllerRunning(void* instance)
{
	auto* member = std::find_if(controller->members, controller->members + controller->nMembers,
		[](const auto& entry) { return std::strcmp(entry.name.name, "Running") == 0 && !entry.nArgs; });
	Check(member != controller->members + controller->nMembers, "Controller.Running accessor");
	ScriptVariant result {};
	member->Call(instance, 0, nullptr, &result);
	return result.vBool;
}

bool RequestPause(void* instance, bool value)
{
	ScriptVariant arg {}, result {};
	arg.vBool = value;
	for (unsigned int count : { 1u, 0u }) {
		auto* member = std::find_if(controller->members, controller->members + controller->nMembers,
			[count](const auto& entry) { return std::strcmp(entry.name.name, "Pause") == 0 && entry.nArgs == count; });
		Check(member != controller->members + controller->nMembers, "Controller.Pause accessor");
		member->Call(instance, 0, count ? &arg : nullptr, &result);
	}
	return result.vBool;
}

std::string ReadScript(const std::filesystem::path& file)
{
	std::ifstream input(file, std::ios::binary);
	Check(input.good(), "Read loader");
	return std::string(std::istreambuf_iterator<char>(input), {});
}

void CheckPauseLoader(const std::filesystem::path& package)
{
	const auto fixture = package.parent_path() / ("pause-test-" + std::to_string(GetCurrentProcessId()));
	Check(std::filesystem::create_directory(fixture), "Create isolated table folder");
	tablePath = (fixture / "table.vpx").string();
	const auto loader = fixture / "kikicontroller.vbs";
	auto run = [&](const std::string& source) {
		std::ofstream(loader, std::ios::binary) << source;
		contributed.clear();
		void* instance = controller->CreateObject();
		PSC_RELEASE(controller,instance);
		Event(VPXPI_EVT_ON_GAME_END);
		Check(ReadScript(loader) == source, "Loader on disk untouched");
	};
	std::string current = ReadScript(package / "assets/kikicontroller.vbs");
	std::erase(current, '\r');
	current += "\n' local additions\n";
	for (bool windows : { false, true }) {
		if (windows) {
			for (auto offset = current.size(); offset > 0; --offset)
				if (current[offset - 1] == '\n') current.insert(offset - 1, 1, '\r');
		}
		// Reproduce the two empty defaults shipped before pause support.
		auto legacy = current;
		for (const std::string action : { "Controller.Pause = True : ", "Controller.Pause = False : " }) {
			const auto offset = legacy.find(action);
			Check(offset != std::string::npos, "Packaged default pause handler");
			legacy.erase(offset, action.size());
		}
		run(legacy);
		Check(contributed == current, "Restore both defaults and preserve local additions");
		const auto custom = legacy.find("_Paused : End Sub");
		Check(custom != std::string::npos, "Legacy callback fixture");
		legacy.insert(custom + std::strlen("_Paused : "), "CustomPause : ");
		run(legacy);
		Check(contributed == legacy, "Preserve customized callbacks verbatim");
	}
	tablePath.clear();
	std::filesystem::remove(loader);
	std::filesystem::remove(fixture);
}

void Profile(void* instance, const char* profile) {
	for (unsigned int i=0;i<controller->nMembers;++i) {
		auto& member=controller->members[i];
		if (std::strcmp(member.name.name,"ProfileId")==0 && member.nArgs==1) {
			ScriptVariant arg {}; std::string text(profile); arg.vString.string=text.data();
			member.Call(instance,0,&arg,nullptr); return;
		}
	}
	Check(false,"ProfileId setter");
}
void Call(void* instance, const char* name, ScriptVariant* arg)
{
	for (unsigned int i=0;i<controller->nMembers;++i) {
		auto& member=controller->members[i];
		if (std::strcmp(member.name.name,name)==0) {
			ScriptVariant result {};
			member.Call(instance,0,arg,&result);
			return;
		}
	}
	Check(false,name);
}
}

int main(int argc, char** argv)
{
	Check(argc==2,"Expected staged DLL path");
	namespace fs = std::filesystem;
	const auto staged = fs::absolute(argv[1]).lexically_normal();
	const auto fixture = fs::current_path() / ("settings-" + std::to_string(GetTickCount64()) + "-" + std::to_string(GetCurrentProcessId()));
	Check(fs::create_directory(fixture), "Fresh settings fixture");
	fs::copy(staged.parent_path(), fixture / "plugin", fs::copy_options::recursive);
	const auto path = fixture / "plugin" / staged.filename();
	const auto system = path.parent_path() / "systems" / "001";
	fs::create_directories(system);
	std::ofstream(system / "example_le-1.0.json") << R"({"schema":1,"abi":2,"system":"fixture","profile":"EXAMPLE_LE/1.0","fast_flippers":true,"option_key":"FixtureExample","option_label":"Example","option_description":"Example setting","option_variable":"KIKI_FIXTURE_EXAMPLE"})";
	HMODULE dll=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
	Check(dll!=nullptr,"Load packaged plugin and its dependencies");
	auto load=reinterpret_cast<void(MSGPIAPI*)(unsigned int,const MsgPluginAPI*)>(GetProcAddress(dll,"KikiPluginLoad"));
	auto unload=reinterpret_cast<void(MSGPIAPI*)()>(GetProcAddress(dll,"KikiPluginUnload"));
	Check(load && unload,"Plugin entry points");
	vpx.GetTableInfo=[](VPXTableInfo* info) { info->path = tablePath.empty() ? nullptr : tablePath.c_str(); };
	vpx.RunScript=[](const char* source) { contributed = source; };
	script.version=1;
	script.RegisterScriptClass=[](ScriptClassDef* def) { controller=def; def->name.id=1; };
	script.RegisterScriptArrayType=[](ScriptArrayDef*) {};
	script.UnregisterScriptClass=[](ScriptClassDef*) {};
	script.UnregisterScriptArrayType=[](ScriptArrayDef*) {};
	script.SubmitTypeLibrary=[](unsigned int) {};
	script.SetCOMObjectOverride=[](const char*,const ScriptClassDef*) {};
	script.OnError=[](unsigned int,const char* message) { Check(false,message); };
	MsgPluginAPI msg {};
	msg.version=1;
	msg.GetMsgID=GetMsg; msg.BroadcastMsg=Broadcast;
	msg.GetEndpointInfo=[](unsigned int,MsgEndpointInfo* info) { info->id="Kiki"; };
	msg.ReleaseMsgID=[](unsigned int) {};
	msg.SubscribeMsg=Subscribe; msg.UnsubscribeMsg=Unsubscribe;
	msg.RegisterSetting=RegisterSetting;
	msg.RunOnMainThread=RunOnMainThread;
	msg.FlushPendingCallbacks=Flush;
	load(42,&msg);
	Check(!exampleSetting, "No optional settings at plugin load");
	const auto runtime = GetModuleHandleA(KIKI_HOST_LIBRARY_NAME ".dll");
	Check(runtime != nullptr, "Plugin imports the selected engine");
	wchar_t runtimePath[32768]{};
	const auto length = GetModuleFileNameW(runtime, runtimePath, 32768);
	Check(length && length < 32768, "Resolve the loaded runtime path");
	const auto expectedRuntime = (path.parent_path() / KIKI_HOST_LIBRARY_NAME ".dll").lexically_normal();
	const auto loadedRuntime = std::filesystem::path(runtimePath).lexically_normal();
	std::printf("Loaded runtime: %s\n", loadedRuntime.string().c_str());
	Check(_wcsicmp(loadedRuntime.c_str(), expectedRuntime.c_str()) == 0,
		"Plugin must load the packaged runtime beside it");
    auto identity = reinterpret_cast<decltype(&kiki_host_get_identity)>(
        GetProcAddress(runtime, STRINGIFY(kiki_host_get_identity)));
    kiki_host_identity info{sizeof(info), KIKI_HOST_ABI};
    Check(identity && !identity(&info) && !std::strcmp(info.build, KIKI_HOST_BUILD_ID),
          "Packaged runtime build must match the plugin");
	Check(controller!=nullptr,"Controller registered");
	CheckPauseLoader(path.parent_path());
	Check(pauseSetting && pauseSetting->boolDef.Get() && Visible("PauseWithVPX"), "Pause defaults on");
	Check(!Visible("Section.SecondScreen") && !Visible("Section.Projection"),"Capabilities initially absent");
	Check(!Visible("FastFlippers"),"Fast flippers hidden before table opt-in");
	void* instance=controller->CreateObject();
	Check(!ControllerRunning(instance), "Registering the plugin must leave the runtime stopped");
	Check(RequestPause(instance, true), "Default pause request");
	pauseOverride = 0;
	Event(VPXPI_EVT_ON_GAME_START);
	Check(!RequestPause(instance, false), "Opting out during pause still permits resume");
	Check(!RequestPause(instance, true), "Table opt-out ignores pause");
	pauseOverride = -1;
	Event(VPXPI_EVT_ON_GAME_START);
	Check(RequestPause(instance, true) && !RequestPause(instance, false), "Default restored after opt-out");
	ScriptVariant arg {};
	arg.vBool=true;
	Call(instance,"ConfigureSecondScreen",&arg);
	Call(instance,"ConfigureFastFlippers",&arg);
	Check(Visible("FastFlippers"),"Adapter declaration exposes fast flippers");
	char definition[]=R"({"version":1,"source":3,"size":[848,480],"regions":[{"id":100,"rect":[0,0,32,32]}]})";
	arg.vString.string=definition;
	Call(instance,"ConfigureDisplayRegions",&arg);
	Check(Visible("Section.SecondScreen") && Visible("ProjectionBrightness"),"Table initialization declares capabilities");
	Check(fastFlippersSetting && !fastFlippersSetting->boolDef.Get(), "Other games retain default-off");
	tablePath = (fixture / "table.vpx").string();
	Profile(instance,"EXAMPLE_LE/1.0");
	Event(VPXPI_EVT_ON_GAME_START);
    Check(!exampleSetting && !fastFlippersSetting->boolDef.Get(),
          "An adjacent legacy provider cannot supply settings");
    Check(!ControllerRunning(instance), "Unknown profiles cannot start a runtime");
	// Current VPX broadcasts this AFTER the table's Init script.
	Event(VPXPI_EVT_ON_GAME_START);
	Check(Visible("Section.SecondScreen") && Visible("ProjectionBrightness"),"Game-start notification must preserve initialized capabilities");
	Check(Visible("FastFlippers"),"Game start preserves fast-flipper opt-in");
	Check(Visible("SecondScreenPreview") && !Visible("SecondScreenX"),"Preview toggle is reachable, adjustments initially hidden");
	Event(VPXPI_EVT_ON_GAME_END);
	Check(!Visible("Section.SecondScreen") && !Visible("Section.Projection"),"Table end clears capabilities");
	Check(!Visible("FastFlippers"),"Table end clears fast-flipper opt-in");
	Event(VPXPI_EVT_ON_GAME_START);
	Check(!Visible("Section.SecondScreen") && !Visible("Section.Projection"),"Next unsupported table does not inherit capabilities");
	Check(!Visible("FastFlippers"),"Unsupported next table does not inherit fast flippers");
	// Also retain compatibility with hosts that notify before table Init.
	arg.vBool=true; Call(instance,"ConfigureSecondScreen",&arg);
	Call(instance,"ConfigureFastFlippers",&arg);
	Check(Visible("Section.SecondScreen"),"Declaration after start is also supported");
	PSC_RELEASE(controller,instance);
	unload();
	Check(subscriptions.empty(),"Plugin detaches event callbacks");
	load(42,&msg);
	Check(!Visible("Section.SecondScreen"),"Reload starts without stale capabilities");
	Check(!Visible("FastFlippers"),"Reload clears fast-flipper opt-in");
	unload();
	Check(pending.empty(), "Unload drains queued host callbacks");
	auto setPaused = reinterpret_cast<decltype(&kiki_host_set_paused)>(
		GetProcAddress(runtime, STRINGIFY(kiki_host_set_paused)));
	Check(setPaused && setPaused(nullptr, 1) == KIKI_HOST_INVALID,
		"Bundled runtime validates pause requests");
	FreeLibrary(dll);
	std::puts("PASS: packaged plugin preserves table-init capabilities across game start and clears them at end/reload");
}
