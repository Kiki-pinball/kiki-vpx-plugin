// license:GPLv3+
#pragma once

#include "plugins/PagedUIPlugin.h"
#include <kiki_host_catalog.h>

#include <array>
#include <atomic>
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
	                  IcAction stateDirectory = nullptr, ScanAction scan = nullptr);
	void InvitePlayers();
	void Unload();
	void PairedLoginKey(bool pressed);
	void Register(const std::vector<MsgSettingDef*>& settings, MsgSettingDef* diagnostic = nullptr);
	void SetProjectionAvailable(bool available);
	void SetSecondScreenAvailable(bool available);
	void SetFastFlippersAvailable(bool available);
	void ResetTable();

private:
	enum class Section { Main, Players, Local, Account, Guests, Game, Displays, Projection,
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
	std::string m_loginStatus, m_pairStatus, m_ticket, m_connectedId, m_connectedName;
	bool m_confirmRemove = false;
	uint32_t m_pairState = 0, m_pairAction = 0, m_queuedPairAction = 0;
	unsigned int m_failedChecks = 0;
	bool m_checkScheduled = false;
	bool m_loginHeld = false;
	kiki_host_ic_pair_state m_pairResult{};
	void RequestPair(uint32_t, std::string argument = {});
	IcAction m_stateDirectory = nullptr;
	ScanAction m_scan = nullptr;
	struct Player { std::string uuid, name, initials, label; };
	struct Picker {
		std::vector<Player> players;
		std::vector<const char*> labels;
		int index = 0;
		const Player* current() const;
		void load(const char* rows, const std::string& selected, bool guest);
	};
	Picker m_locals, m_guests;
	std::string m_default, m_ownerLabel, m_localLabel, m_name, m_initials, m_editId;
	std::string m_localMessage, m_guestMessage, m_inviteCode, m_choice, m_lastResult;
	bool m_extended = false, m_online = false, m_editing = false;
	bool m_inviteScheduled = false;
	std::string m_reportTarget;
	std::vector<std::string> m_reports;
	size_t m_reportStart = 0;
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
