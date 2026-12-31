// license:GPLv3+
#pragma once

#include "plugins/PagedUIPlugin.h"
#include <kiki_host_catalog.h>
#include "KikiPlayerKeys.h"
#include "KikiPlayerResults.h"

#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <string_view>
#include <vector>

namespace Kiki {

// Settings remain host-stored under their existing Plugin.Kiki keys. This
// optional presentation layer only changes the rows the host displays.
class SettingsUI {
public:
	void Load(const MsgPluginAPI* api, unsigned int endpoint);
	using IcAction = std::string (*)();
	using PairAction = decltype(&kiki_host_ic_pair);
	using ScanAction = std::string (*)(const char*);
	void SetIcActions(IcAction login, PairAction pair, IcAction linked = nullptr,
	                  IcAction stateDirectory = nullptr, ScanAction scan = nullptr,
	                  ScanAction accountScan = nullptr);
	void SetPlayerTable(std::string game, bool localOnly);
	bool LocalPlayersOnly() const { return m_localOnly.load(); }
	void SetPlayerKeys(const std::filesystem::path& preferences, PlayerKeyboard keyboard);
	void PlayerFrame(bool playing);
	static PlayerKeyboard HostKeyboard();
	void InvitePlayers();
	void Unload();
	void PairedLoginKey(bool pressed);
	void Register(const std::vector<MsgSettingDef*>& settings, MsgSettingDef* diagnostic = nullptr);
	void SetProjectionAvailable(bool available);
	void SetSecondScreenAvailable(bool available);
	void SetFastFlippersAvailable(bool available);
	void ResetTable();

private:
	enum class Section { Main, Players, Highlights, Keys, Login, Local, Account, Guests, Game, Displays, Projection,
	                     SecondScreen, Topper, Diagnostics, Advanced, Files, Count };
	struct Page { PagedUIPageInfo info; const char* id; Section parent; };
	static const Page pages[];
	struct Entry { SettingsUI* owner; MsgSettingDef* setting; Section section; };
	const MsgPluginAPI* m_msg = nullptr;
	PagedUIPluginAPI* m_ui = nullptr;
	unsigned int m_endpoint = 0;
	std::vector<Entry> m_entries;
	std::atomic<bool> m_projectionAvailable { false };
	std::atomic<bool> m_secondScreenAvailable { false };
	std::atomic<bool> m_fastFlippersAvailable { false };
	IcAction m_login = nullptr, m_linked = nullptr;
	PairAction m_pair = nullptr;
	std::string m_loginStatus, m_pairStatus, m_ticket, m_connectedId, m_connectedName, m_ownerName;
	std::string m_code, m_pairPerson;
	uint32_t m_seconds = 0;
	bool m_approval = true;
	bool m_confirmRemove = false;
	uint32_t m_pairState = 0, m_pairAction = 0, m_queuedPairAction = 0;
	unsigned int m_failedChecks = 0;
	bool m_checkScheduled = false;
	bool m_loginHeld = false;
	kiki_host_ic_pair_state m_pairResult{};
	void RequestPair(uint32_t, std::string argument = {});
	IcAction m_stateDirectory = nullptr;
	ScanAction m_scan = nullptr, m_accountScan = nullptr;
	struct Player { std::string uuid, name, initials, label; bool account = false; };
	struct Picker {
		std::vector<Player> players;
		std::vector<const char*> labels;
		int index = 0;
		const Player* current() const;
		void load(const char* rows, const std::string& selected, bool guest);
	};
	Picker m_locals, m_guests;
	std::string m_default, m_ownerLabel, m_localLabel, m_name, m_initials, m_editId;
	std::string m_localMessage, m_guestMessage, m_inviteCode, m_choice;
	bool m_extended = false, m_online = false, m_editing = false;
	bool m_inviteScheduled = false;
	// The table is set by the controller. UI edits read an independent
	// snapshot, and keyboard actions also work before the sheet opens.
	std::mutex m_tableMutex;
	std::string m_activeGame, m_gameId;
	std::atomic<bool> m_localOnly{false};
	bool OnlinePlayers() const { return m_online && !LocalPlayersOnly(); }
	PlayerResults::Summary m_summary;
	std::thread m_reportWorker;
	PlayerResults::Summary m_nextSummary;
	bool m_reloadReports = false, m_sheetOpen = false;
	void ReadResults();
	static void MSGPIAPI ReportsReady(void*);
	static void MSGPIAPI BeginEdit(void*);
	static void MSGPIAPI EndEdit(void*, int);
	// VPX copies item text after GetItems returns. Own generated labels for
	// each page until that page is enumerated again.
	std::array<std::deque<std::string>, static_cast<size_t>(Section::Count)> m_pageText;
	struct Rows {
		SettingsUI& ui;
		std::vector<PagedUIItemDef>& items;
		std::deque<std::string>& labels;
		const char* Hold(std::string text);
		const char* DraftId(const char* field);
		void Text(const char* id, std::string text, PagedUIItemType type = PAGEDUI_ITEM_INFO);
		void Header(const char* id, std::string text);
		void Action(const char* id, std::string label, std::string tip, void (MSGPIAPI* run)(void*));
		void Link(Section section, std::string label = {}, std::string tip = {}, const char* id = nullptr);
	};
	void ResultItems(Section, Rows&);
	void LoginItems(Rows&);
	void AccountItems(Rows&);
	void EditorItems(Rows&);
	void KeyItems(Rows&);
	PlayerKeys m_keys;
	PlayerKeyboard m_keyboard;
	Picker m_roster;
	int m_keySlot = -1;
	unsigned int m_playerDraft = 0;
	bool m_creatingForKeys = false, m_capturing = false, m_released = false;
	std::string m_quickOwner;
	unsigned m_captureButton = 0, m_keyModifiers = 0;
	bool m_keysFocused = false;
	void QuickKeyItems(Rows&);
	void StartCapture();
	std::string ShortcutLabel(const PlayerKey&) const;
	std::chrono::steady_clock::time_point m_captureUntil {};
	std::string m_keyText, m_keyMessage;
	void ChooseSlot(int index);
	void BuildRoster();
	void CloseKeyEditor();
	void CreatePlayer(bool forKeys);
	void SaveKey(bool clear);
	void LoginKey(const PlayerKey& key);
	void ReadMode();
	void SetMode(bool);
	void LocalCommand(uint32_t, const std::string& argument = {});
	void PlayerItems(Section, std::vector<PagedUIItemDef>&);
	void ToolReady();
	static void MSGPIAPI RefreshPlayers(void*);
	static void MSGPIAPI CheckInvite(void*);
	static int MSGPIAPI GetPlayer(void*);
	static void MSGPIAPI SetPlayer(void*, int);
	static int MSGPIAPI GetGuest(void*);
	static void MSGPIAPI SetGuest(void*, int);
	static const char* MSGPIAPI GetName(void*);
	static void MSGPIAPI SetName(void*, const char*);
	static const char* MSGPIAPI GetInitials(void*);
	static void MSGPIAPI SetInitials(void*, const char*);
	static void MSGPIAPI CheckPair(void*);
	static void MSGPIAPI CancelPair(void*);
	static void MSGPIAPI WithApproval(void*);
	static void MSGPIAPI RemoveConnection(void*);
	static void MSGPIAPI KeepConnection(void*);
	static void MSGPIAPI LinkedLogin(void*);
	std::thread m_pairWorker;
	static void MSGPIAPI Login(void*);
	static void MSGPIAPI Pair(void*);
	static void MSGPIAPI PairReady(void*);

	static Section SectionFor(std::string_view id);
	bool Enabled(std::string_view id) const;
	bool HasText(std::string_view id) const;
	bool SectionAvailable(Section section) const;
	bool Visible(const Entry& entry) const;
	void Refresh();
	std::vector<PagedUIItemDef> Items(const char* page);
	static unsigned int MSGPIAPI PageCount(void*);
	static void MSGPIAPI PageInfo(void*, unsigned int, PagedUIPageInfo*);
	static unsigned int MSGPIAPI ItemCount(void*, const char*);
	static void MSGPIAPI GetItems(void*, const char*, PagedUIItemDef*);
	static int MSGPIAPI GetInt(void*);
	static void MSGPIAPI SetInt(void*, int);
	static const char* MSGPIAPI GetString(void*);
	static void MSGPIAPI SetString(void*, const char*);
};

} // namespace Kiki
