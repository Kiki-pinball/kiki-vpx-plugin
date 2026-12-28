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
std::vector<PagedUIItemDef> Items()
{
	std::vector<PagedUIItemDef> items(sheet.GetItemCount(sheet.context, "main"));
	sheet.GetItems(sheet.context, "main", items.data());
	return items;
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
	Check(sheet.isRoot == 1 && sheet.GetPageCount(sheet.context) == 1, "Plugin landing page");
	// The real host initializes all enumerated host properties, including hidden
	// properties. Simulate persisted per-table values on registration.
	for (const auto& item : Items()) {
		if (item.type == PAGEDUI_ITEM_ACTION || item.type == PAGEDUI_ITEM_INFO) continue;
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
	Toggle("Section.SecondScreen");
	Check(!Visible("SecondScreenPreview") && !Visible("SecondScreenX"), "Click collapses section");
	Toggle("Section.SecondScreen");
	Check(Visible("SecondScreenX") && x_Val == 77, "Expand preserves position");
	SetBool("SecondScreenPreview", false);
	Check(!Visible("SecondScreenX") && x_Val == 77 && brightness_Val == 240, "Hide preserves other values");
	Check(!Visible("Debug"), "Diagnostics start collapsed");
	Toggle("Section.Diagnostics");
	Check(Visible("Debug") && !Visible("DebugPath") && !Visible("ControlPort"), "Diagnostic dependents hidden");
	SetBool("Debug", true); SetBool("Control", true);
	Check(Visible("DebugPath") && Visible("ControlPort"), "Diagnostic dependents exposed");
	Check(!Visible("PlayerUuid"), "IC details hidden while offline");
	SetBool("IcOnline", true);
	Check(Visible("PlayerUuid"), "IC details exposed");
	Toggle("Section.Topper");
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
	std::puts("PASS: conditional sections, retained host keys/values, capability resets, refresh and legacy fallback");
}
