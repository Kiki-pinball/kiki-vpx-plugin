// license:GPLv3+
//
// Recursive-descent parser for the JSON subset the plugin reads. Strictness
// notes: no comments, no trailing commas, numbers via strtod after shape
// validation, \u escapes decoded to UTF-8 (surrogate pairs included), and a
// nesting cap so a malformed file cannot exhaust the stack.

#include "KikiJson.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Kiki {

namespace {

constexpr int MAX_DEPTH = 32;

struct Cursor {
	std::string_view text;
	size_t at = 0;
	std::string* error;

	bool Fail(const std::string& message)
	{
		if (error && error->empty())
			*error = message + " at byte " + std::to_string(at);
		return false;
	}
	void SkipSpace()
	{
		while (at < text.size() &&
			(text[at] == ' ' || text[at] == '\t' || text[at] == '\n' || text[at] == '\r'))
			at++;
	}
	bool AtEnd() const { return at >= text.size(); }
	char Peek() const { return text[at]; }
};

bool ParseValue(Cursor& cursor, JsonValue* out, int depth);

void AppendUtf8(std::string& out, uint32_t codepoint)
{
	if (codepoint < 0x80) {
		out.push_back(static_cast<char>(codepoint));
	} else if (codepoint < 0x800) {
		out.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
		out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
	} else if (codepoint < 0x10000) {
		out.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
		out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
	} else {
		out.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
		out.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
	}
}

bool ParseHex4(Cursor& cursor, uint32_t* out)
{
	uint32_t value = 0;
	for (int i = 0; i < 4; ++i) {
		if (cursor.AtEnd())
			return cursor.Fail("truncated \\u escape");
		const char c = cursor.text[cursor.at++];
		value <<= 4;
		if (c >= '0' && c <= '9')
			value |= static_cast<uint32_t>(c - '0');
		else if (c >= 'a' && c <= 'f')
			value |= static_cast<uint32_t>(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			value |= static_cast<uint32_t>(c - 'A' + 10);
		else
			return cursor.Fail("invalid \\u escape digit");
	}
	*out = value;
	return true;
}

bool ParseString(Cursor& cursor, std::string* out)
{
	cursor.at++; // opening quote
	out->clear();
	while (true) {
		if (cursor.AtEnd())
			return cursor.Fail("unterminated string");
		const char c = cursor.text[cursor.at];
		if (c == '"') {
			cursor.at++;
			return true;
		}
		if (static_cast<unsigned char>(c) < 0x20)
			return cursor.Fail("unescaped control character in string");
		if (c != '\\') {
			out->push_back(c);
			cursor.at++;
			continue;
		}
		cursor.at++;
		if (cursor.AtEnd())
			return cursor.Fail("truncated escape");
		const char escape = cursor.text[cursor.at++];
		switch (escape) {
		case '"': out->push_back('"'); break;
		case '\\': out->push_back('\\'); break;
		case '/': out->push_back('/'); break;
		case 'b': out->push_back('\b'); break;
		case 'f': out->push_back('\f'); break;
		case 'n': out->push_back('\n'); break;
		case 'r': out->push_back('\r'); break;
		case 't': out->push_back('\t'); break;
		case 'u': {
			uint32_t codepoint = 0;
			if (!ParseHex4(cursor, &codepoint))
				return false;
			if (codepoint >= 0xD800 && codepoint <= 0xDBFF) {
				if (cursor.at + 1 >= cursor.text.size() || cursor.text[cursor.at] != '\\' ||
					cursor.text[cursor.at + 1] != 'u')
					return cursor.Fail("lone high surrogate");
				cursor.at += 2;
				uint32_t low = 0;
				if (!ParseHex4(cursor, &low))
					return false;
				if (low < 0xDC00 || low > 0xDFFF)
					return cursor.Fail("invalid low surrogate");
				codepoint = 0x10000 + ((codepoint - 0xD800) << 10) + (low - 0xDC00);
			} else if (codepoint >= 0xDC00 && codepoint <= 0xDFFF) {
				return cursor.Fail("lone low surrogate");
			}
			AppendUtf8(*out, codepoint);
			break;
		}
		default:
			return cursor.Fail("unknown escape");
		}
	}
}

bool ParseNumber(Cursor& cursor, JsonValue* out)
{
	const size_t start = cursor.at;
	if (!cursor.AtEnd() && cursor.Peek() == '-')
		cursor.at++;
	auto digits = [&]() {
		const size_t before = cursor.at;
		while (!cursor.AtEnd() && cursor.Peek() >= '0' && cursor.Peek() <= '9')
			cursor.at++;
		return cursor.at > before;
	};
	if (!digits())
		return cursor.Fail("malformed number");
	if (!cursor.AtEnd() && cursor.Peek() == '.') {
		cursor.at++;
		if (!digits())
			return cursor.Fail("malformed number fraction");
	}
	if (!cursor.AtEnd() && (cursor.Peek() == 'e' || cursor.Peek() == 'E')) {
		cursor.at++;
		if (!cursor.AtEnd() && (cursor.Peek() == '+' || cursor.Peek() == '-'))
			cursor.at++;
		if (!digits())
			return cursor.Fail("malformed number exponent");
	}
	const std::string token(cursor.text.substr(start, cursor.at - start));
	out->kind = JsonValue::Kind::Number;
	out->number = strtod(token.c_str(), nullptr);
	return true;
}

bool ParseLiteral(Cursor& cursor, const char* literal, JsonValue* out, JsonValue::Kind kind,
	bool boolean)
{
	const size_t length = strlen(literal);
	if (cursor.text.substr(cursor.at, length) != literal)
		return cursor.Fail("unrecognized token");
	cursor.at += length;
	out->kind = kind;
	out->boolean = boolean;
	return true;
}

bool ParseObject(Cursor& cursor, JsonValue* out, int depth)
{
	cursor.at++; // opening brace
	out->kind = JsonValue::Kind::Object;
	cursor.SkipSpace();
	if (!cursor.AtEnd() && cursor.Peek() == '}') {
		cursor.at++;
		return true;
	}
	while (true) {
		cursor.SkipSpace();
		if (cursor.AtEnd() || cursor.Peek() != '"')
			return cursor.Fail("expected object key");
		std::string key;
		if (!ParseString(cursor, &key))
			return false;
		cursor.SkipSpace();
		if (cursor.AtEnd() || cursor.Peek() != ':')
			return cursor.Fail("expected ':' after object key");
		cursor.at++;
		JsonValue value;
		if (!ParseValue(cursor, &value, depth))
			return false;
		out->members.emplace_back(std::move(key), std::move(value));
		cursor.SkipSpace();
		if (cursor.AtEnd())
			return cursor.Fail("unterminated object");
		if (cursor.Peek() == ',') {
			cursor.at++;
			continue;
		}
		if (cursor.Peek() == '}') {
			cursor.at++;
			return true;
		}
		return cursor.Fail("expected ',' or '}' in object");
	}
}

bool ParseArray(Cursor& cursor, JsonValue* out, int depth)
{
	cursor.at++; // opening bracket
	out->kind = JsonValue::Kind::Array;
	cursor.SkipSpace();
	if (!cursor.AtEnd() && cursor.Peek() == ']') {
		cursor.at++;
		return true;
	}
	while (true) {
		JsonValue value;
		if (!ParseValue(cursor, &value, depth))
			return false;
		out->items.push_back(std::move(value));
		cursor.SkipSpace();
		if (cursor.AtEnd())
			return cursor.Fail("unterminated array");
		if (cursor.Peek() == ',') {
			cursor.at++;
			continue;
		}
		if (cursor.Peek() == ']') {
			cursor.at++;
			return true;
		}
		return cursor.Fail("expected ',' or ']' in array");
	}
}

bool ParseValue(Cursor& cursor, JsonValue* out, int depth)
{
	if (depth > MAX_DEPTH)
		return cursor.Fail("nesting too deep");
	cursor.SkipSpace();
	if (cursor.AtEnd())
		return cursor.Fail("unexpected end of document");
	switch (cursor.Peek()) {
	case '{': return ParseObject(cursor, out, depth + 1);
	case '[': return ParseArray(cursor, out, depth + 1);
	case '"':
		out->kind = JsonValue::Kind::String;
		return ParseString(cursor, &out->text);
	case 't': return ParseLiteral(cursor, "true", out, JsonValue::Kind::Boolean, true);
	case 'f': return ParseLiteral(cursor, "false", out, JsonValue::Kind::Boolean, false);
	case 'n': return ParseLiteral(cursor, "null", out, JsonValue::Kind::Null, false);
	default: return ParseNumber(cursor, out);
	}
}

} // namespace

const JsonValue* JsonValue::Find(std::string_view key) const
{
	if (kind != Kind::Object)
		return nullptr;
	for (const auto& member : members)
		if (member.first == key)
			return &member.second;
	return nullptr;
}

bool ParseJson(std::string_view text, JsonValue* out, std::string* error)
{
	Cursor cursor { text, 0, error };
	if (error)
		error->clear();
	*out = JsonValue {};
	if (!ParseValue(cursor, out, 0))
		return false;
	cursor.SkipSpace();
	if (!cursor.AtEnd())
		return cursor.Fail("trailing content after document");
	return true;
}

} // namespace Kiki
