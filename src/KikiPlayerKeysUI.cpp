// license:GPLv3+
#include "KikiSettingsUI.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace Kiki {

PlayerKeyboard SettingsUI::HostKeyboard()
{
	// PagedUI v1 has no key picker. Use only SDL3 already present in VPX.
	// A host without these symbols retains the login actions.
#ifdef _WIN32
	auto module = GetModuleHandleW(L"SDL364.dll");
	if (!module) module = GetModuleHandleW(L"SDL3.dll");
	if (!module) return {};
	const auto symbol = [module](const char* name) { return GetProcAddress(module, name); };
#else
	const auto symbol = [](const char* name) { return dlsym(RTLD_DEFAULT, name); };
#endif
	PlayerKeyboard api;
	if (!symbol("SDL_TextInputActive")) return {}; // SDL3 only
	api.state = reinterpret_cast<decltype(api.state)>(symbol("SDL_GetKeyboardState"));
	api.name = reinterpret_cast<decltype(api.name)>(symbol("SDL_GetScancodeName"));
	api.lookup = reinterpret_cast<decltype(api.lookup)>(symbol("SDL_GetScancodeFromName"));
	api.focus = reinterpret_cast<decltype(api.focus)>(symbol("SDL_GetKeyboardFocus"));
	api.typing = reinterpret_cast<decltype(api.typing)>(symbol("SDL_TextInputActive"));
	return api;
}

void SettingsUI::SetPlayerKeys(const std::filesystem::path& preferences, PlayerKeyboard keyboard)
{
	m_keyboard = keyboard;
	m_keys.Load(preferences);
}

void SettingsUI::BuildRoster()
{
	const auto selected = m_roster.current() ? *m_roster.current() : Player{};
	m_roster = {};
	if (!m_connectedId.empty() && OnlinePlayers())
		m_roster.players.push_back({m_connectedId, m_ownerName, "", m_ownerName + " (Kiki IC)", true});
	for (auto p : m_locals.players) {
		p.label = p.name + (p.initials.empty() ? "" : "   /   " + p.initials) + "   (Local)";
		m_roster.players.push_back(std::move(p));
	}
	if (m_locals.players.empty() && !m_default.empty())
		m_roster.players.push_back({m_default, "Standalone player", "", "Standalone player (Local)"});
	for (const auto& p : m_roster.players) {
		if (p.uuid == selected.uuid && p.account == selected.account)
			m_roster.index = static_cast<int>(m_roster.labels.size());
		m_roster.labels.push_back(p.label.c_str());
	}
	if (m_keySlot >= 0 && !selected.uuid.empty() && (!m_roster.current() || m_roster.current()->uuid != selected.uuid ||
	    m_roster.current()->account != selected.account)) {
		m_keyText.clear();
		m_capturing = false;
		m_keyMessage = "The selected player is no longer available. Choose another player.";
	}
}

void SettingsUI::LoginKey(const PlayerKey& key)
{
#ifdef KIKI_IC_MODE
	if (!m_pair || key.uuid.empty()) return;
	// Re-check the exact target on press. The roster can change in another
	// host while the settings menu is closed. Never fall back to a default.
	try {
		kiki_host_ic_pair_state current {};
		current.size = sizeof(current);
		current.abi = KIKI_HOST_ABI;
		if (key.account) {
			if (LocalPlayersOnly() || !m_accountScan || m_pair(KIKI_IC_MODE, nullptr, &current) || !current.seconds ||
			    m_pair(KIKI_IC_PROFILE, nullptr, &current) || current.state != KIKI_IC_LINKED || key.uuid != current.uuid) {
				m_loginStatus = "This key's Kiki IC profile is unavailable. Check Player keys.";
				return;
			}
			m_loginStatus = m_accountScan(key.uuid.c_str());
			return;
		}
		const auto path = m_stateDirectory ? m_stateDirectory() : "";
		Picker roster;
		if (m_scan && !m_pair(KIKI_IC_PLAYERS, path.c_str(), &current)) {
			roster.load(current.avatar, key.uuid, false);
			if ((roster.current() && roster.current()->uuid == key.uuid) ||
			    (!*current.avatar && key.uuid == current.uuid)) {
				m_loginStatus = m_scan(key.uuid.c_str());
				return;
			}
		}
		m_loginStatus = "This key's local player is unavailable. Check Player keys.";
	} catch (...) { m_loginStatus = "Could not read the player assigned to this key."; }
#else
	(void)key;
#endif
}

