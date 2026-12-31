// license:GPLv3+
#include "KikiSettingsUI.h"
#include "KikiVpxPairing.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Kiki {

void SettingsUI::Load(const MsgPluginAPI* api, unsigned int endpoint)
{
	m_projectionAvailable.store(false);
	m_secondScreenAvailable.store(false);
	m_fastFlippersAvailable.store(false);
	m_msg = api;
	m_endpoint = endpoint;
	const auto message = api->GetMsgID(PAGEDUIPI_NAMESPACE, PAGEDUIPI_MSG_GET_API);
	api->BroadcastMsg(endpoint, message, &m_ui);
	api->ReleaseMsgID(message);
	if (m_ui && m_ui->version != 1)
		m_ui = nullptr;
}

void SettingsUI::Unload()
{
	m_pair = nullptr;
	if (m_reportWorker.joinable()) m_reportWorker.join();
	if (m_pairWorker.joinable()) m_pairWorker.join();
	if (m_msg)
		m_msg->FlushPendingCallbacks(m_endpoint);
	if (m_ui)
		m_ui->UnregisterSheet(m_endpoint, "settings");
	m_ui = nullptr;
	m_msg = nullptr;
	m_stateDirectory = nullptr;
	m_scan = m_accountScan = nullptr;
	SetPlayerTable({}, false);
	m_sheetOpen = m_reloadReports = false;
	m_keyboard = {};
	m_keys = {};
	CloseKeyEditor();
	m_roster = {};
	m_keyMessage.clear();
	m_gameId.clear();
	m_summary = {};
	m_nextSummary = {};
	m_code.clear();
	m_pairPerson.clear();
	m_seconds = 0;
	m_approval = true;
	m_ownerName.clear();
	m_extended = m_online = m_editing = m_inviteScheduled = false;
	m_locals = {};
	m_guests = {};
	m_default.clear();
	m_ownerLabel.clear();
	m_localLabel.clear();
	m_choice.clear();
	m_name.clear();
	m_initials.clear();
	m_editId.clear();
	m_inviteCode.clear();
	m_localMessage.clear();
	m_guestMessage.clear();
	m_login = m_linked = nullptr;
	m_loginHeld = false;
	m_pairState = m_pairAction = m_queuedPairAction = 0;
	m_checkScheduled = false;
	m_failedChecks = 0;
	m_ticket.clear();
	m_connectedId.clear();
	m_connectedName.clear();
	m_confirmRemove = false;
	m_loginStatus.clear();
	m_pairStatus.clear();
	m_entries.clear();
}

void SettingsUI::SetIcActions(IcAction login, PairAction pair, IcAction linked, IcAction stateDirectory, ScanAction scan,
                              ScanAction accountScan)
{
	m_login = login;
	m_pair = pair;
	m_linked = linked;
	m_stateDirectory = stateDirectory;
	m_scan = scan;
	m_accountScan = accountScan;
	ReadMode();
	if (pair && linked) RequestPair(KIKI_IC_PROFILE);
}

void SettingsUI::SetPlayerTable(std::string game, bool localOnly)
{
	std::lock_guard lock(m_tableMutex);
	m_activeGame = std::move(game);
	m_localOnly.store(localOnly);
}

void MSGPIAPI SettingsUI::Login(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
	try { self.m_loginStatus = self.m_login(); }
	catch (...) { self.m_loginStatus = "Could not read the local player."; }
	self.Refresh();
}

void SettingsUI::PairedLoginKey(bool pressed)
{
	if (pressed == m_loginHeld) return;
	m_loginHeld = pressed;
	if (!pressed) return;
	ReadMode();
	if ((LocalPlayersOnly() || (m_extended && !m_online)) && m_login) Login(this);
	else if (m_linked) LinkedLogin(this);
}

void MSGPIAPI SettingsUI::LinkedLogin(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
	if (self.LocalPlayersOnly()) return;
	try { self.m_loginStatus = self.m_linked(); }
	catch (...) { self.m_loginStatus = "Could not load the paired player."; }
	self.Refresh();
}

