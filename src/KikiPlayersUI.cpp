// license:GPLv3+
#include "KikiSettingsUI.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace Kiki {

const SettingsUI::Player* SettingsUI::Picker::current() const
{
	return index >= 0 && static_cast<size_t>(index) < players.size() ? &players[index] : nullptr;
}

void SettingsUI::Picker::load(const char* rows, const std::string& selected, bool guest)
{
	std::istringstream input(rows);
	std::string line;
	index = 0;
	labels.clear();
	players.clear();
	while (std::getline(input, line)) {
		Player player;
		std::istringstream fields(line);
		if (!std::getline(fields, player.uuid, '\t') || player.uuid.empty() ||
		    !std::getline(fields, player.name, '\t')) continue;
		std::getline(fields, player.initials);
		if (guest)
			player.label = "@" + player.name + (player.initials == "1" ? " (saved)" : " (this session)");
		else
			player.label = player.name + (player.initials.empty() ? "" : " (" + player.initials + ")");
		if (player.uuid == selected) index = static_cast<int>(players.size());
		players.push_back(std::move(player));
	}
	for (const auto& p : players) labels.push_back(p.label.c_str());
}

#ifdef KIKI_IC_MODE
namespace {
kiki_host_ic_pair_state Request()
{
	kiki_host_ic_pair_state value {};
	value.size = sizeof(value);
	value.abi = KIKI_HOST_ABI;
	return value;
}
}
#endif

void SettingsUI::ReadMode()
{
#ifdef KIKI_IC_MODE
	if (!m_pair) return;
	auto value = Request();
	if (!m_pair(KIKI_IC_MODE, nullptr, &value)) {
		m_extended = true;
		m_online = value.seconds != 0;
	}
#endif
}

void SettingsUI::SetMode(bool online)
{
#ifdef KIKI_IC_MODE
	if (!m_pair || m_pairWorker.joinable() || m_pairState == KIKI_IC_CODE || m_pairState == KIKI_IC_PENDING) return;
	auto value = Request();
	if (m_pair(online ? KIKI_IC_USE_ONLINE : KIKI_IC_USE_LOCAL, nullptr, &value)) {
		m_loginStatus = "Could not save the login preference.";
	} else {
		m_online = value.seconds != 0;
		m_loginStatus.clear();
		m_lastResult.clear();
		m_choice.clear();
		if (!m_online) {
			m_inviteCode.clear();
			m_guests = {};
			m_guestMessage.clear();
		}
	}
	Refresh();
#else
	(void)online;
#endif
}

void MSGPIAPI SettingsUI::RefreshPlayers(void* context)
{
#ifdef KIKI_IC_MODE
	auto& self = *static_cast<SettingsUI*>(context);
	self.ReadMode();
	if (!self.m_extended) return;
	self.LocalCommand(KIKI_IC_PLAYERS);
	// Only local reads run as part of opening the sheet. Pairing and guest
	// operations stay on the worker. Never poll from GetItemCount/GetItems.
	if (!self.m_confirmRemove && self.m_pairState != KIKI_IC_PENDING && self.m_pairState != KIKI_IC_CODE &&
	    !self.m_pairWorker.joinable()) {
		auto value = Request();
		if (self.m_pair(KIKI_IC_PROFILE, nullptr, &value)) {
			self.m_reportTarget.clear();
			self.m_guests = {};
			self.m_inviteCode.clear();
			self.m_guestMessage.clear();
			self.m_connectedId.clear();
			self.m_connectedName.clear();
			self.m_ownerLabel.clear();
			self.m_pairStatus.clear();
		} else {
			if (self.m_connectedId != value.uuid) {
				self.m_reportTarget.clear();
				self.m_guests = {};
				self.m_inviteCode.clear();
				self.m_guestMessage.clear();
			}
			self.m_connectedId = value.uuid;
			self.m_connectedName = value.username;
			self.m_pairStatus = value.message;
			self.m_ownerLabel = std::string("Log in as ") + value.name;
			if (*value.initials) self.m_ownerLabel += " (" + std::string(value.initials) + ")";
		}
	}
#else
	(void)context;
#endif
}