void SettingsUI::PlayerFrame(bool playing)
{
	if (!m_extended || !m_keyboard) return;
	if (m_capturing) {
		const auto keys = m_keyboard.Keys();
		if (!m_sheetOpen || keys.empty() || std::chrono::steady_clock::now() >= m_captureUntil) {
			m_keyMessage = "Capture stopped. Choose Capture key to try again.";
		} else {
			const auto pressed = std::find(keys.begin() + 1, keys.end(), true);
			if (pressed == keys.end()) { m_released = true; return; }
			if (!m_released) return;
			m_keyText = m_keyboard.Name(static_cast<int>(pressed - keys.begin()));
			m_keyMessage = "Captured " + m_keyText + ". Choose Save assignment to use it.";
		}
		m_capturing = false;
		Refresh();
		return;
	}
	if (!playing || m_sheetOpen) { m_keys.Disarm(); return; }
	const auto& saved = m_keys.Saved();
	if (std::none_of(saved.begin(), saved.end(), [](const auto& k) { return k.code != 0; })) return;
	const int index = m_keys.Pressed(m_keyboard.Keys());
	if (index >= 0) LoginKey(saved[index]);
}

void SettingsUI::CloseKeyEditor()
{
	m_keySlot = -1;
	m_capturing = m_released = false;
	if (m_creatingForKeys) m_editing = false;
	m_creatingForKeys = false;
	m_keyText.clear();
}

void SettingsUI::ChooseSlot(int index)
{
	if (index < 0 || index >= static_cast<int>(PlayerKeys::Count)) return;
	CloseKeyEditor();
	++m_playerDraft;
	m_keySlot = index;
	m_keyMessage.clear();
	m_localMessage.clear();
	const auto& binding = m_keys.Saved()[index];
	m_roster.index = 0;
	for (size_t i = 0; i < m_roster.players.size(); ++i) {
		const auto& p = m_roster.players[i];
		if (binding.uuid == p.uuid && binding.account == p.account) {
			m_roster.index = static_cast<int>(i);
			m_keyText = m_keyboard.Name(binding.code);
			break;
		}
	}
	Refresh();
}

void SettingsUI::SaveKey(bool clear)
{
	if (m_keySlot < 0 || m_capturing || m_creatingForKeys) return;
	PlayerKey key;
	if (!clear) {
		const auto* selected = m_roster.current();
		if (!selected) return;
		key = {selected->uuid, selected->account, m_keyboard.Code(m_keyText)};
		if (!key.code) {
			m_keyMessage = "Choose Capture key or enter a valid key name.";
			Refresh();
			return;
		}
	}
	m_keyMessage = m_keys.Save(m_keySlot, key);
	if (m_keyMessage.empty()) {
		m_keyMessage = clear ? "Assignment cleared." :
			"Press " + m_keyboard.Name(key.code) + " in a game to log in as " + m_roster.current()->name + ".";
		if (!m_keys.Persistent()) m_keyMessage += " This session only.";
		CloseKeyEditor();
	}
	Refresh();
}

void SettingsUI::CreatePlayer(bool forKeys)
{
	if (!forKeys) CloseKeyEditor();
	++m_playerDraft;
	m_keyMessage.clear();
	m_capturing = false;
	m_name = "Player " + std::to_string(m_locals.players.size() + 1);
	m_initials.clear();
	m_editId.clear();
	m_localMessage.clear();
	m_choice.clear();
	m_editing = true;
	m_creatingForKeys = forKeys;
	Refresh();
}