void MSGPIAPI SettingsUI::Pair(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
	if (self.m_pairState == KIKI_IC_PENDING) self.RequestPair(KIKI_IC_ACCEPT);
	else if (self.m_pairState != KIKI_IC_CODE) {
#ifdef KIKI_IC_CONNECT
		self.RequestPair(self.m_extended && self.m_approval ? KIKI_IC_BEGIN : KIKI_IC_CONNECT);
#else
		self.RequestPair(KIKI_IC_BEGIN);
#endif
	}
}

void MSGPIAPI SettingsUI::WithApproval(void* context)
{
	static_cast<SettingsUI*>(context)->RequestPair(KIKI_IC_BEGIN);
}

void MSGPIAPI SettingsUI::RemoveConnection(void* context)
{
#ifdef KIKI_IC_DISCONNECT
	auto& self = *static_cast<SettingsUI*>(context);
	if (self.m_connectedId.empty() || self.m_pairWorker.joinable()) return;
	if (!self.m_confirmRemove) {
		self.m_confirmRemove = true;
		self.m_pairStatus = "Disconnect @" + self.m_connectedName + "? Profile, scores and saves will stay.";
		self.Refresh();
	} else {
		self.m_confirmRemove = false;
		self.RequestPair(KIKI_IC_DISCONNECT);
	}
#endif
}

void MSGPIAPI SettingsUI::KeepConnection(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
	self.m_confirmRemove = false;
	self.RequestPair(KIKI_IC_PROFILE);
}

void MSGPIAPI SettingsUI::CancelPair(void* context)
{
	static_cast<SettingsUI*>(context)->RequestPair(KIKI_IC_CANCEL);
}

void MSGPIAPI SettingsUI::CheckPair(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
	self.m_checkScheduled = false;
	if (self.LocalPlayersOnly()) { self.m_pairState = 0; return; }
	if (self.m_pairState == KIKI_IC_CODE || self.m_pairState == KIKI_IC_PENDING) self.RequestPair(KIKI_IC_CHECK);
}

void SettingsUI::RequestPair(uint32_t action, std::string argument)
{
	if (!m_pair || LocalPlayersOnly()) return;
#ifdef KIKI_IC_MODE
	if (action >= KIKI_IC_MODE && (m_pairState == KIKI_IC_CODE || m_pairState == KIKI_IC_PENDING)) return;
#endif
	if (m_pairWorker.joinable()) {
		// A poll can overlap an explicit decision. Keep only the first click.
		if (m_pairAction == KIKI_IC_CHECK && !m_queuedPairAction &&
		    (action == KIKI_IC_ACCEPT || action == KIKI_IC_CANCEL)) {
			m_queuedPairAction = action;
			m_pairStatus = action == KIKI_IC_ACCEPT ? "Accepting pairing..." : "Cancelling pairing...";
			Refresh();
		}
		return;
	}
	m_pairAction = action;
#ifdef KIKI_IC_MODE
	if (action >= KIKI_IC_MODE) {
		if (action != KIKI_IC_GUESTS) m_guestMessage = "Updating guest access...";
	} else
#endif
	{
	argument = m_ticket;
	if (action != KIKI_IC_CHECK) m_pairStatus = action == KIKI_IC_ACCEPT ? "Accepting pairing..." :
		action == KIKI_IC_CANCEL ? "Cancelling pairing..." : "Requesting a code...";
	if (action == KIKI_IC_PROFILE) m_pairStatus.clear();
#ifdef KIKI_IC_DISCONNECT
	if (action == KIKI_IC_DISCONNECT) {
		argument = m_connectedId;
		m_pairStatus = "Disconnecting...";
	}
#endif
	}
	try {
		m_pairWorker = std::thread([this, action, pair=m_pair, ticket=argument, ini=m_keys.Ini()] {
			m_pairResult = {};
			m_pairResult.size = sizeof(m_pairResult);
			m_pairResult.abi = KIKI_HOST_ABI;
			const auto status = pair(action, ticket.c_str(), &m_pairResult);
			if (status) m_pairResult.state = 0;
#ifdef _WIN32
			if (CompletedVpxPairing(action, status, m_pairResult.state) && !RecordVpxPairing(ini))
				std::snprintf(m_pairResult.message, sizeof(m_pairResult.message),
					"Cabinet connected. Could not notify Gadget. Enable Insider Connected in Gadget settings.");
#endif
			m_msg->RunOnMainThread(m_endpoint, 0, PairReady, this);
		});
	} catch (...) { m_pairStatus = "Pairing unavailable. Try again."; }
	if (action != KIKI_IC_PROFILE) Refresh();
}

