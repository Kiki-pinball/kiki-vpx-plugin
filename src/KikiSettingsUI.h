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
	void SetIcActions(IcAction login, PairAction pair, IcAction linked = nullptr);
	void Unload();
	void PairedLoginKey(bool pressed);
	void Register(const std::vector<MsgSettingDef*>& settings, MsgSettingDef* diagnostic = nullptr);
	void SetProjectionAvailable(bool available);
	void SetSecondScreenAvailable(bool available);
	void SetFastFlippersAvailable(bool available);
	void ResetTable();

private:
	enum class Section { Game, Projection, SecondScreen, Topper, Files, Diagnostics, Count };
	struct Entry { SettingsUI* owner; MsgSettingDef* setting; Section section; };
	struct SectionAction { SettingsUI* owner; Section section; };
	const MsgPluginAPI* m_msg = nullptr;
	PagedUIPluginAPI* m_ui = nullptr;
	unsigned int m_endpoint = 0;
	std::vector<Entry> m_entries;
	std::array<bool, static_cast<size_t>(Section::Count)> m_expanded { true, true, true, false, false, false };
	std::array<SectionAction, static_cast<size_t>(Section::Count)> m_actions {};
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
	void RequestPair(uint32_t);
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
	std::vector<PagedUIItemDef> Items();
	static unsigned int MSGPIAPI PageCount(void*);
	static void MSGPIAPI PageInfo(void*, unsigned int, PagedUIPageInfo*);
	static unsigned int MSGPIAPI ItemCount(void*, const char*);
	static void MSGPIAPI GetItems(void*, const char*, PagedUIItemDef*);
	static void MSGPIAPI ToggleSection(void*);
	static int MSGPIAPI GetInt(void*);
	static void MSGPIAPI SetInt(void*, int);
	static const char* MSGPIAPI GetString(void*);
	static void MSGPIAPI SetString(void*, const char*);
};

} // namespace Kiki
