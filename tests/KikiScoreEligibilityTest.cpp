#include "KikiScoreEligibility.h"
#include <cassert>
int main()
{
	using Kiki::ScoreEligibleArguments;
	assert(ScoreEligibleArguments({L"vpx.exe", L"-play", L"C:\\tables\\My table.vpx"}));
	assert(ScoreEligibleArguments({L"vpx.exe", L"-PLAY", L"GAME.VPX"}));
	assert(ScoreEligibleArguments({L"vpx.exe", L"/play", L"game.vpx"}));
	assert(ScoreEligibleArguments({L"vpx.exe", L"game.vpx"}));
	assert(ScoreEligibleArguments({L"vpx.exe"}));
	assert(ScoreEligibleArguments({}));
	assert(ScoreEligibleArguments({L"vpx.exe", L"-frontend", L"-player", L"game.vpx"}));
	assert(ScoreEligibleArguments({L"vpx.exe", L"-play"}));
	assert(ScoreEligibleArguments({L"vpx.exe", L"-play", L"game"}));
	assert(ScoreEligibleArguments({L"vpx.exe", LR"(C:\tables\-edit\game.vpx)", L"/edit/game.vpx"}));
	assert(ScoreEligibleArguments({L"vpx.exe", L"", L"-editor", L"-edit.vpx"}));
	for (auto editor : {L"-edit", L"/EDIT", L"-WinEdit", L"/winedit", L"-LiveEdit", L"/liveedit", L"-PovEdit", L"/povedit"}) {
		assert(!ScoreEligibleArguments({L"vpx.exe", editor, L"game.vpx"}));
		assert(!ScoreEligibleArguments({L"vpx.exe", L"-play", L"game.vpx", editor}));
		assert(!ScoreEligibleArguments({L"vpx.exe", editor, L"-play", L"game.vpx"}));
	}
}