void MSGPIAPI SettingsUI::PairReady(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
	if (!self.m_pairWorker.joinable()) return;
	self.m_pairWorker.join();
	if (self.LocalPlayersOnly()) {
		self.m_queuedPairAction = self.m_pairState = 0;
		return;
	}
#ifdef KIKI_IC_MODE
	if (self.m_pairAction >= KIKI_IC_MODE) {
		self.ToolReady();
		self.Refresh();
		return;
	}
#endif
	const auto decision = self.m_queuedPairAction;
	self.m_queuedPairAction = 0;
	const bool failedCheck = !self.m_pairResult.state && self.m_pairAction == KIKI_IC_CHECK;
	const bool sameTicket = failedCheck || self.m_ticket == self.m_pairResult.ticket;
	if (failedCheck && ++self.m_failedChecks <= 2) {
		// A failed poll tells us nothing about whether the server consumed the code.
		self.m_pairStatus = "Cannot check pairing. Retrying...";
	} else {
		self.m_failedChecks = 0;
		self.m_pairState = self.m_pairResult.state;
		self.m_ticket = self.m_pairResult.ticket;
		self.m_code = self.m_pairState == KIKI_IC_CODE ? self.m_pairResult.code : "";
		self.m_seconds = self.m_pairResult.seconds;
		self.m_pairPerson.clear();
		if (self.m_pairState == KIKI_IC_PENDING && *self.m_pairResult.username)
			self.m_pairPerson = std::string(self.m_pairResult.name) + "  (@" + self.m_pairResult.username + ")";
		self.m_pairStatus = self.m_pairState ? self.m_pairResult.message :
			"Could not confirm pairing status. Check the website before retrying.";
	}
	if (self.m_pairState == KIKI_IC_LINKED) {
		if (self.m_connectedId != self.m_pairResult.uuid) {
			self.m_guests = {};
			self.m_guestMessage.clear();
			self.m_inviteCode.clear();
		}
		self.m_connectedId = self.m_pairResult.uuid;
		self.m_connectedName = self.m_pairResult.username;
		self.m_ownerName = self.m_pairResult.name;
		self.m_ownerLabel = std::string("Log in as ") + self.m_pairResult.name;
		if (*self.m_pairResult.initials) self.m_ownerLabel += " (" + std::string(self.m_pairResult.initials) + ")";
		self.ReadMode();
	} else if (self.m_pairAction == KIKI_IC_PROFILE) {
		self.m_connectedId.clear();
		self.m_connectedName.clear();
		self.m_pairStatus.clear();
	}
#ifdef KIKI_IC_DISCONNECT
	if (self.m_pairAction == KIKI_IC_DISCONNECT) {
		if (self.m_pairState == KIKI_IC_CLOSED) {
			self.m_connectedId.clear();
			self.m_connectedName.clear();
		} else self.m_pairStatus = "Disconnect not confirmed. Check your connection and retry.";
	}
#endif
	if (self.m_connectedId.empty()) {
		self.m_ownerLabel.clear();
		self.m_inviteCode.clear();
		self.m_guestMessage.clear();
		self.m_guests = {};
	}
	if (self.m_sheetOpen && (self.m_pairState == KIKI_IC_LINKED || self.m_pairAction == KIKI_IC_DISCONNECT)) {
		self.BuildRoster();
		self.ReadResults();
	}
	const bool active = self.m_pairState == KIKI_IC_CODE || self.m_pairState == KIKI_IC_PENDING;
	if (self.m_pair && active && (decision == KIKI_IC_CANCEL ||
	    (decision == KIKI_IC_ACCEPT && self.m_pairState == KIKI_IC_PENDING && sameTicket))) {
		self.RequestPair(decision);
		return;
	}
	if (self.m_pair && active && !self.m_checkScheduled) {
		self.m_checkScheduled = true;
		self.m_msg->RunOnMainThread(self.m_endpoint, 2.0, CheckPair, &self);
	}
	if (self.m_ui) self.m_ui->RequestSheetRefresh(self.m_endpoint, "settings");
}