void SettingsUI::LocalCommand(uint32_t action, const std::string& argument)
{
#ifdef KIKI_IC_MODE
	auto value = Request();
	const std::string path = m_stateDirectory ? m_stateDirectory() : "";
	const auto before = m_locals.current() ? m_locals.current()->uuid : "";
	if (!m_pair || m_pair(action, (path + argument).c_str(), &value)) {
		m_localMessage = action == KIKI_IC_PLAYERS ? "Cannot read the player file." :
			"Could not update players. Check the name, initials and player file.";
		if (action == KIKI_IC_PLAYERS) {
			m_locals = {};
			m_default.clear();
			m_localLabel.clear();
		}
		return;
	}
	m_default = value.uuid;
	const bool keep = action == KIKI_IC_EDIT_PLAYER || action == KIKI_IC_PLAYERS;
	m_locals.load(value.avatar, keep && !before.empty() ? before : m_default, false);
	if (action == KIKI_IC_ADD_PLAYER && !m_locals.players.empty())
		m_locals.index = static_cast<int>(m_locals.players.size()) - 1;
	m_localLabel.clear();
	for (const auto& player : m_locals.players)
		if (player.uuid == m_default) m_localLabel = "Log in as " + player.label;
	if (m_locals.players.empty() && !m_default.empty()) m_localLabel = "Log in standalone player";
	m_localMessage.clear();
	if (action != KIKI_IC_PLAYERS) {
		m_editing = false;
		m_choice.clear();
		m_lastResult.clear();
		m_localMessage = action == KIKI_IC_DELETE_PLAYER ? "Local player removed." :
			action == KIKI_IC_DEFAULT_PLAYER ? "Default player saved." : "Local player saved.";
	}
#else
	(void)action;
	(void)argument;
#endif
}

int MSGPIAPI SettingsUI::GetPlayer(void* p) { return static_cast<SettingsUI*>(p)->m_locals.index; }
int MSGPIAPI SettingsUI::GetGuest(void* p) { return static_cast<SettingsUI*>(p)->m_guests.index; }
void MSGPIAPI SettingsUI::SetPlayer(void* p, int value)
{
	auto& self = *static_cast<SettingsUI*>(p);
	if (value < 0 || static_cast<size_t>(value) >= self.m_locals.players.size()) return;
	self.m_locals.index = value;
	self.m_choice.clear();
	self.m_localMessage.clear();
	self.m_lastResult.clear();
	self.Refresh();
}
void MSGPIAPI SettingsUI::SetGuest(void* p, int value)
{
	auto& self = *static_cast<SettingsUI*>(p);
	if (value < 0 || static_cast<size_t>(value) >= self.m_guests.players.size()) return;
	self.m_guests.index = value;
	self.m_choice.clear();
	self.Refresh();
}
const char* MSGPIAPI SettingsUI::GetName(void* p) { return static_cast<SettingsUI*>(p)->m_name.c_str(); }
const char* MSGPIAPI SettingsUI::GetInitials(void* p) { return static_cast<SettingsUI*>(p)->m_initials.c_str(); }
void MSGPIAPI SettingsUI::SetName(void* p, const char* s) { static_cast<SettingsUI*>(p)->m_name = s ? s : ""; }
void MSGPIAPI SettingsUI::SetInitials(void* p, const char* s) { static_cast<SettingsUI*>(p)->m_initials = s ? s : ""; }

void SettingsUI::InvitePlayers()
{
#ifdef KIKI_IC_MODE
	ReadMode();
	if (m_extended && m_online && !m_connectedId.empty() &&
	    m_pairState != KIKI_IC_PENDING && m_pairState != KIKI_IC_CODE) RequestPair(KIKI_IC_INVITE);
#endif
}

void MSGPIAPI SettingsUI::CheckInvite(void* p)
{
#ifdef KIKI_IC_MODE
	auto& self = *static_cast<SettingsUI*>(p);
	self.m_inviteScheduled = false;
	if (!self.m_pair || !self.m_online || self.m_inviteCode.empty() ||
	    self.m_pairState == KIKI_IC_CODE || self.m_pairState == KIKI_IC_PENDING) return;
	if (self.m_pairWorker.joinable()) {
		self.m_inviteScheduled = true;
		self.m_msg->RunOnMainThread(self.m_endpoint, 2.0, CheckInvite, &self);
	} else self.RequestPair(KIKI_IC_GUESTS);
#else
	(void)p;
#endif
}

