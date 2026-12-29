// license:GPLv3+
#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace Kiki::PlayerResults {

// A report belongs to one player and one model. Do not infer the last
// player from the default login, the order of the roster or the high score.
struct Record {
	std::string id, name;
	bool account = false;
	bool unavailable = false;
	std::optional<uint64_t> best, finish;
	uint64_t lastReport = 0;
	std::vector<std::string> awards;
	std::optional<uint64_t> Score() const { return best ? best : finish; }
};

inline std::string_view Model(std::string_view game)
{
	// Match the runtime's personal-best key. LE and Pro remain separate.
	if (game.ends_with("_PREMIUM")) game.remove_suffix(4);
	return game;
}

inline std::string DisplayName(std::string name)
{
	bool first = true;
	for (char& c : name) {
		if (c == '_') c = ' ';
		if (!first && c >= 'A' && c <= 'Z') c += 'a' - 'A';
		first = c == ' ';
	}
	return name;
}

inline std::string GameTitle(std::string_view game)
{
	std::string edition;
	for (const std::string_view suffix : {"_PRO", "_LE", "_PRE", "_PREMIUM"}) {
		if (!game.ends_with(suffix)) continue;
		game.remove_suffix(suffix.size());
		edition = suffix == "_PRO" ? "Pro" : suffix == "_LE" ? "LE" : "Premium";
		break;
	}
	auto title = DisplayName(std::string(game));
	if (!edition.empty()) title += "  /  " + edition;
	return title;
}

inline std::string FormatScore(uint64_t score)
{
	auto text = std::to_string(score);
	for (auto i = text.size(); i > 3; i -= 3) text.insert(i - 3, ",");
	return text;
}

inline bool Number(std::string_view value, uint64_t& n)
{
	const auto end = value.data() + value.size();
	const auto parsed = std::from_chars(value.data(), end, n);
	return parsed.ec == std::errc{} && parsed.ptr == end;
}

inline void Read(Record& player, std::string_view game, const char* rows, bool includeAwards = true)
{
	std::istringstream input(rows);
	std::string line;
	while (std::getline(input, line)) {
		std::istringstream row(line);
		std::string model, kind, value;
		if (!std::getline(row, model, '\t') || Model(model) != Model(game) ||
		    !std::getline(row, kind, '\t') || !std::getline(row, value, '\t') || value.empty()) continue;
		if (kind == "award") {
			if (!includeAwards) continue;
			// The local index appends unlocks in earned order, without dates.
			if (row.eof() && std::find(player.awards.begin(), player.awards.end(), value) == player.awards.end())
				player.awards.push_back(value);
			continue;
		}
		uint64_t score;
		if (!Number(value, score)) continue;
		if (kind == "score" && row.eof()) {
			if (!player.best || *player.best < score) player.best = score;
			continue;
		}
		if (kind != "reported" && kind != "final" && kind != "aborted") continue;
		std::string session, slot, ball, stamp;
		uint64_t t, b;
		if (!std::getline(row, session, '\t') || session.empty() || !std::getline(row, slot, '\t') ||
		    slot.size() != 1 || slot[0] < '1' || slot[0] > '4' || !std::getline(row, ball, '\t') ||
		    !Number(ball, b) || b > 999 || !std::getline(row, stamp) || !Number(stamp, t) || !t) continue;
		player.lastReport = std::max(t, player.lastReport);
		// The offline paired index has completed reports but no authoritative
		// best. Label this fallback separately, never promote it to a record.
		if (kind == "final" && (!player.finish || *player.finish < score)) player.finish = score;
	}
}

struct Summary {
	std::vector<std::string> scores;
	std::string player, latest, best, count, unranked;
	std::vector<std::string> awards;
	bool incomplete = false, tied = false, hasFinish = false, account = false;
};

inline Summary Summarize(std::vector<Record> records)
{
	Summary out;
	std::stable_sort(records.begin(), records.end(), [](const auto& a, const auto& b) {
		return a.Score() > b.Score();
	});
	const Record* last = nullptr;
	const auto total = std::count_if(records.begin(), records.end(), [](const auto& p) {
		return !p.unavailable && p.Score().has_value();
	});
	size_t rank = 0;
	std::optional<uint64_t> previous;
	for (const auto& p : records) {
		if (p.unavailable) { out.incomplete = true; continue; }
		const auto score = p.Score();
		if (score) {
			if (score != previous) rank = out.scores.size() + 1;
			previous = score;
			const std::string label = p.name + (p.account ? " (Kiki IC)" : " (Local)");
			out.scores.push_back(std::to_string(rank) + ".  " + label + "    " + FormatScore(*score) +
			                     (p.best ? "" : " *"));
			if (!p.best) out.hasFinish = true;
		} else if (total) {
			if (!out.unranked.empty()) out.unranked += ", ";
			out.unranked += p.name;
		}
		if (!p.lastReport) continue;
		if (!last || p.lastReport > last->lastReport) {
			last = &p;
			out.tied = false;
			out.best = !score ? "No best recorded here." :
				(p.best ? "Personal best   " : "Best saved finish   ") + FormatScore(*score) +
				"    /    Rank " + std::to_string(rank) + " of " + std::to_string(total) + " on this PC";
		} else if (p.lastReport == last->lastReport) out.tied = true;
	}
	if (!last || out.tied || out.incomplete) return out;
	out.player = last->name;
	out.account = last->account;
	const auto count = last->awards.size();
	if (count) {
		out.count = std::to_string(count) + (count == 1 ? " achievement recorded here" : " achievements recorded here");
		for (auto i = count; i && out.awards.size() < 3; --i)
			out.awards.push_back(DisplayName(last->awards[i - 1]));
		out.latest = "Latest unlock   " + out.awards.front();
	} else out.count = last->account ? "See your Kiki IC profile for achievements." : "No achievements recorded here yet.";
	return out;
}

} // namespace Kiki::PlayerResults