void SettingsUI::Register(const std::vector<MsgSettingDef*>& settings, MsgSettingDef* diagnostic)
{
	if (!m_ui)
		return; // Legacy RegisterSetting remains available on older hosts.
	m_entries.clear();
	m_entries.reserve(settings.size());
	for (auto* setting : settings)
		m_entries.push_back({ this, setting, setting == diagnostic ? Section::Diagnostics : SectionFor(setting->propId) });
	PagedUISheetDef sheet {};
	sheet.version = 1;
	sheet.id = "settings";
	sheet.name = "Kiki";
	sheet.description = "Game, display and connection settings";
	sheet.context = this;
	sheet.GetPageCount = PageCount;
	sheet.GetPageInfo = PageInfo;
	sheet.GetItemCount = ItemCount;
	sheet.GetItems = GetItems;
	sheet.BeginEdit = BeginEdit;
	// Player edits and keys are saved by explicit actions. VPX still calls
	// CommitEdit before saving any host properties on a mixed sheet.
	sheet.CommitEdit = [](void*) { return 0; };
	sheet.EndEdit = EndEdit;
	sheet.isRoot = 1;
	RefreshPlayers(this);
	m_ui->RegisterSheet(m_endpoint, &sheet);
}

void SettingsUI::Refresh()
{
	if (!m_ui || !m_msg)
		return;
	// Script capability changes may originate off the host API thread. Coalesce
	// state in atomics and let the host rebuild with the latest values.
	m_msg->RunOnMainThread(m_endpoint, 0, [](void* context) {
		auto& self = *static_cast<SettingsUI*>(context);
		if (self.m_ui)
			self.m_ui->RequestSheetRefresh(self.m_endpoint, "settings");
	}, this);
}

void SettingsUI::SetProjectionAvailable(bool value)
{
	if (m_projectionAvailable.exchange(value) != value)
		Refresh();
}

void SettingsUI::SetSecondScreenAvailable(bool value)
{
	if (m_secondScreenAvailable.exchange(value) != value)
		Refresh();
}

void SettingsUI::ResetTable()
{
	SetPlayerTable({}, false);
	m_gameId.clear();
	m_summary = {};
	m_sheetOpen = m_reloadReports = false;
	m_keys.Disarm();
	CloseKeyEditor();
	m_keyMessage.clear();
	m_loginHeld = false;
	m_loginStatus.clear();
	m_inviteCode.clear();
	m_guestMessage.clear();
	m_guests = {};
	m_choice.clear();
	m_editing = false;
	SetProjectionAvailable(false);
	SetSecondScreenAvailable(false);
	SetFastFlippersAvailable(false);
}

void SettingsUI::SetFastFlippersAvailable(bool value)
{
	if (m_fastFlippersAvailable.exchange(value) != value)
		Refresh();
}

SettingsUI::Section SettingsUI::SectionFor(std::string_view id)
{
	if (id == "IcOnline" || id == "IcPairedLoginKey" || id == "IcInviteKey") return Section::Login;
	if (id == "PlayerUuid") return Section::Advanced;
	if (id.starts_with("Projection")) return Section::Projection;
	if (id.starts_with("SecondScreen")) return Section::SecondScreen;
	if (id.starts_with("Topper")) return Section::Topper;
	if (id == "ImagesPath" || id == "StatesPath" || id == "NodeLcdBankPath") return Section::Files;
	if (id.starts_with("Debug") || id.starts_with("Control"))
		return Section::Diagnostics;
	return Section::Game;
}

bool SettingsUI::Enabled(std::string_view id) const
{
	for (const auto& entry : m_entries)
		if (entry.setting->propId == id)
			return entry.setting->boolDef.Get() != 0;
	return false;
}

