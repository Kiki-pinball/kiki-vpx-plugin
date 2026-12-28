// license:GPLv3+
#include "KikiSettingsUI.h"

#include <algorithm>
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
	for (size_t i = 0; i < m_actions.size(); ++i)
		m_actions[i] = { this, static_cast<Section>(i) };
}

void SettingsUI::Unload()
{
	m_pair = nullptr;
	if (m_pairWorker.joinable()) m_pairWorker.join();
	if (m_msg)
		m_msg->FlushPendingCallbacks(m_endpoint);
	if (m_ui)
		m_ui->UnregisterSheet(m_endpoint, "settings");
	m_ui = nullptr;
	m_msg = nullptr;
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

void SettingsUI::SetIcActions(IcAction login, PairAction pair, IcAction linked)
{
	m_login = login;
	m_pair = pair;
	m_linked = linked;
	if (pair && linked) RequestPair(KIKI_IC_PROFILE);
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
	if (pressed && m_linked) LinkedLogin(this);
}

void MSGPIAPI SettingsUI::LinkedLogin(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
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
		self.RequestPair(KIKI_IC_CONNECT);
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
	if (self.m_pairState == KIKI_IC_CODE || self.m_pairState == KIKI_IC_PENDING) self.RequestPair(KIKI_IC_CHECK);
}

void SettingsUI::RequestPair(uint32_t action)
{
	if (!m_pair) return;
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
	if (action != KIKI_IC_CHECK) m_pairStatus = action == KIKI_IC_ACCEPT ? "Accepting pairing..." :
		action == KIKI_IC_CANCEL ? "Cancelling pairing..." : "Requesting a code...";
	auto argument = m_ticket;
	if (action == KIKI_IC_PROFILE) m_pairStatus.clear();
#ifdef KIKI_IC_DISCONNECT
	if (action == KIKI_IC_DISCONNECT) {
		argument = m_connectedId;
		m_pairStatus = "Disconnecting...";
	}
#endif
	try {
		m_pairWorker = std::thread([this, action, pair=m_pair, ticket=argument] {
			m_pairResult = {};
			m_pairResult.size = sizeof(m_pairResult);
			m_pairResult.abi = KIKI_HOST_ABI;
			if (pair(action, ticket.c_str(), &m_pairResult)) m_pairResult.state = 0;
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
		self.m_pairStatus = self.m_pairState ? self.m_pairResult.message :
			"Could not confirm pairing status. Check the website before retrying.";
	}
	if (self.m_pairState == KIKI_IC_LINKED) {
		self.m_connectedId = self.m_pairResult.uuid;
		self.m_connectedName = self.m_pairResult.username;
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
	sheet.isRoot = 1;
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
	m_loginHeld = false;
	m_loginStatus.clear();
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
	if (!entry.setting->isUserEditable || !SectionAvailable(entry.section)
		|| !m_expanded[static_cast<size_t>(entry.section)]) return false;
	const std::string_view id = entry.setting->propId;
	if (id == "FastFlippers") return m_fastFlippersAvailable.load();
	if (id.starts_with("SecondScreen") && id != "SecondScreenPreview") return Enabled("SecondScreenPreview");
	if (id == "ControlPort" || id == "ControlBindAddress") return Enabled("Control");
	if (id == "DebugPath") return Enabled("Debug");
	if (id == "PlayerUuid") return Enabled("IcOnline");
	if (id == "TopperScreenRect" || id == "TopperScreenRotation")
		return HasText("TopperImage") && !HasText("TopperVideo") && !HasText("TopperLayout");
	return true;
}

std::vector<PagedUIItemDef> SettingsUI::Items()
{
	static constexpr const char* ids[] = { "Section.Game", "Section.Projection", "Section.SecondScreen", "Section.Topper", "Section.Files", "Section.Diagnostics" };
	static constexpr const char* open[] = { "[-] Game", "[-] Projection", "[-] Second screen", "[-] Topper", "[-] Files", "[-] Diagnostics" };
	static constexpr const char* closed[] = { "[+] Game", "[+] Projection", "[+] Second screen", "[+] Topper", "[+] Files", "[+] Diagnostics" };
	std::vector<PagedUIItemDef> items;
	for (size_t i = 0; i < m_actions.size(); ++i) {
		const auto section = static_cast<Section>(i);
		PagedUIItemDef heading {};
		heading.type = PAGEDUI_ITEM_ACTION;
		heading.id = ids[i];
		heading.label = m_expanded[i] ? open[i] : closed[i];
		heading.tooltip = "Show or hide this section's settings";
		heading.flags = SectionAvailable(section) ? 0 : PAGEDUI_ITEMF_HIDDEN;
		heading.context = &m_actions[i];
		heading.action.Run = ToggleSection;
		items.push_back(heading);
		if (section == Section::Game && m_expanded[i]) {
			auto action = [&](const char* id, const char* label, const char* tooltip, auto run,
			                  const char* statusId, const std::string& status) {
				PagedUIItemDef item {};
				item.type = PAGEDUI_ITEM_ACTION;
				item.id = id;
				item.label = label;
				item.tooltip = tooltip;
				item.context = this;
				item.action.Run = run;
				items.push_back(item);
				if (!status.empty()) {
					PagedUIItemDef info {};
					info.type = PAGEDUI_ITEM_INFO;
					info.id = statusId;
					info.label = status.c_str();
					items.push_back(info);
				}
			};
			if (m_login) action("Ic.Login", "Log in active player", "Scan the selected local player into this SPIKE 2 game",
			                    Login, "Ic.LoginStatus", m_loginStatus);
			if (m_linked) action("Ic.LinkedLogin", "Log in paired player", "Use the cached Kiki profile",
			                     LinkedLogin, "Ic.LinkedStatus", {});
			if (m_pair) {
				const bool pending = m_pairState == KIKI_IC_PENDING;
				const bool waiting = m_pairState == KIKI_IC_CODE;
				if (m_confirmRemove) {
					action("Ic.Keep", "Keep connection", "Cancel removal", KeepConnection, "Ic.PairStatus", m_pairStatus);
					action("Ic.Disconnect", "Disconnect", "Only remove the displayed link", RemoveConnection, "", {});
				} else if (waiting) {
					action("Ic.Cancel", "Cancel pairing", "End this request", CancelPair, "Ic.PairStatus", m_pairStatus);
				} else if (pending) {
					action("Ic.Pair", "Accept pairing", "Approve this player", Pair, "Ic.PairStatus", m_pairStatus);
					action("Ic.Cancel", "Decline", "End this request", CancelPair, "", {});
				} else {
					action("Ic.Pair", m_connectedId.empty() ? "Connect cabinet" : "Re-pair cabinet",
					       "Enter the code at ic.kiki-pinball.com", Pair, "Ic.PairStatus", m_pairStatus);
#ifdef KIKI_IC_CONNECT
					action("Ic.Approval", "Connect with approval", "Review the player before connecting", WithApproval, "", {});
					if (!m_connectedId.empty())
						action("Ic.Remove", "Remove connection", "Disconnect this cabinet only", RemoveConnection, "", {});
#endif
				}
			}
		}
		for (auto& entry : m_entries) {
			if (entry.section != section) continue;
			auto& setting = *entry.setting;
			PagedUIItemDef item {};
			item.id = setting.propId;
			item.label = setting.name;
			item.tooltip = setting.description;
			item.context = &entry;
			item.storage = PAGEDUI_STORAGE_HOST;
			item.flags = Visible(entry) ? 0 : PAGEDUI_ITEMF_HIDDEN;
			// Keep hidden properties enumerated: registration still loads their
			// saved values, so expanding a section never resets its settings.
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
			items.push_back(item);
		}
	}
	return items;
}

unsigned int MSGPIAPI SettingsUI::PageCount(void*) { return 1; }
void MSGPIAPI SettingsUI::PageInfo(void*, unsigned int, PagedUIPageInfo* info)
{
	*info = { "main", "Kiki", "Select a section to expand or collapse it" };
}
unsigned int MSGPIAPI SettingsUI::ItemCount(void* context, const char*)
{
	return static_cast<unsigned int>(static_cast<SettingsUI*>(context)->Items().size());
}
void MSGPIAPI SettingsUI::GetItems(void* context, const char*, PagedUIItemDef* result)
{
	const auto items = static_cast<SettingsUI*>(context)->Items();
	std::copy(items.begin(), items.end(), result);
}
void MSGPIAPI SettingsUI::ToggleSection(void* context)
{
	auto& action = *static_cast<SectionAction*>(context);
	auto& expanded = action.owner->m_expanded[static_cast<size_t>(action.section)];
	expanded = !expanded;
	auto& self = *action.owner;
	if (expanded && action.section == Section::Game && !self.m_confirmRemove &&
	    self.m_pairState != KIKI_IC_CODE && self.m_pairState != KIKI_IC_PENDING && !self.m_pairWorker.joinable())
		self.RequestPair(KIKI_IC_PROFILE);
	self.Refresh();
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
