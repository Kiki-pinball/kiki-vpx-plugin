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
};

class PlayerKeys {
public:
	static constexpr size_t Count = 4;
	using Bindings = std::array<PlayerKey, Count>;
	const Bindings& Saved() const { return m_saved; }
	bool Persistent() const { return !m_path.empty(); }

	// VPX SaveSetting uses a table override while playing. These shortcuts
	// follow the PC across tables. Only store the source, ID and scancode.
	void Load(const std::filesystem::path& preferences)
	{
		m_saved = {};
		m_path.clear();
		Disarm();
		if (!preferences.is_absolute()) return;
		m_path = preferences / "kiki" / "player-keys.txt";
		std::ifstream file(m_path, std::ios::binary);
		std::string line;
		if (!std::getline(file, line) || line != "KikiPlayerKeys1") return;
		Bindings read {};
		while (std::getline(file, line)) {
			std::istringstream fields(line);
			size_t slot;
			int code;
			std::string kind, id, extra;
			if (!(fields >> slot >> code >> kind >> id) || fields >> extra || !slot || slot > Count ||
			    code <= 0 || code >= 512 || !Identifier(id) || (kind != "ic" && kind != "local") ||
			    read[slot-1].code || Conflict(read, slot-1, code)) return;
			read[slot-1] = {id, kind == "ic", code};
		}
		if (file.eof() && !file.bad()) m_saved = std::move(read);
	}
	std::string Save(size_t index, const PlayerKey& key)
	{
		if (index >= Count || (key.code && (!Identifier(key.uuid) || key.code < 0 || key.code >= 512)))
			return "Choose a valid player and key.";
		if (key.code && Conflict(m_saved, index, key.code))
			return "That key belongs to another slot. Choose a different key.";
		auto next = m_saved;
		next[index] = key.code ? key : PlayerKey{};
		if (Persistent() && !Write(next)) return "Could not save player keys in VPX preferences.";
		m_saved = std::move(next);
		Disarm();
		return {};
	}

	void Disarm() { m_ready = false; m_down.fill(false); }
	// Wait for all assigned keys to be released after focus/menu changes.
	// Only observe the four bound inputs during play. One scan per press.
	int Pressed(std::span<const bool> keys)
	{
		if (keys.empty()) { Disarm(); return -1; }
		int pressed = -1;
		bool any = false;
		for (size_t i = 0; i < Count; ++i) {
			const auto code = static_cast<size_t>(m_saved[i].code);
			const bool down = code && code < keys.size() && keys[code];
			if (m_ready && down && !m_down[i] && pressed < 0) pressed = static_cast<int>(i);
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
	static bool Conflict(const Bindings& keys, size_t index, int code)
	{
		for (size_t i = 0; i < Count; ++i)
			if (i != index && keys[i].code == code) return true;
		return false;
	}
	bool Write(const Bindings& next) const
	{
		std::error_code error;
		std::filesystem::create_directories(m_path.parent_path(), error);
		if (error) return false;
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
	}
	std::filesystem::path m_path;
	Bindings m_saved {};
	std::array<bool, Count> m_down {};
	bool m_ready = false;
};

} // namespace Kiki
