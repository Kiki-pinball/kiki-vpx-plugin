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
	if (m_msg)
		m_msg->FlushPendingCallbacks(m_endpoint);
	if (m_ui)
		m_ui->UnregisterSheet(m_endpoint, "settings");
	m_ui = nullptr;
	m_msg = nullptr;
	m_entries.clear();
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
	action.owner->Refresh();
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
