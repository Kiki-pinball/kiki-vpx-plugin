// license:GPLv3+
#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Kiki {

// SDL belongs to the player. Use its existing focused-window input state;
// never start an input service, install a hook or consume events from VPX.
struct PlayerKeyboard {
	const bool* (*state)(int*) = nullptr;
	const char* (*name)(int) = nullptr;
	int (*lookup)(const char*) = nullptr;
	void* (*focus)() = nullptr;
	bool (*typing)(void*) = nullptr;

	explicit operator bool() const { return state && name && lookup && focus && typing; }

	std::span<const bool> Keys() const
	{
		auto* window = *this ? focus() : nullptr;
		if (!window || typing(window)) return {};
		int count = 0;
		const auto* keys = state(&count);
		if (!keys || count <= 0) return {};
		return { keys, static_cast<size_t>(count) };
	}
	std::string Name(int code) const
	{
		const char* text = code && name ? name(code) : nullptr;
		// Some SDL scancodes share a name (both Return keys, for example).
		// Use the numeric form whenever typing the name would change the key.
		return text && *text && lookup && lookup(text) == code ? text : "Scan " + std::to_string(code);
	}
	int Code(const std::string& text) const
	{
		if (!*this || text.empty()) return 0;
		int code = 0;
		if (text.starts_with("Scan ")) {
			const auto end = text.data() + text.size();
			const auto result = std::from_chars(text.data() + 5, end, code);
			if (result.ec != std::errc{} || result.ptr != end) return 0;
		} else code = lookup(text.c_str());
		int count = 0;
		state(&count);
		return code > 0 && code < count ? code : 0;
	}
};

struct PlayerKey {
	std::string uuid;
	bool account = false;
	int code = 0;
	unsigned modifiers = 0, button = 0; // Ctrl/Alt/Shift/Win mask, WinMM device * 32 + button (1..32).
	bool followDefault = false;
	bool Assigned() const { return code || button; }
	bool operator==(const PlayerKey&) const = default;
};

inline unsigned KeyModifiers(std::span<const bool> keys, int code)
{
	// SDL's left/right modifier scancodes are Ctrl, Shift, Alt, GUI.
	constexpr unsigned bits[] = {1, 4, 2, 8};
	unsigned mask = 0;
	for (int i = 224; i <= 231 && size_t(i) < keys.size(); ++i)
		if (keys[i]) mask |= bits[i % 4];
	if (code >= 224 && code <= 231) mask &= ~bits[code % 4];
	return mask;
}

class PlayerKeys {
public:
	static constexpr size_t Count = 4;
	using Bindings = std::array<PlayerKey, Count>;
	const Bindings& Saved() const { return m_saved; }
	bool Persistent() const { return !m_path.empty(); }
	std::filesystem::path Ini() const { return Persistent() ? m_path.parent_path() / "player-keys.ini" : std::filesystem::path{}; }

	// VPX SaveSetting uses a table override while playing. These shortcuts
	// follow the PC across tables. Only store the source, ID and scancode.
	void Load(const std::filesystem::path& preferences)
	{
		m_saved = {};
		m_path.clear();
		Disarm();
		if (!preferences.is_absolute()) return;
		m_path = preferences / "kiki" / "player-keys.txt";
		Reload();
	}
	void Reload()
	{
		if (!Persistent()) return;
		auto next = Legacy();
#ifdef _WIN32
		const auto ini = Ini();
		for (size_t i = 0; i < Count; ++i) {
			wchar_t value[128]{};
			if (!GetPrivateProfileStringW(L"PlayerKeys", std::to_wstring(i+1).c_str(), L"", value, 128, ini.c_str())) continue;
			auto& key = next[i];
			key = {};
			if (!std::wcscmp(value, L"clear")) continue;
			std::wistringstream fields(value);
			std::wstring kind, id, extra;
			if (!(fields >> key.code >> key.modifiers >> key.button >> kind >> id) || fields >> extra ||
			    key.code < 0 || key.code >= 512 || key.modifiers > 15 || key.button > 512 || !key.Assigned() ||
			    (kind != L"ic" && kind != L"local" && !(i == 0 && kind == L"default" && id == L"-")) ||
			    id.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::wstring::npos ||
			    id.size() > 36) { key = {}; continue; }
			key.account = kind == L"ic";
			key.followDefault = kind == L"default";
			key.uuid.assign(id.begin(), id.end());
		}
#endif
		if (next != m_saved) { m_saved = std::move(next); Disarm(); }
	}
private:
	Bindings Legacy() const
	{
		std::ifstream file(m_path, std::ios::binary);
		std::string line;
		if (!std::getline(file, line) || line != "KikiPlayerKeys1") return {};
		Bindings read {};
		while (std::getline(file, line)) {
			std::istringstream fields(line);
			size_t slot;
			int code;
			std::string kind, id, extra;
			if (!(fields >> slot >> code >> kind >> id) || fields >> extra || !slot || slot > Count ||
			    code <= 0 || code >= 512 || !Identifier(id) || (kind != "ic" && kind != "local") ||
			    read[slot-1].code || Conflict(read, slot-1, {id, kind == "ic", code})) return {};
			read[slot-1] = {id, kind == "ic", code};
		}
		return file.eof() && !file.bad() ? read : Bindings{};
	}
public:
	std::string Save(size_t index, const PlayerKey& key)
	{
		if (index >= Count || (key.Assigned() && (!Identifier(key.uuid) || key.code < 0 || key.code >= 512 ||
		    key.modifiers > 15 || key.button > 512)))
			return "Choose a valid player and key.";
		const auto previous = m_saved[index];
		Reload();
		if (previous != m_saved[index]) return "This shortcut changed in another window. Check Player keys.";
		if (Conflict(m_saved, index, key))
			return "That key belongs to another slot. Choose a different key.";
		auto next = m_saved;
		next[index] = key.Assigned() ? key : PlayerKey{};
		if (Persistent() && !Write(next, index)) return "Could not save player keys in VPX preferences.";
		m_saved = std::move(next);
		Disarm();
		return {};
	}