bool SettingsUI::HasText(std::string_view id) const
{
	for (const auto& entry : m_entries)
		if (entry.setting->propId == id) {
			const char* value = entry.setting->stringDef.Get();
			return value && value[0];
		}
	return false;
}

bool SettingsUI::SectionAvailable(Section section) const
{
	if (section == Section::Projection) return m_projectionAvailable.load();
	if (section == Section::SecondScreen) return m_secondScreenAvailable.load();
	return true;
}

bool SettingsUI::Visible(const Entry& entry) const
{
	if (!entry.setting->isUserEditable || !SectionAvailable(entry.section)) return false;
	const std::string_view id = entry.setting->propId;
	if (id == "FastFlippers") return m_fastFlippersAvailable.load();
	if (id.starts_with("SecondScreen") && id != "SecondScreenPreview") return Enabled("SecondScreenPreview");
	if (id == "ControlPort" || id == "ControlBindAddress") return Enabled("Control");
	if (id == "DebugPath") return Enabled("Debug");
	if (id == "IcInviteKey") return !LocalPlayersOnly() && Enabled("IcPairedLoginKey");
	if (id == "PlayerUuid") return Enabled("IcOnline");
	if (id == "TopperScreenRect" || id == "TopperScreenRotation")
		return HasText("TopperImage") && !HasText("TopperVideo") && !HasText("TopperLayout");
	return true;
}

const SettingsUI::Page SettingsUI::pages[] = {
	{{"main", "Kiki", "Choose a section"}, "", Section::Main},
	{{"players", "Players & Login", "Player keys and results for this table."}, "Section.Players", Section::Main},
	{{"highlights", "Player highlights", "The most recent player reported by the game."}, "Section.Highlights", Section::Players},
	{{"keys", "Player keys", "Press the assigned key during play. The game chooses your position."}, "Section.Keys", Section::Players},
	{{"login", "Login settings", "Choose how players sign in on this table."}, "Section.Login", Section::Players},
	{{"local", "Local players", "Private profiles and records on this computer"}, "Section.Local", Section::Players},
	{{"account", "Kiki IC profile", "Connect or manage a profile from ic.kiki-pinball.com."}, "Section.Account", Section::Players},
	{{"guests", "Invite players", "Guests join at ic.kiki-pinball.com under Account"}, "Section.Guests", Section::Players},
	{{"game", "Game settings", "Controls and startup"}, "Section.Game", Section::Main},
	{{"displays", "Displays", "Display options depend on the loaded table"}, "Section.Displays", Section::Main},
	{{"projection", "Projection", "Table projection"}, "Section.Projection", Section::Displays},
	{{"second", "Second screen", "Preview and position"}, "Section.SecondScreen", Section::Displays},
	{{"topper", "Topper", "Topper display and artwork"}, "Section.Topper", Section::Displays},
	{{"diagnostics", "Diagnostics", "Logs and Gadget connectivity"}, "Section.Diagnostics", Section::Main},
	{{"advanced", "Advanced", "Storage and standalone settings"}, "Section.Advanced", Section::Main},
	{{"files", "File locations", "Leave paths empty to use the defaults"}, "Section.Files", Section::Advanced}
};

