#include "KikiScoreEligibility.h"
#include <cassert>
int main()
{
	using Kiki::ScoreEligibleArguments;
	assert(ScoreEligibleArguments({L"vpx.exe", L"-play", L"C:\\tables\\My table.vpx"}));
	assert(ScoreEligibleArguments({L"vpx.exe", L"-PLAY", L"GAME.VPX"}));
	assert(!ScoreEligibleArguments({L"vpx.exe", L"game.vpx"}));
	assert(!ScoreEligibleArguments({L"vpx.exe", L"-edit", L"game.vpx"}));
	assert(!ScoreEligibleArguments({L"vpx.exe", L"-play", L"game.vpx", L"-edit"}));
	assert(!ScoreEligibleArguments({L"vpx.exe", L"C:\\-play\\game.vpx"}));
	assert(!ScoreEligibleArguments({L"vpx.exe", L"-player", L"game.vpx"}));
	assert(!ScoreEligibleArguments({L"vpx.exe", L"-play"}));
	assert(!ScoreEligibleArguments({L"vpx.exe", L"-play", L"-edit"}));
}