void SettingsUI::EditorItems(Rows& rows)
{
#ifdef KIKI_IC_MODE
	rows.Header("Local.Here", m_editId.empty() ? "Create player" : "Edit player");
	rows.Text("Local.Explain", LocalPlayersOnly() ? "This player is local only. Scores stay on this PC." :
		"This player is local only. Their scores and achievements stay on this PC and cannot be exported or synced.");
	auto field = [&](const char* id, const char* label, auto get, auto set) {
		PagedUIItemDef item {};
		item.type = PAGEDUI_ITEM_STRING;
		item.id = rows.DraftId(id);
		item.label = label;
		item.tooltip = "";
		item.context = this;
		item.flags = PAGEDUI_ITEMF_EXCLUDE_DEFAULTS;
		item.storage = PAGEDUI_STORAGE_PLUGIN;
		item.stringProp = { "", get, set };
		rows.items.push_back(item);
	};
	field("Local.Name", "Display name", GetName, SetName);
	field("Local.Initials", "Initials (up to 3)", GetInitials, SetInitials);
	rows.Action("Local.Save", "Save player", m_editId.empty() ? "The first local player becomes the default." : "Keep this player's existing records.", [](void* p) {
		auto& s = *static_cast<SettingsUI*>(p);
		if (!s.m_editing || s.m_name.empty() || s.m_name.find_first_of("\t\r\n") != std::string::npos ||
		    s.m_initials.find_first_of("\t\r\n") != std::string::npos) {
			s.m_localMessage = "Check the name and initials.";
		} else {
			s.LocalCommand(s.m_editId.empty() ? KIKI_IC_ADD_PLAYER : KIKI_IC_EDIT_PLAYER,
				"\t" + s.m_editId + "\t" + s.m_name + "\t" + s.m_initials);
			if (!s.m_editing && s.m_creatingForKeys) {
				s.m_creatingForKeys = false;
				s.m_keyMessage = s.m_localMessage;
				if (s.m_keySlot >= 0 && s.m_locals.current()) {
					for (size_t i = 0; i < s.m_roster.players.size(); ++i) {
						const auto& player = s.m_roster.players[i];
						if (!player.account && player.uuid == s.m_locals.current()->uuid)
							s.m_roster.index = static_cast<int>(i);
					}
					s.m_keyText.clear();
				}
			}
		}
		s.Refresh();
	});
	rows.Action("Local.Cancel", "Cancel", "Discard these edits.", [](void* p) {
		auto& s = *static_cast<SettingsUI*>(p);
		s.m_editing = s.m_creatingForKeys = false;
		s.m_localMessage.clear();
		s.Refresh();
	});
	if (LocalPlayersOnly()) return;
	rows.Header("Local.Away", "Play on other cabinets");
	rows.Text("Local.CreateProfile", "Create a separate profile at ic.kiki-pinball.com. Connect that profile on each PC you use.");
	rows.Text("Local.Benefits", "Share scores, compare achievements, or take your profile to another PC.");
#else
	(void)rows;
#endif
}

