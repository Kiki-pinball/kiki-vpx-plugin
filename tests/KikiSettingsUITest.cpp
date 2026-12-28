// license:GPLv3+
#include "KikiSettingsUI.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <future>

namespace {
void Check(bool value, const char* message)
{
	if (!value) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
MSGPI_BOOL_VAL_SETTING(preview, "SecondScreenPreview", "Show second screen", "", true, false);
MSGPI_INT_VAL_SETTING(x, "SecondScreenX", "Horizontal position", "", true, 0, 100, 1);
MSGPI_INT_VAL_SETTING(y, "SecondScreenY", "Vertical position", "", true, 0, 100, 58);
const char* sizes[] = { "Small", "Medium", "Large" };
MSGPI_ENUM_VAL_SETTING(size, "SecondScreenSize", "Size", "", true, 0, 3, sizes, 1);
MSGPI_INT_VAL_SETTING(brightness, "ProjectionBrightness", "Brightness", "", true, 0, 500, 100);
MSGPI_BOOL_VAL_SETTING(debug, "Debug", "Debug Logs", "", true, false);
MSGPI_STRING_VAL_SETTING(debugPath, "DebugPath", "Debug Path", "", true, "", 100);
MSGPI_BOOL_VAL_SETTING(control, "Control", "Control", "", true, false);
MSGPI_STRING_VAL_SETTING(port, "ControlPort", "Port", "", true, "47800", 20);
MSGPI_BOOL_VAL_SETTING(ic, "IcOnline", "IC", "", true, false);
MSGPI_BOOL_VAL_SETTING(fast, "FastFlippers", "Fast flippers", "", true, false);
MSGPI_STRING_VAL_SETTING(uuid, "PlayerUuid", "UUID", "", true, "", 100);
MSGPI_STRING_VAL_SETTING(image, "TopperImage", "Image", "", true, "", 100);
MSGPI_STRING_VAL_SETTING(video, "TopperVideo", "Video", "", true, "", 100);
MSGPI_STRING_VAL_SETTING(layout, "TopperLayout", "Layout", "", true, "", 100);
MSGPI_STRING_VAL_SETTING(rect, "TopperScreenRect", "Rectangle", "", true, "", 100);
MSGPI_STRING_VAL_SETTING(images, "ImagesPath", "Images", "", true, "", 100);

PagedUISheetDef sheet {};
int registrations = 0, refreshes = 0, unregistrations = 0;
bool apiAvailable = true;
std::vector<PagedUIItemDef> Items(const char* page = nullptr)
{
	std::vector<PagedUIItemDef> items;
	for (unsigned i = 0; i < sheet.GetPageCount(sheet.context); ++i) {
		PagedUIPageInfo info {};
		sheet.GetPageInfo(sheet.context, i, &info);
		if (page && std::strcmp(page, info.id)) continue;
		std::vector<PagedUIItemDef> part(sheet.GetItemCount(sheet.context, info.id));
		sheet.GetItems(sheet.context, info.id, part.data());
		items.insert(items.end(), part.begin(), part.end());
	}
	return items;
}
bool On(const char* page, const char* key)
{
	for (const auto& item : Items(page)) if (!std::strcmp(item.id, key)) return true;
	return false;
}
PagedUIItemDef Find(const char* id)
{
	for (const auto& item : Items())
		if (std::strcmp(item.id, id) == 0) return item;
	Check(false, id);
	return {};
}
bool Visible(const char* id) { return !(Find(id).flags & PAGEDUI_ITEMF_HIDDEN); }
void Toggle(const char* id) { auto item = Find(id); item.action.Run(item.context); }
void SetBool(const char* id, bool value) { auto item = Find(id); item.boolProp.Set(item.context, value); }
void SetText(const char* id, const char* value) { auto item = Find(id); item.stringProp.Set(item.context, value); }

void MSGPIAPI RegisterSheet(unsigned int, const PagedUISheetDef* value)
{
	sheet = *value;
	++registrations;
	Check(std::strcmp(sheet.id, "settings") == 0, "Must reuse legacy persistence keys");
	Check(sheet.isRoot == 1 && sheet.GetPageCount(sheet.context) > 1, "Plugin landing page");
	// The real host initializes all enumerated host properties, including hidden
	// properties. Simulate persisted per-table values on registration.
	for (const auto& item : Items()) {
		if (item.type == PAGEDUI_ITEM_ACTION || item.type == PAGEDUI_ITEM_INFO ||
		    item.type == PAGEDUI_ITEM_SUBPAGE || item.storage == PAGEDUI_STORAGE_PLUGIN) continue;
		Check(item.storage == PAGEDUI_STORAGE_HOST, "Must retain host save behavior");
		if (std::strcmp(item.id, "SecondScreenX") == 0) item.intProp.Set(item.context, 77);
		if (std::strcmp(item.id, "ProjectionBrightness") == 0) item.intProp.Set(item.context, 240);
	}
}
void MSGPIAPI UnregisterSheet(unsigned int, const char*) { ++unregistrations; }
void MSGPIAPI Refresh(unsigned int, const char*) { ++refreshes; }
PagedUIPluginAPI ui { 1, RegisterSheet, UnregisterSheet, Refresh };
unsigned int MSGPIAPI GetMessage(const char* ns, const char* name)
{
	Check(std::strcmp(ns, "PagedUI") == 0 && std::strcmp(name, "GetAPI:1") == 0, "Optional API lookup");
	return 1;
}
void MSGPIAPI Broadcast(unsigned int, unsigned int, void* data)
{
	*static_cast<PagedUIPluginAPI**>(data) = apiAvailable ? &ui : nullptr;
}
void MSGPIAPI Release(unsigned int) {}
const auto mainThread = std::this_thread::get_id();
std::promise<std::pair<msgpi_timer_callback, void*>> pending;
msgpi_timer_callback poll = nullptr;
void* pollContext = nullptr;
int logins = 0, requests = 0, pairedLogins = 0, decisions = 0, checks = 0;
void MSGPIAPI Run(unsigned int, double delay, msgpi_timer_callback callback, void* context) {
	if (delay > 0) { poll = callback; pollContext = context; return; }
	if (std::this_thread::get_id() == mainThread) callback(context);
	else pending.set_value({callback, context});
}
void MSGPIAPI Flush(unsigned int) {}
}

int main()
{
	MsgPluginAPI msg {};
	msg.GetMsgID = GetMessage;
	msg.BroadcastMsg = Broadcast;
	msg.ReleaseMsgID = Release;
	msg.RunOnMainThread = Run;
	msg.FlushPendingCallbacks = Flush;
	Kiki::SettingsUI settings;
	settings.Load(&msg, 9);
	settings.SetIcActions([] { ++logins; return std::string("Scan queued"); },
	                      [](uint32_t action, const char* ticket, kiki_host_ic_pair_state* result) -> int32_t {
		                      if (action == KIKI_IC_PROFILE) return KIKI_HOST_NOT_FOUND;
#ifdef KIKI_IC_MODE
		                      if (action >= KIKI_IC_MODE) return KIKI_HOST_INVALID; // Older runtime
#endif
#ifdef KIKI_IC_CONNECT
		                      if (action == KIKI_IC_CONNECT) {
			                      result->state = KIKI_IC_CODE;
			                      std::strcpy(result->ticket, "direct");
			                      std::strcpy(result->message, "K7PM");
			                      return 0;
		                      }
		                      if (action == KIKI_IC_CHECK && !std::strcmp(ticket, "direct")) {
			                      result->state = KIKI_IC_LINKED;
			                      std::strcpy(result->uuid, "player-id");
			                      std::strcpy(result->username, "roger");
			                      std::strcpy(result->message, "Connected to Roger");
			                      return 0;
		                      }
		                      if (action == KIKI_IC_DISCONNECT) {
			                      Check(!std::strcmp(ticket, "player-id"), "Remove only the displayed player");
			                      result->state = KIKI_IC_CLOSED;
			                      std::strcpy(result->message, "Disconnected");
			                      return 0;
		                      }
#endif
		                      if (action == KIKI_IC_BEGIN) ++requests;
		                      else Check(!std::strcmp(ticket, "approval"), "Keep the confirmation ticket");
		                      if (action == KIKI_IC_CHECK && ++checks == 1) return KIKI_HOST_IO_ERROR;
		                      if (action == KIKI_IC_ACCEPT) {
			                      ++decisions;
			                      result->state = KIKI_IC_LINKED;
			                      std::strcpy(result->message, "Paired with @roger");
			                      return 0;
		                      }
		                      Check(action == KIKI_IC_BEGIN || action == KIKI_IC_CHECK, "First click wins");
		                      std::strcpy(result->ticket, "approval");
		                      result->state = KIKI_IC_PENDING;
		                      std::strcpy(result->message, "Confirm @roger");
		                      return 0;
	                      }, [] { ++pairedLogins; return std::string("Paired scan"); });
	const std::vector<MsgSettingDef*> defs { &preview, &x, &y, &size, &brightness, &debug, &debugPath,
		&control, &port, &ic, &fast, &uuid, &image, &video, &layout, &rect, &images };
	settings.Register(defs);
	auto finish = [] {
		auto callback = pending.get_future().get();
		callback.first(callback.second);
		pending = {};
	};
	finish(); // Cached profile lookup.
	Check(registrations == 1, "Sheet registered");
	Check(On("main","Section.Players") && Find("Section.Players").type == PAGEDUI_ITEM_SUBPAGE &&
	      !std::strcmp(Find("Section.Players").subpage.pageId, "players") &&
	      On("players","Section.Account") && On("players","Section.Local") &&
	      On("account","Ic.Pair") && On("advanced","Section.Files") && On("files","ImagesPath") &&
	      !On("main","Ic.Pair") && !On("main","ImagesPath"), "Native subpage navigation");
	Check(Visible("Ic.Pair") && Visible("Ic.Login") && !logins && !requests, "IC requires an explicit action");
#ifdef KIKI_IC_CONNECT
	Toggle("Ic.Pair");
	finish();
	Check(poll && !std::strcmp(Find("Ic.PairStatus").label, "K7PM"), "Direct connect shows the code");
	poll(pollContext);
	finish();
	Check(Visible("Ic.Remove") && !std::strcmp(Find("Ic.PairStatus").label, "Connected to Roger") &&
	      !decisions && !pairedLogins, "Direct match needs no approval and sends no login");
	Toggle("Ic.Remove");
	Check(Visible("Ic.Keep") && std::strstr(Find("Ic.PairStatus").label, "@roger"), "Identify the connection first");
	Toggle("Ic.Disconnect");
	finish();
	Check(!std::strcmp(Find("Ic.PairStatus").label, "Disconnected"), "Connection removed");
	Toggle("Ic.Approval");
	Toggle("Ic.Approval");
#else
	Toggle("Ic.Pair");
	Toggle("Ic.Pair");
#endif
	auto [done, context] = pending.get_future().get();
	done(context);
	Check(!logins && requests == 1 && Visible("Ic.Cancel") && !std::strcmp(Find("Ic.PairStatus").label, "Confirm @roger"),
	      "One pairing request, no automatic login");
	Check(poll != nullptr, "Poll scheduled");
	pending = {};
	poll(pollContext);
	auto failed = pending.get_future().get();
	failed.first(failed.second);
	Check(std::strstr(Find("Ic.PairStatus").label, "Retrying") && Visible("Ic.Cancel"), "Transient error keeps ticket");
	pending = {};
	poll(pollContext);
	Toggle("Ic.Pair");
	Toggle("Ic.Cancel");
	auto completePoll = pending.get_future().get();
	pending = {};
	completePoll.first(completePoll.second);
	Check(!std::strcmp(Find("Ic.PairStatus").label, "Accepting pairing..."), "Decision retained during poll");
	auto completeAccept = pending.get_future().get();
	completeAccept.first(completeAccept.second);
	Check(decisions == 1 && !std::strcmp(Find("Ic.PairStatus").label, "Paired with @roger"),
	      "Accept is handled once after the poll");
	Toggle("Ic.Login");
	Check(logins == 1 && requests == 1 && !std::strcmp(Find("Ic.LoginStatus").label, "Scan queued"),
	      "Local login does not request a code");
	Toggle("Ic.LinkedLogin");
	settings.PairedLoginKey(true);
	settings.PairedLoginKey(true);
	settings.PairedLoginKey(false);
	Check(pairedLogins == 2 && logins == 1 && requests == 1, "Menu and key use one paired scan per press");
	fast_Set(1);
	Check(!Visible("FastFlippers"), "Saved enabled preference cannot opt an unsupported table in");
	settings.SetFastFlippersAvailable(true);
	Check(Visible("FastFlippers") && fast_Val == 1, "Adapter opt-in reveals retained preference");
	SetBool("FastFlippers", false);
	Check(Visible("FastFlippers"), "Turning fast flippers off keeps the opt-in table's control accessible");
	Check(!Visible("Section.Projection") && !Visible("ProjectionBrightness"), "Non-projector table hidden");
	Check(!Visible("Section.SecondScreen"), "Unsupported table preview hidden");
	Check(x_Val == 77 && brightness_Val == 240, "Hidden saved values loaded");
	settings.SetProjectionAvailable(true);
	settings.SetSecondScreenAvailable(true);
	Check(Visible("Section.Projection") && Visible("ProjectionBrightness"), "Authored projections exposed");
	Check(Visible("SecondScreenPreview") && !Visible("SecondScreenX") && !Visible("SecondScreenSize"), "Disabled preview hides adjustments");
	SetBool("SecondScreenPreview", true);
	Check(Visible("SecondScreenX") && Visible("SecondScreenY") && Visible("SecondScreenSize"), "Enabled preview reveals adjustments");
	Check(Find("SecondScreenSize").enumProp.nValues == 3, "Size choices retained");
	Check(On("displays","Section.SecondScreen") && On("second","SecondScreenX") && x_Val == 77,
	      "Display subpage keeps saved position");
	SetBool("SecondScreenPreview", false);
	Check(!Visible("SecondScreenX") && x_Val == 77 && brightness_Val == 240, "Hide preserves other values");
	Check(!On("main","Debug") && On("diagnostics","Debug"), "Diagnostics live on a subpage");
	Check(Visible("Debug") && !Visible("DebugPath") && !Visible("ControlPort"), "Diagnostic dependents hidden");
	SetBool("Debug", true); SetBool("Control", true);
	Check(Visible("DebugPath") && Visible("ControlPort"), "Diagnostic dependents exposed");
	Check(!Visible("PlayerUuid"), "IC details hidden while offline");
	SetBool("IcOnline", true);
	Check(Visible("PlayerUuid"), "IC details exposed");
	Check(On("displays","Section.Topper") && On("topper","TopperImage"), "Topper is a display page");
	Check(Visible("TopperImage") && !Visible("TopperScreenRect"), "Unconfigured topper image adjustments hidden");
	SetText("TopperImage", "image.png");
	Check(Visible("TopperScreenRect"), "Image adjustments exposed");
	SetText("TopperVideo", "video.mp4");
	Check(!Visible("TopperScreenRect"), "Overridden image adjustments hidden");
	settings.ResetTable();
	Check(!Visible("FastFlippers") && fast_Val == 0, "Next table hides fast flippers without changing preference");
	Check(!Visible("Section.Projection") && !Visible("Section.SecondScreen"), "Capabilities reset between tables");
	Check(registrations == 1 && refreshes > 8, "Visibility refreshes never re-register or reload settings");
	settings.Unload();
	Check(unregistrations == 1, "Sheet callbacks detached");
	apiAvailable = false;
	settings.Load(&msg, 9); settings.Register(defs); settings.ResetTable(); settings.Unload();
	Check(registrations == 1 && unregistrations == 1, "Legacy host remains supported");
	apiAvailable = true; ui.version = 2;
	settings.Load(&msg, 9); settings.Register(defs); settings.Unload();
	Check(registrations == 1, "Unknown API version rejected");
#ifdef KIKI_IC_MODE
	ui.version = 1;
	pending = {};
	settings.Load(&msg, 9);
	static bool online = false, created = false, owner = false, removed = false, saved = false;
	static int explicitScans = 0;
	settings.SetIcActions([] { ++logins; return std::string("Local scan"); },
		[](uint32_t action, const char* args, kiki_host_ic_pair_state* result) -> int32_t {
			result->state = KIKI_IC_CLOSED;
			if (action == KIKI_IC_PROFILE) {
				if (!owner) return KIKI_HOST_NOT_FOUND;
				result->state = KIKI_IC_LINKED;
				std::strcpy(result->uuid, "online");
				std::strcpy(result->name, "Alex");
				std::strcpy(result->initials, "AX");
				return 0;
			}
			if (action == KIKI_IC_RESULTS) {
				const bool account = !std::strcmp(args, "synced");
				Check(account || !std::strcmp(args, "local"), "Results scoped to requested player");
				std::strcpy(result->uuid, account ? "online" : "local");
				std::strcpy(result->message, "Game reports");
				std::strcpy(result->avatar, account ?
					"DEMO\tfinal\t19876543210\tsession\t3\t1\t1000\nDEMO\tscore\t19876543210\n"
					"DEMO\taward\tBALL_1\nDEMO\taward\tBALL_2\nDEMO\taward\tBALL_3\nDEMO\taward\tBALL_4\n" :
					"DEMO\tscore\t9876\n");
				return 0;
			}
			if (action == KIKI_IC_INVITE || action == KIKI_IC_SAVE_GUEST || action == KIKI_IC_REMOVE_GUEST) {
				if (action != KIKI_IC_INVITE) Check(!std::strcmp(args, "guest-id"), "Guest action by id");
				if (action == KIKI_IC_SAVE_GUEST) saved = true;
				if (action == KIKI_IC_REMOVE_GUEST) removed = true;
				std::strcpy(result->code, "7AGK");
				result->seconds = 60;
				if (!removed) std::strcpy(result->avatar, saved ? "guest-id\tvisitor\t1\n" : "guest-id\tvisitor\t0\n");
				return 0;
			}
			if (action == KIKI_IC_USE_ONLINE || action == KIKI_IC_USE_LOCAL) online = action == KIKI_IC_USE_ONLINE;
			if (action == KIKI_IC_MODE || action == KIKI_IC_USE_ONLINE || action == KIKI_IC_USE_LOCAL) {
				result->seconds = online;
				return 0;
			}
			if (action == KIKI_IC_ADD_PLAYER) {
				Check(!std::strcmp(args,"state\t\tRiley\tRLY"),"Pass the local name and initials to the runtime");
				created = true;
			}
			if (action == KIKI_IC_PLAYERS || action == KIKI_IC_ADD_PLAYER) {
				if (created) {
					std::strcpy(result->uuid,"local");
					std::strcpy(result->avatar,"local\tRiley\tRLY\n");
				}
				return 0;
			}
			return KIKI_HOST_INVALID;
		}, [] { ++pairedLogins; return std::string("Online scan"); }, [] { return std::string("state"); },
		[](const char* id) { if (!std::strcmp(id,"local")) ++explicitScans; return std::string("Scan"); });
	settings.Register(defs);
	finish();
	Check(!On("players","Ic.Login") && !On("players","Ic.LinkedLogin") &&
	      !std::strcmp(Find("Section.Local").label,"Create local player") && On("players","Ic.Anonymous"),
	      "No empty login action before setup");
	Toggle("Local.Add");
	SetText("Local.Name","Riley"); SetText("Local.Initials","RLY");
	Toggle("Local.Save");
	Check(created && !std::strcmp(Find("Ic.Login").label,"Log in as Riley (RLY)"),"First local player becomes the default");
	settings.PairedLoginKey(true); settings.PairedLoginKey(false);
	Check(logins == 2 && pairedLogins == 2,"Local shortcut reads runtime mode");
	Toggle("Ic.UseOnline");
	settings.PairedLoginKey(true); settings.PairedLoginKey(false);
	Check(logins == 2 && pairedLogins == 3 && !On("players","Ic.Login"),"Kiki IC shortcut never falls back to local");
	Toggle("Local.Login");
	Check(explicitScans == 1 && online,"Local players can join without disabling online players");
	owner = true;
	sheet.BeginEdit(sheet.context);
	Check(!std::strcmp(Find("Ic.LinkedLogin").label,"Log in as Alex (AX)"),"Refresh the paired owner on entry");
	Toggle("Ic.Records"); finish();
	Check(On("account","Results.Next") && !On("local","Results.1") &&
	      std::strstr(Find("Results.1").label,"P3 / Final 19,876,543,210"),"Full game score and reported slot");
	Toggle("Results.Next");
	Check(!On("account","Results.Next") && On("account","Results.Prev") &&
	      std::strstr(Find("Results.1").label, "BALL 4"),"Show remaining awards");
	Toggle("Local.Recent"); finish();
	Check(!On("account","Results.1") && std::strstr(Find("Results.1").label, "Best 9,876"),"Separate local records");
	Toggle("Guests.Invite"); finish();
	Check(On("guests","Guests.Save") && std::strstr(Find("Guests.Code").label,"7AGK"),"Invite visitors");
	Toggle("Guests.Save"); finish();
	Check(saved && !On("guests","Guests.Save"),"Save a visitor once");
	Toggle("Guests.Remove");
	Check(!removed && On("guests","Guests.Keep"),"Confirm removal before revoking access");
	Toggle("Guests.Remove"); finish();
	Check(removed && !On("guests","Guests.Picker"),"Removed visitor is no longer listed");
	Toggle("Local.Mode");
	Check(!online && !On("account","Ic.Pair"),"Local-only mode hides network actions");
	settings.Unload();
#endif
	std::puts("PASS: player actions, native subpages, retained host settings, capability resets and legacy support");
}
