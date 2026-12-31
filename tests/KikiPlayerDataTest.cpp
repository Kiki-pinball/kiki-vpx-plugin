// license:GPLv3+
#include "KikiPlayerKeys.h"
#include "KikiPlayerResults.h"

#include <cstdio>
#include <random>
#include <stdexcept>

namespace {
void Check(bool ok, const char* description)
{
	if (!ok) throw std::runtime_error(description);
}

void TestKeys()
{
	namespace fs = std::filesystem;
	const auto directory = fs::temp_directory_path() / ("kiki-test-keys-" + std::to_string(std::random_device{}()));
	Check(fs::create_directory(directory), "Create isolated VPX preferences");
	struct Cleanup {
		fs::path path;
		~Cleanup() {
			std::error_code error;
			fs::remove(path / "kiki" / "player-keys.txt", error);
			fs::remove(path / "kiki" / "player-keys.ini", error);
			fs::remove(path / "kiki", error);
			fs::remove(path, error);
		}
	} cleanup {directory};
	Kiki::PlayerKeys keys;
	keys.Load(directory);
	for (int i = 0; i < 4; ++i)
		Check(keys.Save(i, {"player-" + std::to_string(i), i == 1, i + 4}).empty(), "Save each slot");
	Check(!keys.Save(4, {"x", true, 8}).empty() && !keys.Save(0, {"x", true, 7}).empty() &&
	      !keys.Save(0, {"bad\nid", false, 8}).empty(), "Reject a fifth slot, duplicate key or bad identifier");

	Kiki::PlayerKeys loaded;
	loaded.Load(directory);
	Check(loaded.Persistent() && loaded.Saved()[1].account && !loaded.Saved()[0].account,
	      "Keep local and Kiki IC profiles distinct after reloading");
	std::array<bool, 512> pressed {};
	for (int i = 0; i < 4; ++i) {
		Check(loaded.Saved()[i].uuid == "player-" + std::to_string(i), "Resolve by identity");
		Check(loaded.Pressed(pressed) == -1, "Arm on release");
		pressed[i + 4] = true;
		Check(loaded.Pressed(pressed) == i && loaded.Pressed(pressed) == -1, "Only one scan while held");
		pressed[i + 4] = false;
	}
	Check(loaded.Pressed(pressed) == -1, "All released");
	pressed[4] = pressed[5] = true;
	Check(loaded.Pressed(pressed) == 0 && loaded.Pressed(pressed) == -1, "Discard simultaneous extra requests");
	Check(loaded.Pressed({}) == -1 && loaded.Pressed(pressed) == -1, "No spurious login on return from a menu");
	Check(loaded.Save(0, {}).empty(), "Clear binding");
	keys.Load(directory);
	Check(!keys.Saved()[0].code && keys.Saved()[3].code == 7, "Clearing preserves the other slots");
#ifdef _WIN32
	Check(loaded.Save(0, {"owner",true,11,1,33}).empty(), "Save a chord and controller together");
	keys.Reload();
	Check(keys.Saved()[0].button == 33 && keys.Saved()[0].modifiers == 1, "Other host sees a new shortcut");
	pressed = {};
	keys.Pressed(pressed);
	pressed[11] = true;
	Check(keys.Pressed(pressed) == -1, "Modifier required");
	pressed[11] = false;
	keys.Pressed(pressed);
	pressed[224] = pressed[11] = true;
	Check(keys.Pressed(pressed) == 0, "Ctrl chord");
	pressed[224] = false;
	Check(keys.Pressed(pressed) == -1, "Releasing Ctrl cannot trigger a second login");
	pressed = {};
	keys.Pressed(pressed);
	std::array<uint32_t, 16> buttons{};
	buttons[1] = 1;
	Check(keys.Pressed(pressed, buttons) == 0 && keys.Pressed(pressed, buttons) == -1, "One scan per controller press");
	Check(loaded.Save(0, {"changed",true,8}).empty() && !keys.Save(0, {}).empty() &&
	      keys.Saved()[0].uuid == "changed", "Stale editors cannot clear another host's change");
	fs::remove(keys.Ini());
#endif
	const auto file = directory / "kiki" / "player-keys.txt";
	std::ofstream(file, std::ios::binary) << "KikiPlayerKeys1\n1 6 local sam\n2 6 ic alex\n";
	keys.Load(directory);
	Check(!keys.Saved()[0].code && !keys.Saved()[1].code, "Reject ambiguous saved shortcuts as a whole");
	std::ofstream(file, std::ios::binary) << "KikiPlayerKeys1\n1 7 local sam\n4 512 ic alex\n";
	keys.Load(directory);
	Check(!keys.Saved()[0].code && !keys.Saved()[3].code, "Reject out-of-range scancodes");
	keys.Load({});
	Check(!keys.Persistent() && keys.Save(0, {"local",false,4}).empty(), "No preference directory means session only");
}

void TestReports()
{
	using namespace Kiki::PlayerResults;
	Record alex {"one", "Alex"}, sam {"two", "Sam", true};
	Read(alex, "DEMO_PREMIUM",
		"DEMO_PRE\tscore\t1200\nDEMO_PRE\tscore\t700\nDEMO_PRE\taward\tOPEN_RAMP\n"
		"DEMO_PRE\taward\tOPEN_RAMP\nDEMO_PRE\taward\tEXTRA_BALL\n"
		"DEMO_PRO\tscore\t20000\nDEMO_LE\taward\tWRONG_MODEL\nOTHER\taward\tWRONG_GAME\n"
		"DEMO_PREMIUM\tfinal\t3000\ttable\t4\t3\t100\nDEMO_PRE\treported\t9900\ttable\t2\t2\t110\n"
		"DEMO_PRE\taborted\t77777\ttable\t3\t1\t115\nDEMO_PRE\tfinal\t55555\ttable\t5\t3\t999\n"
		"DEMO_PRE\tscore\t10000x\nDEMO_PRE\tscore\t-10\nDEMO_PRE\tscore\t12345\textra\n"
		"DEMO_PRE\tscore\t18446744073709551616\nDEMO_PRE\taward\tBAD\tfield\n");
	Check(alex.Score() == 1200 && alex.lastReport == 115 && alex.awards.size() == 2,
	      "Use the correct model, bests, valid reports and distinct unlocks");
	Read(sam, "DEMO_PRE", "DEMO_PRE\tfinal\t1200\ttable\t2\t3\t105\nDEMO_PRE\taborted\t2200\ttable\t2\t3\t107\n");
	auto summary = Summarize({sam, alex});
	Check(summary.player == "Alex" && summary.awards.front() == "Extra Ball" && summary.hasFinish &&
	      summary.scores[1].starts_with("1.") && summary.best.find("Rank 1 of 2") != std::string::npos,
	      "Rank score ties together without overriding the last reported player");
	sam.lastReport = 115;
	summary = Summarize({alex, sam});
	Check(summary.tied && summary.player.empty() && summary.awards.empty(), "Do not guess a player on timestamp ties");
	sam.lastReport = 116;
	summary = Summarize({alex, sam});
	Check(summary.account && summary.awards.empty() && summary.count.find("Kiki IC") != std::string::npos,
	      "Do not attribute local achievements to an online profile");
	sam.unavailable = true;
	summary = Summarize({alex, sam});
	Check(summary.incomplete && summary.player.empty() && summary.scores.size() == 1, "Handle a missing report safely");
	Check(GameTitle("NIGHT_SHIFT_PRE") == "Night Shift  /  Premium" &&
	      FormatScore(18446744073709551615ULL) == "18,446,744,073,709,551,615", "Game edition and full score");
}
}

int main()
{
	TestKeys();
	TestReports();
	std::puts("PASS: four saved player keys, reload, input edges and model-specific highlights");
}
