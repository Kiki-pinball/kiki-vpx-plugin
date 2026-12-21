#pragma once
#include "KikiRunDirectory.h"
#include <fstream>

namespace Kiki {
// The caller holds the original state's lease until the test session stops.
class PracticeState {
public:
	~PracticeState() { clear(); }
	const std::filesystem::path& path() const { return path_; }
	bool prepare(const std::filesystem::path& source, std::string* error)
	{
		namespace fs = std::filesystem;
		clear();
		std::error_code ec;
		path_ = CreateRunDirectory(source.parent_path() / ".kiki-practice", source.filename().string(), ec);
		if (!ec) {
			for (fs::recursive_directory_iterator it(source, ec), end; !ec && it != end; it.increment(ec)) {
				const auto relative = it->path().lexically_relative(source);
				const auto status = it->symlink_status(ec);
				if (ec) break;
				if (fs::is_symlink(status)) { ec = std::make_error_code(std::errc::operation_not_supported); break; }
				if (relative == fs::path("local_ic/achievement_history.conf") ||
					relative == fs::path("local_ic/high_scores.conf") || relative == fs::path("local_ic/events.jsonl")) continue;
				if (fs::is_directory(status)) fs::create_directories(path_ / relative, ec);
				else if (fs::is_regular_file(status)) fs::copy_file(it->path(), path_ / relative, ec);
				else { ec = std::make_error_code(std::errc::operation_not_supported); break; }
			}
		}
		if (!ec && !path_.empty()) return true;
		if (error) *error = "Could not prepare protected ROM state: " + ec.message();
		clear();return false;
	}
	void clear()
	{
		if (path_.empty()) return;
		std::error_code ec;
		// Only the uniquely reserved session directory is owned here. Crashes
		// may leave it behind, but no subsequent launch reuses it.
		std::filesystem::remove_all(path_, ec);
		path_.clear();
	}
private:
	std::filesystem::path path_;
};
}