	void Disarm() { m_ready = false; m_down.fill(false); }
	// Wait for all assigned keys to be released after focus/menu changes.
	// Only observe the four bound inputs during play. One scan per press.
	int Pressed(std::span<const bool> keys, const std::array<uint32_t, 16>& buttons = {})
	{
		if (keys.empty()) { Disarm(); return -1; }
		int pressed = -1;
		bool any = false;
		for (size_t i = 0; i < Count; ++i) {
			const auto code = static_cast<size_t>(m_saved[i].code);
			const unsigned button = m_saved[i].button;
			const bool buttonDown = button && (buttons[(button-1)/32] & (1u << ((button-1)%32)));
			const bool down = buttonDown || (code && code < keys.size() && keys[code]);
			// Releasing Ctrl while still holding the key is not another press.
			if (m_ready && down && !m_down[i] && pressed < 0 &&
			    (buttonDown || KeyModifiers(keys, int(code)) == m_saved[i].modifiers))
				pressed = static_cast<int>(i);
			m_down[i] = down;
			any |= down;
		}
		if (!any) m_ready = true;
		return pressed;
	}

private:
	static bool Identifier(const std::string& id)
	{
		return !id.empty() && id.size() <= 36 &&
			id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos;
	}
	static bool Conflict(const Bindings& keys, size_t index, const PlayerKey& key)
	{
		for (size_t i = 0; i < Count; ++i)
			if (i != index && ((key.code && keys[i].code == key.code && keys[i].modifiers == key.modifiers) ||
			    (key.button && keys[i].button == key.button))) return true;
		return false;
	}
	bool Write(const Bindings& next, size_t index) const
	{
		std::error_code error;
		std::filesystem::create_directories(m_path.parent_path(), error);
		if (error) return false;
#ifdef _WIN32
		const auto& k = next[index];
		const std::wstring value = !k.Assigned() ? L"clear" :
			std::to_wstring(k.code) + L" " + std::to_wstring(k.modifiers) + L" " +
			std::to_wstring(k.button) + (k.account ? L" ic " : L" local ") + std::wstring(k.uuid.begin(), k.uuid.end());
		return WritePrivateProfileStringW(L"PlayerKeys", std::to_wstring(index+1).c_str(), value.c_str(), Ini().c_str()) != 0;
#else
		(void)index;
		auto temp = m_path;
		temp += ".tmp";
		std::ofstream out(temp, std::ios::binary | std::ios::trunc);
		if (!out) return false;
		out << "KikiPlayerKeys1\n";
		for (size_t i = 0; i < Count; ++i) {
			const auto& k = next[i];
			if (k.code) out << i+1 << ' ' << k.code << (k.account ? " ic " : " local ") << k.uuid << '\n';
		}
		out.close();
		if (out) std::filesystem::rename(temp, m_path, error);
		if (out && !error) return true;
		std::filesystem::remove(temp, error);
		return false;
#endif
	}
	std::filesystem::path m_path;
	Bindings m_saved {};
	std::array<bool, Count> m_down {};
	bool m_ready = false;
};

} // namespace Kiki