void SettingsUI::ToolReady()
{
#ifdef KIKI_IC_MODE
	const auto& result = m_pairResult;
	if (m_pairAction == KIKI_IC_RESULTS) {
		const auto& expected = m_reportTarget == "synced" ? m_connectedId : m_reportTarget;
		if (!result.state || expected.empty() || expected != result.uuid) {
			m_lastResult = "Could not read results. Refresh the profile.";
			return;
		}
		m_lastResult = result.message;
		std::istringstream rows(result.avatar);
		std::string line;
		while (std::getline(rows, line)) {
			std::istringstream row(line);
			std::string game, status, score, session, slot, ball;
			if (!std::getline(row, game, '\t') || !std::getline(row, status, '\t') || !std::getline(row, score, '\t')) continue;
			std::replace(game.begin(), game.end(), '_', ' ');
			if (status == "award") {
				std::replace(score.begin(), score.end(), '_', ' ');
				m_reports.push_back(game + " / Earned " + score);
				continue;
			}
			for (auto i = score.size(); i > 3; i -= 3) score.insert(i - 3, ",");
			if (status == "score") m_reports.push_back(game + " / Best " + score);
			else if (std::getline(row, session, '\t') && std::getline(row, slot, '\t') && std::getline(row, ball, '\t'))
				m_reports.push_back(game + " / P" + slot + " / " +
					(status == "final" ? "Final" : status == "aborted" ? "Aborted" : "Ball " + ball) + " " + score);
		}
		return;
	}
	m_guestMessage = result.state ? result.message : "Guest list unavailable. Refresh to retry.";
	m_inviteCode.clear();
	if (result.state) {
		auto selected = m_guests.current() ? m_guests.current()->uuid : "";
		m_guests.load(result.avatar, selected, true);
		if (!m_guests.current() || selected != m_guests.current()->uuid) m_choice.clear();
		if (result.code[0]) {
			m_inviteCode = std::string("Join code   ") + result.code;
			m_guestMessage += "   (" + std::to_string(result.seconds) + "s)";
			if (!m_inviteScheduled) {
				m_inviteScheduled = true;
				m_msg->RunOnMainThread(m_endpoint, 5.0, CheckInvite, this);
			}
		}
	}
#endif
}