void SettingsUI::KeyItems(Rows& rows)
{
	if (!m_extended) return;
	if (m_creatingForKeys) {
		EditorItems(rows);
		rows.Text("Keys.EditStatus", m_localMessage);
		return;
	}
	if (m_keySlot < 0) {
		rows.Header("Keys.InGame", "In-game login");
		using Run = void (MSGPIAPI*)(void*);
		static constexpr Run choose[] = {
			[](void* p) { static_cast<SettingsUI*>(p)->ChooseSlot(0); },
			[](void* p) { static_cast<SettingsUI*>(p)->ChooseSlot(1); },
			[](void* p) { static_cast<SettingsUI*>(p)->ChooseSlot(2); },
			[](void* p) { static_cast<SettingsUI*>(p)->ChooseSlot(3); }
		};
		for (size_t i = 0; i < PlayerKeys::Count; ++i) {
			const auto& key = m_keys.Saved()[i];
			std::string label = "Slot " + std::to_string(i + 1) + "   ";
			std::string tip = "Choose a player, then assign a key.";
			if (key.code) {
				const auto player = std::find_if(m_roster.players.begin(), m_roster.players.end(), [&](const auto& p) {
					return p.uuid == key.uuid && p.account == key.account;
				});
				label += (player == m_roster.players.end() ? "Unavailable" : player->name) + "   /   " + m_keyboard.Name(key.code);
				tip = (key.account ? "Kiki IC." : "Local.") + std::string(" Select to change or clear this key.");
			} else label += "Choose player";
			rows.Action(rows.Hold("Keys.Slot" + std::to_string(i + 1)), label, tip, choose[i]);
		}
	} else {
		rows.Header("Keys.Choose", "Slot " + std::to_string(m_keySlot + 1) + "   /   Choose player");
		if (m_roster.current()) {
			PagedUIItemDef item {};
			item.type = PAGEDUI_ITEM_ENUM;
			item.id = rows.DraftId("Keys.Player");
			item.label = "Player";
			item.context = this;
			item.storage = PAGEDUI_STORAGE_PLUGIN;
			item.flags = PAGEDUI_ITEMF_EXCLUDE_DEFAULTS;
			item.enumProp = {0, static_cast<int>(m_roster.labels.size()), m_roster.labels.data(), 0,
				[](void* p) { return static_cast<SettingsUI*>(p)->m_roster.index; },
				[](void* p, int index) {
					auto& s = *static_cast<SettingsUI*>(p);
					if (index < 0 || static_cast<size_t>(index) >= s.m_roster.players.size()) return;
					s.m_roster.index = index;
					s.m_capturing = false;
					s.m_keyMessage.clear();
					s.Refresh();
				}};
			rows.items.push_back(item);
			rows.Header("Keys.Input", "Login key");
			if (m_capturing) {
				rows.Text("Keys.Wait", "Release the controls, then press one key within 10 seconds.");
				rows.Action("Keys.Stop", "Stop capture", "Leave the assignment unchanged.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p);
					s.m_capturing = false;
					s.Refresh();
				});
			} else if (m_keyboard) {
				rows.Action("Keys.Capture", "Capture key", "Press an unused key or a cabinet button mapped to a key.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p);
					if (!s.m_sheetOpen || s.m_keySlot < 0) return;
					s.m_keyMessage.clear();
					s.m_capturing = true;
					s.m_released = false;
					s.m_captureUntil = std::chrono::steady_clock::now() + std::chrono::seconds(10);
					s.Refresh();
				});
				PagedUIItemDef key {};
				key.id = rows.DraftId("Keys.Name");
				key.type = PAGEDUI_ITEM_STRING;
				key.label = "Key name";
				key.tooltip = "Or type a name such as F8 or Space. VPX still runs any other actions bound to that key.";
				key.context = this;
				key.storage = PAGEDUI_STORAGE_PLUGIN;
				key.flags = PAGEDUI_ITEMF_EXCLUDE_DEFAULTS;
				key.stringProp = {"", [](void* p) { return static_cast<SettingsUI*>(p)->m_keyText.c_str(); },
					[](void* p, const char* value) {
						auto& s = *static_cast<SettingsUI*>(p);
						s.m_keyText = value ? value : "";
						if (!s.m_keyMessage.empty()) { s.m_keyMessage.clear(); s.Refresh(); }
					}};
				rows.items.push_back(key);
				rows.Action("Keys.Save", "Save assignment", "Use this shortcut across VPX tables.", [](void* p) {
					static_cast<SettingsUI*>(p)->SaveKey(false);
				});
			} else rows.Text("Keys.Unavailable", "This VPX build does not expose SDL keyboard input. Use the login actions instead.");
		} else rows.Text("Keys.Empty", "Create a local player or connect a Kiki IC profile first.");
		if (m_keys.Saved()[m_keySlot].code && !m_capturing)
			rows.Action("Keys.Clear", "Clear assignment", "Keep the player and remove the shortcut.", [](void* p) {
				static_cast<SettingsUI*>(p)->SaveKey(true);
			});
		rows.Action("Keys.Cancel", "Back to player keys", "Discard changes to this shortcut.", [](void* p) {
			auto& s = *static_cast<SettingsUI*>(p);
			s.CloseKeyEditor();
			s.m_keyMessage.clear();
			s.Refresh();
		});
	}
	rows.Text("Keys.Status", m_keyMessage);
	if (!m_capturing && (m_keySlot < 0 || !m_roster.current())) {
		rows.Header("Keys.Players", "Players");
		rows.Action("Keys.Create", "Create player", "This player is local only.", [](void* p) {
			static_cast<SettingsUI*>(p)->CreatePlayer(true);
		});
		if (!LocalPlayersOnly() && m_connectedId.empty()) rows.Link(Section::Account, "Connect a profile", "Use an existing website profile.", "Keys.Connect");
	}
}

} // namespace Kiki
