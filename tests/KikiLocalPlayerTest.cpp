// license:GPLv3+
#include "KikiLocalPlayer.h"
#include <iostream>
#include <random>
#include <stdexcept>

int main()
{
	namespace fs = std::filesystem;
	using Kiki::LocalPlayer::LoginPayload;
	const auto root = fs::temp_directory_path() / ("kiki-ic-test-" + std::to_string(std::random_device{}()));
	if (!fs::create_directory(root)) return 1;
	struct Cleanup {
		fs::path path;
		~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
	} cleanup{root};
	const auto dir = root / "local_ic";
	fs::create_directory(dir);
	const std::string uuid = "b4dde00b-ee99-470f-b19c-af18603737e3";
	const auto check = [&](const std::string& expected, const std::string& configured = "") {
		if (LoginPayload(root, configured) != expected) throw std::runtime_error("Unexpected IC player");
	};
	check("");
	check("", "invalid");
	check(uuid, uuid);
	std::ofstream(dir / "player_profile.conf") << "player1_uuid=" << uuid << "\r\n";
	check(uuid);
	std::ofstream(dir / "player_store.conf") << "../players.json\n";
	check("", uuid); // Never substitute the standalone player for an unavailable shared one.
	const auto write = [&](std::string id, std::string code, std::string secondId = "b") {
		std::ofstream(root / "players.json")
			<< R"({"schema":1,"active_player_id":")" << id << R"(","players":[)"
			<< R"({"id":"a","user_uuid":")" << uuid << R"(","code":"012345678"},)"
			<< R"({"id":")" << secondId << R"(","user_uuid":"87ade99d-6eea-4623-82a3-cca70404bfbe","code":")"
			<< code << R"("}]})";
	};
	write("a", "123456789");
	check("012345678");
	write("b", "123456789");
	check("123456789", uuid);
	write("b", "12345678x");
	check("");
	write("a", "123456789", "a");
	check("");
	write("missing", "123456789");
	check("");
	std::ofstream(root / "players.json") << "{";
	check("");
	std::cout << "PASS standalone and shared IC login, selection changes and invalid stores\n";
}