void SettingsUI::PlayerItems(Section section, std::vector<PagedUIItemDef>& items)
{
	auto info = [&](const char* id, const char* text) {
		if (!text || !*text) return;
		PagedUIItemDef item {};
		item.type = PAGEDUI_ITEM_INFO;
		item.id = id;
		item.label = text;
		items.push_back(item);
	};
	auto action = [&](const char* id, const char* label, const char* tip, void (MSGPIAPI* run)(void*)) {
		PagedUIItemDef item {};
		item.type = PAGEDUI_ITEM_ACTION;
		item.id = id;
		item.label = label;
		item.tooltip = tip;
		item.context = this;
		item.action.Run = run;
		items.push_back(item);
	};
	if (section == Section::Players) {
		if (m_extended) {
			info("Ic.Mode", m_online ? "Player Login uses Kiki IC" : "Player Login uses a local profile");
			if (m_locals.players.empty() && m_connectedId.empty())
				info("Ic.Anonymous", "You can play without signing in.");
		}
		if (m_login && (!m_extended || (!m_online && (!m_localLabel.empty() || HasText("PlayerUuid")))))
			action("Ic.Login", m_localLabel.empty() ? "Log in active player" : m_localLabel.c_str(),
			       "Use the default local player. Records stay on this computer.", Login);
		if (m_linked && (!m_extended || (m_online && !m_connectedId.empty())))
			action("Ic.LinkedLogin", m_ownerLabel.empty() ? "Log in paired player" : m_ownerLabel.c_str(),
			       "Use the cabinet owner's Kiki IC profile for this game.", LinkedLogin);
		info("Ic.LoginStatus", m_loginStatus.c_str());
		info("Ic.ActiveInvite", m_inviteCode.c_str());
	}
#ifdef KIKI_IC_MODE
	auto reports = [&](const std::string& target) {
		if (target.empty() || m_reportTarget != target || m_lastResult.empty()) return;
		info("Results.Summary", m_lastResult.c_str());
		static constexpr const char* ids[] {"Results.1", "Results.2", "Results.3", "Results.4", "Results.5"};
		for (size_t i = 0; i < std::size(ids) && m_reportStart + i < m_reports.size(); ++i)
			info(ids[i], m_reports[m_reportStart+i].c_str());
		if (m_reportStart) action("Results.Prev", "Previous results", "Show the previous five records.", [](void* p) {
			auto& s = *static_cast<SettingsUI*>(p);
			if (s.m_reportStart >= 5) s.m_reportStart -= 5;
			s.Refresh();
		});
		if (m_reportStart+std::size(ids) < m_reports.size())
			action("Results.Next", "More results", "Show five more records.", [](void* p) {
				auto& s = *static_cast<SettingsUI*>(p);
				if (s.m_reportStart + 5 < s.m_reports.size()) s.m_reportStart += 5;
				s.Refresh();
			});
	};
	auto select = [&](const char* id, const char* label, Picker& picker, bool guest) {
		PagedUIItemDef item {};
		item.type = PAGEDUI_ITEM_ENUM;
		item.id = id;
		item.label = label;
		item.context = this;
		item.flags = PAGEDUI_ITEMF_EXCLUDE_DEFAULTS;
		item.storage = PAGEDUI_STORAGE_PLUGIN;
		item.enumProp = { 0, static_cast<int>(picker.labels.size()), picker.labels.data(), 0,
			guest ? GetGuest : GetPlayer, guest ? SetGuest : SetPlayer };
		items.push_back(item);
	};
	if (m_extended && section == Section::Local) {
		info("Local.Private", "Local scores and achievements stay here and cannot be uploaded.");
		if (m_online) action("Local.Mode", "Use local players only", "Pause Kiki IC communication and keep the pairing.",
			[](void* p) { static_cast<SettingsUI*>(p)->SetMode(false); });
		if (m_editing) {
			auto text = [&](const char* id, const char* label, auto get, auto set) {
				PagedUIItemDef item {};
				item.type = PAGEDUI_ITEM_STRING;
				item.id = id;
				item.label = label;
				item.tooltip = "Use a keyboard to edit. Save player applies these changes.";
				item.context = this;
				item.flags = PAGEDUI_ITEMF_EXCLUDE_DEFAULTS;
				item.storage = PAGEDUI_STORAGE_PLUGIN;
				item.stringProp = { "", get, set };
				items.push_back(item);
			};
			text("Local.Name", "Display name", GetName, SetName);
			text("Local.Initials", "Initials (up to 3)", GetInitials, SetInitials);
			action("Local.Save", "Save player", "The first player becomes the default.", [](void* p) {
				auto& s = *static_cast<SettingsUI*>(p);
				s.LocalCommand(s.m_editId.empty() ? KIKI_IC_ADD_PLAYER : KIKI_IC_EDIT_PLAYER,
					"\t" + s.m_editId + "\t" + s.m_name + "\t" + s.m_initials);
				s.Refresh();
			});
			action("Local.Cancel", "Cancel", "Discard these edits.", [](void* p) {
				auto& s = *static_cast<SettingsUI*>(p);
				s.m_editing = false;
				s.m_localMessage.clear();
				s.Refresh();
			});
		} else {
			if (const auto* selected = m_locals.current()) {
				select("Local.Picker", "Player", m_locals, false);
				if (m_scan) action("Local.Login", "Log in selected player", "The game assigns the next available position.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p);
					if (const auto* player = s.m_locals.current()) s.m_localMessage = s.m_scan(player->uuid.c_str());
					s.Refresh();
				});
				if (selected->uuid == m_default) info("Local.Current", "Default local player");
				else action("Local.Default", "Set as default player", "Use this player for the local login shortcut.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p);
					if (const auto* player = s.m_locals.current()) s.LocalCommand(KIKI_IC_DEFAULT_PLAYER, "\t" + player->uuid);
					s.Refresh();
				});
				action("Local.Recent", "View local results", "Read game reports for this player.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p);
					if (const auto* player = s.m_locals.current()) s.RequestPair(KIKI_IC_RESULTS, player->uuid);
				});
				reports(selected->uuid);
				action("Local.Edit", "Edit player", "Change the name or initials without changing identity.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p);
					if (const auto* item = s.m_locals.current()) {
						s.m_editId = item->uuid; s.m_name = item->name; s.m_initials = item->initials;
						s.m_choice.clear(); s.m_editing = true; s.Refresh();
					}
				});
				action("Local.Delete", m_choice == selected->uuid ? "Confirm removal" : "Remove player",
					"Remove this profile from the roster. Machine records are preserved.", [](void* p) {
						auto& s = *static_cast<SettingsUI*>(p);
						if (const auto* item = s.m_locals.current()) {
							if (s.m_choice == item->uuid) s.LocalCommand(KIKI_IC_DELETE_PLAYER, "\t" + item->uuid);
							else s.m_choice = item->uuid;
							s.Refresh();
						}
					});
				if (m_choice == selected->uuid) action("Local.Keep", "Keep player", "Cancel removal.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p); s.m_choice.clear(); s.Refresh();
				});
			}
			action("Local.Add", "Add local player", "Use the suggested name or type a new one.", [](void* p) {
				auto& s = *static_cast<SettingsUI*>(p);
				s.m_name = "Player " + std::to_string(s.m_locals.players.size() + 1);
				s.m_initials.clear(); s.m_editId.clear(); s.m_choice.clear();
				s.m_editing = true; s.Refresh();
			});
		}
		info("Local.Status", m_localMessage.c_str());
	}
	if (m_extended && section == Section::Guests && m_online && !m_connectedId.empty()) {
		info("Guests.Cabinet", m_pairStatus.c_str());
		info("Guests.Code", m_inviteCode.c_str());
		info("Guests.Status", m_guestMessage.c_str());
		if (m_inviteCode.empty())
			action("Guests.Invite", "Start inviting", "Guests can join this table until it closes.", [](void* p) {
				static_cast<SettingsUI*>(p)->InvitePlayers();
			});
		else action("Guests.Stop", "Stop inviting", "Keep existing guests and close this code.", [](void* p) {
			static_cast<SettingsUI*>(p)->RequestPair(KIKI_IC_CLOSE_INVITE);
		});
		action("Guests.Refresh", "Refresh guest list", "See guests and saved access.", [](void* p) {
			static_cast<SettingsUI*>(p)->RequestPair(KIKI_IC_GUESTS);
		});
		if (const auto* guest = m_guests.current()) {
			select("Guests.Picker", "Guest", m_guests, true);
			if (guest->initials != "1") action("Guests.Save", "Grant permanent access",
				"Allow future logins until you remove access.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p);
					if (const auto* item = s.m_guests.current()) s.RequestPair(KIKI_IC_SAVE_GUEST, item->uuid);
				});
			action("Guests.Remove", guest->uuid == m_choice ? "Confirm removal" : "Remove guest",
			       "Prevents future logins. Anyone already signed in stays until the game signs them out.", [](void* p) {
				auto& s = *static_cast<SettingsUI*>(p);
				if (const auto* item = s.m_guests.current()) {
					if (s.m_choice == item->uuid) {
						s.m_choice.clear();
						s.RequestPair(KIKI_IC_REMOVE_GUEST, item->uuid);
					} else { s.m_choice = item->uuid; s.Refresh(); }
				}
			});
			if (guest->uuid == m_choice) action("Guests.Keep", "Keep guest", "Cancel removal.", [](void* p) {
				auto& s = *static_cast<SettingsUI*>(p); s.m_choice.clear(); s.Refresh();
			});
		}
	}
