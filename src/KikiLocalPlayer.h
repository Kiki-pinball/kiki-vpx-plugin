// license:GPLv3+
#pragma once
#include "KikiJson.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <set>

namespace Kiki::LocalPlayer {

inline bool ValidUuid(std::string_view value)
{
	if (value.size() != 36 || value == "00000000-0000-0000-0000-000000000000") return false;
	for (size_t i = 0; i < value.size(); ++i) {
		if (i == 8 || i == 13 || i == 18 || i == 23) {
			if (value[i] != '-') return false;
		} else if (std::string_view("0123456789abcdefABCDEF").find(value[i]) == std::string_view::npos)
			return false;
	}
	return true;
}

inline std::string ActiveCode(std::string_view document)
{
	JsonValue root;
	std::string error;
	if (!ParseJson(document, &root, &error)) return {};
	const auto text = [](const JsonValue& object, const char* key) {
		const auto* field = object.Find(key);
		return field && field->kind == JsonValue::Kind::String ? field->text : std::string{};
	};
	const auto* schema = root.Find("schema");
	const auto* roster = root.Find("players");
	const auto active = text(root, "active_player_id");
	if (!schema || schema->kind != JsonValue::Kind::Number || schema->number != 1 ||
	    active.empty() || !roster || roster->kind != JsonValue::Kind::Array) return {};
	std::set<std::string> ids, uuids;
	std::string code;
	for (const auto& player : roster->items) {
		const auto id = text(player, "id"), uuid = text(player, "user_uuid");
		if (id.empty() || !ids.insert(id).second || (!uuid.empty() && !uuids.insert(uuid).second)) return {};
		if (id != active) continue;
		if (!ValidUuid(uuid)) return {};
		code = text(player, "code");
	}
	// A nine-digit token asks the runtime to resolve the active identity again
	// at scan time, including changes made by Gadget after the game started.
	return code.size() == 9 && code.find_first_not_of("0123456789") == std::string::npos ? code : "";
}

inline std::string Read(const std::filesystem::path& path, size_t limit)
{
	std::error_code ec;
	if (!std::filesystem::is_regular_file(path, ec)) return {};
	const auto size = std::filesystem::file_size(path, ec);
	if (ec || size > limit) return {};
	std::ifstream in(path, std::ios::binary);
	std::string value(size, '\0');
	if (!in.read(value.data(), size) || in.peek() != EOF || in.bad()) return {};
	return value;
}

inline std::string Trim(std::string value)
{
	const auto first = value.find_first_not_of(" \t\r\n");
	return first == std::string::npos ? "" : value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

inline std::string LoginPayload(const std::filesystem::path& state, const std::string& configured)
{
	namespace fs = std::filesystem;
	if (state.empty()) return {};
	const auto dir = state / "local_ic";
	const auto pointer = dir / "player_store.conf";
	std::error_code ec;
	if (fs::exists(pointer, ec)) {
		const auto path = Trim(Read(pointer, 32768));
		if (path.empty() || path.find('\0') != std::string::npos) return {};
		return ActiveCode(Read(dir / fs::path(std::u8string(path.begin(), path.end())), 2 * 1024 * 1024));
	}
	if (ec) return {};
	// Standalone installations may use a VPX setting or a local game profile.
	if (!configured.empty()) return ValidUuid(configured) ? configured : "";
	std::istringstream profile(Read(dir / "player_profile.conf", 32768));
	std::string line, uuid;
	while (std::getline(profile, line)) {
		line = Trim(line);
		if (line.starts_with("player1_uuid=")) uuid = Trim(line.substr(13));
	}
	return ValidUuid(uuid) ? uuid : "";
}
} // namespace Kiki::LocalPlayer