std::vector<PagedUIItemDef> SettingsUI::Items(const char* page)
{
	std::vector<PagedUIItemDef> items;
	if (!page) return items;
	auto found = std::find_if(std::begin(pages), std::end(pages),
		[page](const Page& p) { return !std::strcmp(page, p.info.id); });
	if (found == std::end(pages)) return items;
	const auto section = static_cast<Section>(found - pages);
	PlayerItems(section, items);
	for (size_t i = 1; i < std::size(pages); ++i) {
		const auto& child = pages[i];
		if (child.parent != section || section == Section::Players) continue;
		const auto target = static_cast<Section>(i);
		PagedUIItemDef item {};
		item.id = child.id;
		item.type = PAGEDUI_ITEM_SUBPAGE;
		item.subpage.pageId = child.info.id;
		item.label = child.info.title;
		item.tooltip = child.info.info;
		if (!SectionAvailable(target)) item.flags = PAGEDUI_ITEMF_HIDDEN;
		items.push_back(item);
	}
	for (auto& entry : m_entries) {
		if (entry.section != section) continue;
		auto& setting = *entry.setting;
		PagedUIItemDef item {};
		item.id = setting.propId;
		item.label = setting.name;
		item.tooltip = setting.description;
		if (LocalPlayersOnly() && std::string_view(item.id) == "IcPairedLoginKey")
			item.tooltip = "Replace Add Credit 2 with login for the default local player.";
		item.context = &entry;
		item.storage = PAGEDUI_STORAGE_HOST;
		item.flags = Visible(entry) ? 0 : PAGEDUI_ITEMF_HIDDEN;
		// Keep hidden properties enumerated: registration still loads their
		// saved values, including on pages hidden on this table.
		switch (setting.type) {
		case MSGPI_SETTING_TYPE_BOOL:
			item.type = PAGEDUI_ITEM_BOOL;
			item.boolProp = { setting.boolDef.defVal, GetInt, SetInt };
			break;
		case MSGPI_SETTING_TYPE_INT:
			if (setting.intDef.values) {
				item.type = PAGEDUI_ITEM_ENUM;
				item.enumProp = { setting.intDef.minVal, setting.intDef.maxVal-setting.intDef.minVal+1,
					setting.intDef.values, setting.intDef.defVal, GetInt, SetInt };
			} else {
				item.type = PAGEDUI_ITEM_INT;
				item.intProp = { setting.intDef.minVal, setting.intDef.maxVal, setting.intDef.defVal, "%d", GetInt, SetInt };
			}
			break;
		case MSGPI_SETTING_TYPE_STRING:
			item.type = PAGEDUI_ITEM_STRING;
			item.stringProp = { setting.stringDef.defVal, GetString, SetString };
			break;
		default: continue; // All current Kiki settings use the types above.
		}
		if (section == Section::Login && std::string_view(item.id) == "IcOnline") {
			const auto header = std::find_if(items.begin(), items.end(), [](const auto& row) {
				return std::string_view(row.id) == "Login.Reader";
			});
			items.insert(header == items.end() ? header : header + 1, item);
		} else items.push_back(item);
	}
	return items;
}

unsigned int MSGPIAPI SettingsUI::PageCount(void*)
{
	static_assert(std::size(pages) == static_cast<size_t>(Section::Count));
	return static_cast<unsigned int>(std::size(pages));
}
void MSGPIAPI SettingsUI::PageInfo(void*, unsigned int i, PagedUIPageInfo* info)
{
	if (info) *info = i < std::size(pages) ? pages[i].info : PagedUIPageInfo{};
}
unsigned int MSGPIAPI SettingsUI::ItemCount(void* context, const char* page)
{
	return static_cast<unsigned int>(static_cast<SettingsUI*>(context)->Items(page).size());
}
void MSGPIAPI SettingsUI::GetItems(void* context, const char* page, PagedUIItemDef* result)
{
	const auto items = static_cast<SettingsUI*>(context)->Items(page);
	std::copy(items.begin(), items.end(), result);
}
int MSGPIAPI SettingsUI::GetInt(void* context)
{
	auto& setting = *static_cast<Entry*>(context)->setting;
	return setting.type == MSGPI_SETTING_TYPE_BOOL ? setting.boolDef.Get() : setting.intDef.Get();
}
void MSGPIAPI SettingsUI::SetInt(void* context, int value)
{
	auto& entry = *static_cast<Entry*>(context);
	auto& setting = *entry.setting;
	if (setting.type == MSGPI_SETTING_TYPE_BOOL) {
		setting.boolDef.Set(value);
		entry.owner->Refresh();
	} else setting.intDef.Set(value);
}
const char* MSGPIAPI SettingsUI::GetString(void* context)
{
	return static_cast<Entry*>(context)->setting->stringDef.Get();
}
void MSGPIAPI SettingsUI::SetString(void* context, const char* value)
{
	auto& entry = *static_cast<Entry*>(context);
	entry.setting->stringDef.Set(value);
	if (entry.section == Section::Topper) entry.owner->Refresh();
}

} // namespace Kiki