#endif
	if (section != Section::Account || !m_pair) return;
	info("Ic.Description", "Kiki IC uses a separate profile. Edit it at ic.kiki-pinball.com.");
#ifdef KIKI_IC_MODE
	if (m_extended && !m_online) {
		action("Ic.UseOnline", "Enable Kiki IC", "Allow online login and syncing. Local records stay private.", [](void* p) {
			static_cast<SettingsUI*>(p)->SetMode(true);
		});
		info("Ic.PairStatus", m_pairStatus.c_str());
		return;
	}
	if (m_extended && !m_connectedId.empty() && !m_confirmRemove && m_pairState != KIKI_IC_CODE && m_pairState != KIKI_IC_PENDING) {
		action("Ic.Records", "View Kiki IC results", "View recent games, personal bests and earned achievements.", [](void* p) {
			static_cast<SettingsUI*>(p)->RequestPair(KIKI_IC_RESULTS, "synced");
		});
		reports("synced");
	}
#endif
	info("Ic.PairStatus", m_pairStatus.c_str());
	if (m_confirmRemove) {
		action("Ic.Keep", "Keep connection", "Cancel removal", KeepConnection);
		action("Ic.Disconnect", "Disconnect", "Only remove the displayed link", RemoveConnection);
	} else if (m_pairState == KIKI_IC_CODE) {
		action("Ic.Cancel", "Cancel pairing", "End this request", CancelPair);
	} else if (m_pairState == KIKI_IC_PENDING) {
		action("Ic.Pair", "Accept pairing", "Approve this player", Pair);
		action("Ic.Cancel", "Decline", "End this request", CancelPair);
	} else {
		action("Ic.Pair", m_connectedId.empty() ? "Connect cabinet" : "Re-pair cabinet",
		       "Enter the code at ic.kiki-pinball.com", Pair);
#ifdef KIKI_IC_CONNECT
		action("Ic.Approval", "Connect with approval", "Review the player before connecting", WithApproval);
		if (!m_connectedId.empty())
			action("Ic.Remove", "Remove connection", "Disconnect this cabinet only", RemoveConnection);
#endif
	}
}

} // namespace Kiki
