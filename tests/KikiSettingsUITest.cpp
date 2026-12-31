// license:GPLv3+
#include "KikiSettingsUI.h"
#include "KikiVpxPairing.h"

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
std::string Draft(const char* page, const char* field)
{
	const auto prefix = std::string(field) + ".";
	for (const auto& item : Items(page)) {
		const std::string id = item.id;
		if (id.starts_with(prefix) && id.size() > prefix.size() &&
		    id.find_first_not_of("0123456789", prefix.size()) == std::string::npos) return id;
	}
	Check(false, field);
	return {};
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
	using Kiki::CompletedVpxPairing;
	Check(CompletedVpxPairing(KIKI_IC_CHECK, 0, KIKI_IC_LINKED) &&
	      CompletedVpxPairing(KIKI_IC_ACCEPT, 0, KIKI_IC_LINKED), "Direct and approved pairings notify Gadget");
#ifdef KIKI_IC_CONNECT
	Check(CompletedVpxPairing(KIKI_IC_CONNECT, 0, KIKI_IC_LINKED), "Immediate pairing notifies Gadget");
#endif
	Check(!CompletedVpxPairing(KIKI_IC_PROFILE, 0, KIKI_IC_LINKED) &&
	      !CompletedVpxPairing(KIKI_IC_ACCEPT, 1, KIKI_IC_LINKED) &&
	      !CompletedVpxPairing(KIKI_IC_BEGIN, 0, KIKI_IC_CODE) &&
	      !CompletedVpxPairing(KIKI_IC_CHECK, 0, KIKI_IC_PENDING) &&
	      !CompletedVpxPairing(KIKI_IC_CANCEL, 0, KIKI_IC_CLOSED),
	      "Profile reads and unsuccessful attempts leave Gadget preferences alone");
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
		pending = {};
		callback.first(callback.second);
	};
	finish(); // Cached profile lookup.
	Check(registrations == 1, "Sheet registered");
	Check(On("main","Section.Players") && Find("Section.Players").type == PAGEDUI_ITEM_SUBPAGE &&
	      !std::strcmp(Find("Section.Players").subpage.pageId, "players") &&
	      On("players","Section.Login") && On("login","Section.Account") && On("login","Section.Local") &&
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
	static int explicitScans = 0, accountScans = 0;
	static bool localTable = false;
	static bool hasFocus = true, typing = false;
	static std::array<bool, 512> held {};
	const Kiki::PlayerKeyboard keyboard {
		[](int* count) -> const bool* { *count = static_cast<int>(held.size()); return held.data(); },
		[](int code) { return code == 4 || code == 158 ? "A" : code == 5 ? "B" : ""; },
		[](const char* text) { return !std::strcmp(text, "A") ? 4 : !std::strcmp(text, "B") ? 5 : 0; },
		[]() -> void* { return hasFocus ? &held : nullptr; },
		[](void*) { return typing; }
	};
	Check(keyboard.Code(keyboard.Name(158)) == 158 && !keyboard.Code("Scan -2") &&
	      !keyboard.Code("Scan 5x") && !keyboard.Code("Scan 512"), "Ambiguous names preserve the physical key");
	settings.SetPlayerKeys({}, keyboard);
	settings.SetPlayerTable("DEMO", false);
	settings.SetIcActions([] { ++logins; return std::string("Local scan"); },
		[](uint32_t action, const char* args, kiki_host_ic_pair_state* result) -> int32_t {
			result->state = KIKI_IC_CLOSED;
			if (localTable) Check(action == KIKI_IC_MODE || action == KIKI_IC_PLAYERS ||
				(action == KIKI_IC_RESULTS && args && !std::strcmp(args, "local")),
				"A local table must not read account results or request online actions");
			if (action == KIKI_IC_PROFILE) {
				if (!owner) return KIKI_HOST_NOT_FOUND;
				result->state = KIKI_IC_LINKED;
				std::strcpy(result->uuid, "online");
				std::strcpy(result->name, "Alex");
				std::strcpy(result->initials, "AX");
				return 0;
			}
			if (action == KIKI_IC_RESULTS) {
				const bool account = !std::strcmp(args, "paired");
				Check(account || !std::strcmp(args, "local"), "Results scoped to requested player");
				std::strcpy(result->uuid, account ? "online" : "local");
				std::strcpy(result->message, "Game reports");
				std::strcpy(result->avatar, account ?
					"DEMO\tfinal\t19876543210\tsession\t3\t1\t1000\n" :
					"OTHER\tscore\t123456\nOTHER\taward\tWRONG_GAME\nDEMO\tscore\t9876\n"
					"DEMO\tfinal\t4500\tsession\t1\t3\t1001\nDEMO\taward\tBALL_1\n"
					"DEMO\taward\tBALL_2\nDEMO\taward\tBALL_3\nDEMO\taward\tBALL_4\n");
				return 0;
			}
			if (action == KIKI_IC_BEGIN || action == KIKI_IC_CHECK) {
				std::strcpy(result->ticket, "sample");
				result->seconds = 23;
				if (action == KIKI_IC_BEGIN) {
					result->state = KIKI_IC_CODE;
					std::strcpy(result->code, "K7PM");
				} else {
					result->state = KIKI_IC_PENDING;
					std::strcpy(result->name, "Morgan");
					std::strcpy(result->username, "morgan");
				}
				return 0;
			}
			if (action == KIKI_IC_CANCEL) return 0;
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
		[](const char* id) { if (!std::strcmp(id,"local")) ++explicitScans; return std::string("Scan"); },
		[](const char* id) { if (!std::strcmp(id, "online")) ++accountScans; return std::string("Account scan"); });
	settings.Register(defs);
	finish();
	Check(!On("login","Ic.Login") && !On("login","Ic.LinkedLogin") &&
	      !std::strcmp(Find("Section.Local").label,"Create local player") && On("players","Ic.Anonymous"),
	      "No empty login action before setup");
	Check(!Visible("Ic.Ask") && Find("Ic.Ask").storage == PAGEDUI_STORAGE_PLUGIN,
	      "An empty local sheet still opts into VPX edit callbacks");
	sheet.BeginEdit(sheet.context);
	Check(On("players", "Section.Keys") && On("keys", "Keys.Slot4") && !On("keys", "Keys.Slot5") &&
	      !std::strcmp(Find("Keys.Create").tooltip, "This player is local only."), "Four shortcuts and local explanation");
	Toggle("Keys.Slot1");
	Check(On("keys", "Keys.Empty") && !On("keys", "Keys.Save"), "Unconfigured player slot");
	Toggle("Keys.Create");
	const auto firstName = Draft("keys", "Local.Name");
	Check(!firstName.empty() && !std::strcmp(Find("Local.Away").label, "Play on other cabinets") &&
	      std::strstr(Find("Local.CreateProfile").label, "ic.kiki-pinball.com") &&
	      !std::strcmp(Find("Local.Benefits").label, "Share scores, compare achievements, or take your profile to another PC."),
	      "Local creation includes Kiki IC direction");
	Toggle("Local.Cancel");
	Toggle("Keys.Create");
	const auto nextName = Draft("keys", "Local.Name");
	Check(nextName != firstName, "A new player does not inherit the previous Undo snapshot");
	SetText(nextName.c_str(),"Riley"); SetText(Draft("keys","Local.Initials").c_str(),"RLY");
	Toggle("Local.Save"); finish();
	Check(!Draft("keys", "Keys.Player").empty() && On("keys", "Keys.Capture"), "Resume the chosen slot after creating a player");
	Toggle("Keys.Cancel");
	sheet.EndEdit(sheet.context, 0);
	Toggle("Local.Add"); Toggle("Local.Cancel");
	Check(created && !std::strcmp(Find("Ic.Login").label,"Log in as Riley (RLY)"),"First local player becomes the default");
	settings.PairedLoginKey(true); settings.PairedLoginKey(false);
	Check(logins == 2 && pairedLogins == 2,"Local shortcut reads runtime mode");
	Toggle("Ic.UseOnline");
	settings.PairedLoginKey(true); settings.PairedLoginKey(false);
	Check(logins == 2 && pairedLogins == 3 && On("login","Ic.Login"),"Kiki IC shortcut never falls back to local");
	Toggle("Local.Login");
	Check(explicitScans == 1 && online,"Local players can join without disabling online players");
	owner = true;
	sheet.BeginEdit(sheet.context);
	Check(!std::strcmp(Find("Ic.LinkedLogin").label,"Log in as Alex (AX)"),"Refresh the paired owner on entry");
	finish();
	Check(On("players", "Section.Highlights") && On("players", "Results.Best.2") &&
	      !std::strcmp(Find("Results.Best.1").label, "1.  Alex (Kiki IC)    19,876,543,210 *") &&
	      !std::strcmp(Find("Results.Best.2").label, "2.  Riley (Local)    9,876") &&
	      On("players", "Results.Finish") && !On("account", "Results.1"),
	      "Rank this model's local bests alongside offline account finishes");
	Check(On("highlights", "Results.Best") && std::strstr(Find("Results.Best").label, "Rank 2") &&
	      std::strstr(Find("Results.Last").label, "Riley") && std::strstr(Find("Results.Count").label, "4 achievements") &&
	      !std::strcmp(Find("Results.Award.1").label, "Ball 4") && !On("highlights", "Results.Award.4"),
	      "Latest player by report time, with up to three newest awards");
	Toggle("Keys.Quick");
	settings.PlayerFrame(false);
	held[5] = true; settings.PlayerFrame(false); held[5] = false;
	Check(std::strstr(Find("Keys.Slot1").label, "Alex") && std::strstr(Find("Keys.Slot1").label, "B"),
	      "Quick capture uses the connected player without opening a slot or a save dialog");
	Toggle("Keys.Slot1"); Toggle("Keys.Clear");
	Toggle("Keys.Slot1");
	const auto firstPicker = Draft("keys", "Keys.Player");
	const auto firstKey = Draft("keys", "Keys.Name");
	auto picker = Find(firstPicker.c_str());
	Check(picker.enumProp.nValues == 2 && std::strstr(picker.enumProp.values[0], "Kiki IC"), "Mixed roster");
	picker.enumProp.Set(picker.context, 1);
	held[40] = true;
	Toggle("Keys.Capture");
	settings.PlayerFrame(false);
	Check(On("keys", "Keys.Wait"), "Ignore the key that started capture");
	held[40] = false;
	settings.PlayerFrame(false);
	held[4] = true;
	settings.PlayerFrame(false);
	Check(!On("keys", "Keys.Wait") && std::strstr(Find("Keys.Status").label, "Captured A"), "Capture while paused");
	Check(firstKey == Draft("keys","Keys.Name") && firstPicker == Draft("keys","Keys.Player"),
	      "Refreshing after capture preserves the current Undo values");
	Toggle("Keys.Save");
	Check(std::strstr(Find("Keys.Slot1").label, "Riley") && std::strstr(Find("Keys.Slot1").label, "A"),
	      "Assignment applies to the chosen player");
	Toggle("Keys.Slot2");
	const auto secondKey = Draft("keys","Keys.Name");
	Check(firstPicker != Draft("keys","Keys.Player") && firstKey != secondKey, "Independent snapshots per player key");
	SetText(secondKey.c_str(),"A");
	Toggle("Keys.Save");
	Check(std::strstr(Find("Keys.Status").label, "another slot"), "Reject duplicate shortcuts");
	SetText(secondKey.c_str(),"B");
	Toggle("Keys.Save");
	Check(std::strstr(Find("Keys.Slot2").label, "Alex"), "Typed keyboard alternative");
	settings.PlayerFrame(true);
	sheet.EndEdit(sheet.context, 0);
	settings.PlayerFrame(true);
	Check(explicitScans == 1, "Do not scan in a menu or on a held key after closing");
	held[4] = false; settings.PlayerFrame(true);
	held[4] = true; settings.PlayerFrame(true); settings.PlayerFrame(true);
	Check(explicitScans == 2, "One local scan per press");
	held[4] = false; settings.PlayerFrame(true);
	hasFocus = false; held[5] = true; settings.PlayerFrame(true);
	hasFocus = true; settings.PlayerFrame(true);
	held[5] = false; settings.PlayerFrame(true);
	typing = true; held[5] = true; settings.PlayerFrame(true);
	typing = false; settings.PlayerFrame(true);
	Check(!accountScans, "Typing and focus changes cannot trigger a login");
	held[5] = false; settings.PlayerFrame(true);
	held[5] = true; settings.PlayerFrame(true); settings.PlayerFrame(true);
	Check(accountScans == 1, "One scan for the assigned IC identity");
	held[5] = false; settings.PlayerFrame(true);
	owner = false; held[5] = true; settings.PlayerFrame(true);
	owner = true; held[5] = false; settings.PlayerFrame(true);
	online = false; held[5] = true; settings.PlayerFrame(true);
	online = true; held[5] = false; settings.PlayerFrame(true);
	created = false; held[4] = true; settings.PlayerFrame(true);
	created = true; held[4] = false; settings.PlayerFrame(true);
	Check(accountScans == 1 && explicitScans == 2, "Missing and offline targets never fall back to another player");

	// A local table can start with a saved online preference and account key.
	// Neither should trigger a network action or become a different binding.
	localTable = true;
	settings.SetPlayerTable("DEMO", true);
	settings.PairedLoginKey(true); settings.PairedLoginKey(false);
	Check(logins == 3 && pairedLogins == 3 && online, "Use the local default without changing the cabinet preference");
	held[5] = true; settings.PlayerFrame(true);
	held[5] = false; settings.PlayerFrame(true);
	held[4] = true; settings.PlayerFrame(true);
	held[4] = false; settings.PlayerFrame(true);
	Check(accountScans == 1 && explicitScans == 3, "Account key stays unavailable while a local key still works");
	settings.InvitePlayers();
	sheet.BeginEdit(sheet.context); finish();
	Check(On("players", "Players.LocalOnly") && On("login", "Ic.Login") &&
	      !On("login", "Ic.LinkedLogin") && !On("login", "Section.Account") && !On("login", "Section.Guests") &&
	      !On("account", "Ic.Pair") && !On("account", "Ic.UseOnline") && !On("local", "Local.Mode") &&
	      !On("keys", "Keys.Connect") && std::strstr(Find("Keys.Slot2").label,"Unavailable"),
	      "Local tables offer no pairing, guest or website login actions");
	Check(!On("players", "Results.Best.2") && std::strstr(Find("Results.Best.1").label,"Riley") &&
	      !On("highlights","Results.Achievements") && !On("highlights","Results.Count") &&
	      !On("highlights","Results.Award.1") && !On("highlights","Results.Website") &&
	      std::strstr(Find("Section.Highlights").tooltip,"9,876"),
	      "Local scores only, even when an earlier record contains awards");
	sheet.EndEdit(sheet.context, 0);
	settings.ResetTable();
	localTable = false;
	settings.SetPlayerTable("DEMO", false);
	sheet.BeginEdit(sheet.context); finish();
	Check(online && On("login","Ic.LinkedLogin") && On("players","Results.Best.2") &&
	      std::strstr(Find("Keys.Slot2").label,"Alex"),"Switching tables preserves paired players and their saved keys");
	Toggle("Keys.Slot1"); Toggle("Keys.Clear");
	Check(std::strstr(Find("Keys.Slot1").label, "Choose player"), "Clear only the shortcut");
	Toggle("Ic.Pair"); finish();
	Check(Find("Ic.Code").type == PAGEDUI_ITEM_MARKDOWN && !std::strcmp(Find("Ic.Code").label, "# K    7    P    M") &&
	      std::strstr(Find("Ic.Time").label, "Expiring soon") && On("account", "Ic.Attempts") && !Visible("Ic.Ask"),
	      "Prominent code, live expiry and no invented attempts");
	poll(pollContext); finish();
	Check(!On("account", "Ic.Code") && std::strstr(Find("Ic.Step").label, "Code used") &&
	      std::strstr(Find("Ic.Request").label, "@morgan") &&
	      !std::strcmp(Find("Ic.Pair").label, "Accept") && !std::strcmp(Find("Ic.Cancel").label, "Decline"),
	      "Verify identity before deciding");
	Toggle("Ic.Cancel"); finish();
	sheet.EndEdit(sheet.context, 0);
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
