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
	if (!m_pair || LocalPlayersOnly() || m_pairWorker.joinable() || m_pairState == KIKI_IC_CODE || m_pairState == KIKI_IC_PENDING) return;
	auto value = Request();
	if (m_pair(online ? KIKI_IC_USE_ONLINE : KIKI_IC_USE_LOCAL, nullptr, &value)) {
		m_loginStatus = "Could not save the login preference.";
	} else {
		m_online = value.seconds != 0;
		m_loginStatus.clear();
		m_choice.clear();
		if (!m_online) {
			m_inviteCode.clear();
			m_guests = {};
			m_guestMessage.clear();
		}
		BuildRoster();
		ReadResults();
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
	if (self.LocalPlayersOnly()) return;
	// Only local reads run as part of opening the sheet. Pairing and guest
	// operations stay on the worker. Never poll from GetItemCount/GetItems.
	if (!self.m_confirmRemove && self.m_pairState != KIKI_IC_PENDING && self.m_pairState != KIKI_IC_CODE &&
	    !self.m_pairWorker.joinable()) {
		auto value = Request();
		if (self.m_pair(KIKI_IC_PROFILE, nullptr, &value)) {
			self.m_guests = {};
			self.m_inviteCode.clear();
			self.m_guestMessage.clear();
			self.m_connectedId.clear();
			self.m_connectedName.clear();
			self.m_ownerLabel.clear();
			self.m_pairStatus.clear();
		} else {
			if (self.m_connectedId != value.uuid) {
				self.m_guests = {};
				self.m_inviteCode.clear();
				self.m_guestMessage.clear();
			}
			self.m_connectedId = value.uuid;
			self.m_connectedName = value.username;
			self.m_ownerName = value.name;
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
		BuildRoster();
		ReadResults();
		m_editing = false;
		m_choice.clear();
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
	if (m_extended && OnlinePlayers() && !m_connectedId.empty() &&
	    m_pairState != KIKI_IC_PENDING && m_pairState != KIKI_IC_CODE) RequestPair(KIKI_IC_INVITE);
#endif
}

void MSGPIAPI SettingsUI::CheckInvite(void* p)
{
#ifdef KIKI_IC_MODE
	auto& self = *static_cast<SettingsUI*>(p);
	self.m_inviteScheduled = false;
	if (!self.m_pair || !self.OnlinePlayers() || self.m_inviteCode.empty() ||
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

const char* SettingsUI::Rows::Hold(std::string text)
{
	labels.push_back(std::move(text));
	return labels.back().c_str();
}

// VPX snapshots editable fields by ID for the whole settings session.
// An edit keeps the same IDs across refreshes, but Undo must not restore
// the previous slot or another player's name into a new draft.
const char* SettingsUI::Rows::DraftId(const char* field)
{
	return Hold(std::string(field) + "." + std::to_string(ui.m_playerDraft));
}

void SettingsUI::Rows::Text(const char* id, std::string text, PagedUIItemType type)
{
	if (text.empty()) return;
	PagedUIItemDef item {};
	item.type = type;
	item.id = id;
	item.label = Hold(std::move(text));
	items.push_back(item);
}

void SettingsUI::Rows::Header(const char* id, std::string text)
{
	Text(id, std::move(text), PAGEDUI_ITEM_HEADER);
}

void SettingsUI::Rows::Action(const char* id, std::string label, std::string tip, void (MSGPIAPI* run)(void*))
{
	PagedUIItemDef item {};
	item.type = PAGEDUI_ITEM_ACTION;
	item.id = id;
	item.label = Hold(std::move(label));
	item.tooltip = Hold(std::move(tip));
	item.context = &ui;
	item.action.Run = run;
	items.push_back(item);
}

void SettingsUI::Rows::Link(Section section, std::string label, std::string tip, const char* id)
{
	const auto& page = pages[static_cast<size_t>(section)];
	PagedUIItemDef item {};
	item.type = PAGEDUI_ITEM_SUBPAGE;
	item.id = id ? id : page.id;
	item.subpage.pageId = page.info.id;
	item.label = label.empty() ? page.info.title : Hold(std::move(label));
	item.tooltip = tip.empty() ? page.info.info : Hold(std::move(tip));
	items.push_back(item);
}

void MSGPIAPI SettingsUI::BeginEdit(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
	self.m_sheetOpen = true;
	self.m_keys.Reload();
	self.m_keys.Disarm();
	RefreshPlayers(context);
	self.BuildRoster();
	{
		std::lock_guard lock(self.m_tableMutex);
		self.m_gameId = self.m_activeGame;
	}
	self.ReadResults();
}

void MSGPIAPI SettingsUI::EndEdit(void* context, int)
{
	auto& self = *static_cast<SettingsUI*>(context);
	self.m_sheetOpen = false;
	self.m_reloadReports = false;
	self.m_keys.Disarm();
	self.CloseKeyEditor();
	self.m_editing = false;
	self.m_choice.clear();
	self.m_keyMessage.clear();
}

void SettingsUI::ReadResults()
{
#ifdef KIKI_IC_MODE
	m_summary = {};
	if (m_reportWorker.joinable()) {
		m_reloadReports = true;
		return;
	}
	if (!m_extended || !m_pair || m_gameId.empty() || !m_sheetOpen) return;
	std::vector<PlayerResults::Record> roster;
	for (const auto& p : m_roster.players)
		roster.push_back({p.uuid, p.name, p.account});
	if (roster.empty()) return;
	// Never request "synced" on a menu visit. Both UUID and "paired" are
	// local reads. Keep directory scans off the VPX API thread.
	try {
		m_reportWorker = std::thread([this, pair=m_pair, game=m_gameId, includeAwards=!LocalPlayersOnly(), players=std::move(roster)]() mutable {
			try {
				for (auto& player : players) {
					auto value = Request();
					// Reserved selectors have different privacy semantics. A bad
					// local row must never turn an offline read into "synced".
					if ((!player.account && (player.id == "paired" || player.id == "synced")) ||
					    pair(KIKI_IC_RESULTS, player.account ? "paired" : player.id.c_str(), &value) ||
					    !value.state || player.id != value.uuid) {
						player.unavailable = true;
						continue;
					}
					PlayerResults::Read(player, game, value.avatar, includeAwards);
				}
				m_nextSummary = PlayerResults::Summarize(std::move(players));
			} catch (...) {
				m_nextSummary = {};
				m_nextSummary.incomplete = true;
			}
			m_msg->RunOnMainThread(m_endpoint, 0, ReportsReady, this);
		});
	} catch (...) { m_summary.incomplete = true; }
#endif
}

void MSGPIAPI SettingsUI::ReportsReady(void* context)
{
	auto& self = *static_cast<SettingsUI*>(context);
	if (!self.m_reportWorker.joinable()) return;
	self.m_reportWorker.join();
	if (!self.m_sheetOpen || !self.m_pair) return;
	if (std::exchange(self.m_reloadReports, false)) self.ReadResults();
	else self.m_summary = std::move(self.m_nextSummary);
	self.Refresh();
}

void SettingsUI::ResultItems(Section section, Rows& rows)
{
	const auto& data = m_summary;
	const bool detail = section == Section::Highlights;
	const std::string game = m_gameId.empty() ? "" : PlayerResults::GameTitle(m_gameId);
	const bool loading = m_reportWorker.joinable();
	const std::string empty = game.empty() ? "Load a supported SPIKE table to see results." :
		loading ? "Reading results from this PC..." :
		data.incomplete ? "Some player records could not be read." :
		data.tied ? "Several players share the latest report time." :
		"No player recorded for this game yet.";
	if (!detail) {
		const std::string heading = data.hasFinish ? "Best scores on this PC" : "Personal bests";
		// Headers cannot wrap. Keep long titles and player names in info rows.
		const bool inlineTitle = game.size() <= 32;
		rows.Header("Results.Bests", game.empty() || !inlineTitle ? heading : game + "    /    " + heading);
		if (!inlineTitle) rows.Text("Results.Game", game);
		for (size_t i = 0; i < data.scores.size(); ++i)
			rows.Text(rows.Hold("Results.Best." + std::to_string(i + 1)), data.scores[i]);
		if (data.scores.empty()) rows.Text("Results.None", game.empty() || loading || data.incomplete ?
			empty : "No scores recorded for this game yet.");
		if (!data.unranked.empty()) rows.Text("Results.Unranked", "No score yet   " + data.unranked);
		if (data.hasFinish) rows.Text("Results.Finish", "* Highest saved finish. A personal best may differ.");
	} else if (!game.empty()) {
		rows.Text("Highlights.Game", game + (data.player.empty() ? "" :
			data.account ? "    /    Kiki IC" : "    /    Local records stay on this PC."));
	}

	const bool shortName = !data.player.empty() && data.player.size() <= 26;
	rows.Header(detail ? "Highlights.Last" : "Results.Last", shortName ? "Last player    /    " + data.player : "Last player");
	if (!shortName && !data.player.empty()) rows.Text(detail ? "Highlights.Name" : "Results.Name", data.player);
	if (!detail) {
		std::string caption = data.player.empty() ? empty : LocalPlayersOnly() ? data.best : data.count;
		if (!LocalPlayersOnly() && !data.latest.empty()) caption = data.latest + "   /   " + data.count;
		rows.Link(Section::Highlights, "Player highlights", caption);
		return;
	}
	if (data.player.empty()) {
		rows.Text("Results.Unknown", empty);
	} else {
		rows.Text("Results.Best", data.best);
	}
	if (LocalPlayersOnly()) return;
	rows.Header("Results.Achievements", "Latest achievements");
	rows.Text("Results.Count", data.player.empty() ? "The last player's unlocks will appear here." : data.count);
	for (size_t i = 0; i < data.awards.size(); ++i)
		rows.Text(rows.Hold("Results.Award." + std::to_string(i + 1)), data.awards[i]);
	rows.Header("Results.More", "More on Kiki IC");
	rows.Text("Results.Website", "Visit ic.kiki-pinball.com for your synced scores and achievements.");
}

void SettingsUI::LoginItems(Rows& rows)
{
	rows.Header("Login.Reader", "In-game login");
	if (m_login && (!m_extended || !m_localLabel.empty() || (!OnlinePlayers() && HasText("PlayerUuid"))))
		rows.Action("Ic.Login", m_localLabel.empty() ? "Log in active player" : m_localLabel,
			"Use the default local player. Records stay on this PC.", Login);
	if (!LocalPlayersOnly() && m_linked && (!m_extended || (m_online && !m_connectedId.empty())))
		rows.Action("Ic.LinkedLogin", m_ownerLabel.empty() ? "Log in paired player" : m_ownerLabel,
			"Use the connected Kiki IC profile for this game.", LinkedLogin);
	rows.Text("Ic.LoginStatus", m_loginStatus);
	if (!LocalPlayersOnly()) rows.Text("Ic.ActiveInvite", m_inviteCode);
	rows.Header("Ic.Profiles", LocalPlayersOnly() ? "Players on this PC" : "Players and connections");
	rows.Link(Section::Local, m_extended && m_locals.players.empty() ? "Create local player" : "Local players");
	if (!LocalPlayersOnly()) rows.Link(Section::Account, m_connectedId.empty() ? "Connect to Kiki IC" : "Kiki IC profile");
	if (m_extended && OnlinePlayers() && !m_connectedId.empty()) rows.Link(Section::Guests);
	if (std::any_of(m_entries.begin(), m_entries.end(), [](const Entry& e) {
		return std::string_view(e.setting->propId) == "IcPairedLoginKey";
	})) rows.Header("Keys.Other", "Other shortcuts");
}

void SettingsUI::AccountItems(Rows& rows)
{
	const bool offline = LocalPlayersOnly() || (m_extended && !m_online);
	const bool pairing = m_pairState == KIKI_IC_CODE || m_pairState == KIKI_IC_PENDING;
	if (!offline && !pairing) {
		rows.Header("Ic.Step", m_confirmRemove ? "Remove connection" : m_connectedId.empty() ? "Connect a profile" : "Connected profile");
		rows.Text("Ic.PairStatus", m_pairStatus);
		if (!m_confirmRemove) rows.Text("Ic.Description", m_connectedId.empty() ?
			"Create your profile at ic.kiki-pinball.com first." : "Pairing and game login are separate.");
	}
#ifdef KIKI_IC_CONNECT
	// VPX only calls BeginEdit/EndEdit when at least one plugin property
	// exists. Keep this one enumerated even on an empty, offline cabinet.
	if (m_extended) {
		PagedUIItemDef option {};
		option.type = PAGEDUI_ITEM_BOOL;
		option.id = "Ic.Ask";
		option.label = "Ask for approval on this PC";
		option.tooltip = "Check the player's name before connecting.";
		option.context = this;
		option.storage = PAGEDUI_STORAGE_PLUGIN;
		option.flags = PAGEDUI_ITEMF_EXCLUDE_DEFAULTS;
		if (offline || m_confirmRemove || pairing)
			option.flags |= PAGEDUI_ITEMF_HIDDEN;
		option.boolProp = {1, [](void* p) -> int { return static_cast<SettingsUI*>(p)->m_approval; },
			[](void* p, int v) { static_cast<SettingsUI*>(p)->m_approval = v != 0; }};
		rows.items.push_back(option);
	}
#endif
	if (LocalPlayersOnly()) return;
#ifdef KIKI_IC_MODE
	if (offline) {
		rows.Header("Ic.Online", "Kiki IC");
		rows.Text("Ic.Description", "Create a profile at ic.kiki-pinball.com, then connect it to this PC.");
		rows.Action("Ic.UseOnline", "Enable Kiki IC", "Allow online login and syncing. Local records stay private.", [](void* p) {
			static_cast<SettingsUI*>(p)->SetMode(true);
		});
		rows.Text("Ic.PairStatus", m_pairStatus);
		return;
	}
#endif
	const bool busy = m_queuedPairAction || (m_pairWorker.joinable() && m_pairAction != KIKI_IC_CHECK);
	if (pairing) {
		const bool pending = m_pairState == KIKI_IC_PENDING;
		const bool code = !pending && m_code.size() == 4 && m_code.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == std::string::npos;
		rows.Header("Ic.Step", pending ? "Code used    /    Review this profile" : "Pairing code");
		if (code) {
			// Largest heading exposed by VPX's Markdown renderer. Only the
			// validated code is formatted. Names are always plain text.
			std::string title = "#";
			for (char c : m_code) { title += title.size() == 1 ? " " : "    "; title += c; }
			rows.Text("Ic.Code", title, PAGEDUI_ITEM_MARKDOWN);
		}
		if (pending) rows.Text("Ic.Request", m_pairPerson);
		if (!m_failedChecks && !busy && m_seconds && (code || !m_pairPerson.empty())) {
			const auto sec = m_seconds % 60;
			rows.Text("Ic.Time", (m_seconds <= 30 ? "Expiring soon   " : "Time left   ") +
				std::to_string(m_seconds / 60) + (sec < 10 ? ":0" : ":") + std::to_string(sec));
		}
		if (busy || m_failedChecks || (!code && m_pairPerson.empty())) rows.Text("Ic.PairStatus", m_pairStatus);
		if (!pending) {
			rows.Text("Ic.Attempts", "The website shows your remaining attempts.");
			rows.Header("Ic.Instructions", "On the website");
			rows.Text("Ic.Website", "At ic.kiki-pinball.com, open Account, choose Connect cabinet and enter the code.");
		} else {
			rows.Header("Ic.Decision", "Connect this profile to this PC?");
			rows.Action("Ic.Pair", "Accept", "Only accept a profile you recognize. This does not log anyone in.", Pair);
		}
		rows.Action("Ic.Cancel", pending ? "Decline" : "Cancel pairing", "End this request without connecting.", CancelPair);
		return;
	}
	if (m_confirmRemove) {
		rows.Action("Ic.Keep", "Keep connection", "Cancel removal.", KeepConnection);
		rows.Action("Ic.Disconnect", "Disconnect", "Only remove the displayed link.", RemoveConnection);
		return;
	}
	rows.Action("Ic.Pair", m_connectedId.empty() ? "Connect cabinet" : "Re-pair cabinet", "Get a four-character code for this PC.", Pair);
#ifdef KIKI_IC_CONNECT
	if (!m_extended) rows.Action("Ic.Approval", "Connect with approval", "Review the player before connecting.", WithApproval);
	if (!m_connectedId.empty()) rows.Action("Ic.Remove", "Remove connection", "Disconnect this cabinet only.", RemoveConnection);
#endif
}

void SettingsUI::PlayerItems(Section section, std::vector<PagedUIItemDef>& items)
{
	auto& text = m_pageText[static_cast<size_t>(section)];
	text.clear();
	Rows rows { *this, items, text };
	auto info = [&](const char* id, const char* label) { rows.Text(id, label); };
	auto action = [&](const char* id, const char* label, const char* tip, void (MSGPIAPI* run)(void*)) {
		rows.Action(id, label, tip, run);
	};
	if (section == Section::Highlights) { ResultItems(section, rows); return; }
	if (section == Section::Keys) { KeyItems(rows); return; }
	if (section == Section::Login) { LoginItems(rows); return; }
	if (section == Section::Account && m_pair) { AccountItems(rows); return; }
	if (section == Section::Players) {
		if (m_extended) ResultItems(section, rows);
		rows.Header("Ic.InGame", "In-game login");
		if (m_extended && m_roster.players.empty())
			info("Ic.Anonymous", "You can play without signing in.");
		const auto& saved = m_keys.Saved();
		const auto count = std::count_if(saved.begin(), saved.end(), [](const auto& k) { return k.Assigned(); });
		QuickKeyItems(rows);
		if (m_extended) rows.Link(Section::Keys, "Player keys",
			std::to_string(count) + " of 4 assigned. Choose a player, then a key.");
		if (LocalPlayersOnly())
			info("Players.LocalOnly", "This table supports local players and scores only. Scores stay on this PC.");
		else if (m_connectedId.empty())
			rows.Link(Section::Account, "Connect a profile", "Use a profile from ic.kiki-pinball.com.", "Players.Connect");
		rows.Link(Section::Login, "Login settings", Enabled("IcOnline") ?
			(LocalPlayersOnly() ? "Local players and login options." : "Local players, Kiki IC profiles and login options.") :
			"Enable player login here, then restart the table.");
		return;
	}
#ifdef KIKI_IC_MODE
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
		info("Local.Private", LocalPlayersOnly() ? "Local scores stay on this PC." :
			"Local scores and achievements stay here and cannot be uploaded.");
		if (OnlinePlayers()) action("Local.Mode", "Use local players only", "Pause Kiki IC communication and keep the pairing.",
			[](void* p) { static_cast<SettingsUI*>(p)->SetMode(false); });
		if (m_editing && !m_creatingForKeys) {
			EditorItems(rows);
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
				action("Local.Edit", "Edit player", "Change the name or initials without changing identity.", [](void* p) {
					auto& s = *static_cast<SettingsUI*>(p);
					if (const auto* item = s.m_locals.current()) {
						++s.m_playerDraft;
						s.m_editId = item->uuid; s.m_name = item->name; s.m_initials = item->initials;
						s.CloseKeyEditor(); s.m_choice.clear(); s.m_editing = true; s.Refresh();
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
			action("Local.Add", "Create player", "This player is local only.", [](void* p) {
				static_cast<SettingsUI*>(p)->CreatePlayer(false);
			});
		}
		info("Local.Status", m_localMessage.c_str());
	}
	if (m_extended && section == Section::Guests && OnlinePlayers() && !m_connectedId.empty()) {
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
}

} // namespace Kiki
