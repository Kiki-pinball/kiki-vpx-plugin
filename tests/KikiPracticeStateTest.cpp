#include "KikiPracticeState.h"
#include <cassert>
#include <fstream>

int main()
{
	namespace fs = std::filesystem;
	std::error_code ec;
	const auto root = Kiki::CreateRunDirectory(fs::temp_directory_path(), "practice-state-test", ec);
	assert(!ec);
	const auto source = root / "original";
	fs::create_directories(source / "data/nv");fs::create_directories(source / "local_ic");
	std::ofstream(source / "data/nv/score") << "real score";
	std::ofstream(source / "local_ic/high_scores.conf") << "shared-scores";
	std::ofstream(source / "local_ic/achievement_history.conf") << "shared-achievements";
	std::ofstream(source / "local_ic/player_store.conf") << "shared-read-only-identities";
	Kiki::PracticeState practice;std::string error;
	assert(practice.prepare(source, &error));
	const auto copy = practice.path();
	assert(copy != source && fs::exists(copy / "data/nv/score"));
	assert(!fs::exists(copy / "local_ic/high_scores.conf"));
	assert(!fs::exists(copy / "local_ic/achievement_history.conf"));
	assert(fs::exists(copy / "local_ic/player_store.conf"));
	std::ofstream(copy / "data/nv/score") << "test score";
	std::string original;std::ifstream(source / "data/nv/score") >> original;
	assert(original == "real");
	practice.clear();assert(!fs::exists(copy) && fs::exists(source / "data/nv/score"));
	assert(!practice.prepare(root / "missing", &error));
	assert(fs::exists(source / "data/nv/score"));
	fs::remove_all(root);
}
