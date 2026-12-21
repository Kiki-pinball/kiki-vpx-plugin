// license:GPLv3+
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Kiki {

/* Minimal JSON document model for plugin-read sidecar files. A strict subset
 * parser with one error line keeps format validation local without adding a
 * third-party parser to the per-platform dependency staging scripts. */
struct JsonValue {
	enum class Kind { Null, Boolean, Number, String, Array, Object };
	Kind kind = Kind::Null;
	bool boolean = false;
	double number = 0.0;
	std::string text;
	std::vector<JsonValue> items;
	/* Object members in document order; duplicate keys keep both entries and
	 * Find returns the first, matching common parser behavior. */
	std::vector<std::pair<std::string, JsonValue>> members;

	/* Object member lookup; nullptr when absent or this is not an object. */
	const JsonValue* Find(std::string_view key) const;
};

/* Parses one complete JSON document (trailing whitespace allowed, trailing
 * content rejected). On failure returns false and describes the problem and
 * its byte offset in *error. */
bool ParseJson(std::string_view text, JsonValue* out, std::string* error);

} // namespace Kiki
