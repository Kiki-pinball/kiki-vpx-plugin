// license:GPLv3+
#include "KikiJson.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {
void Check(bool condition, const char* message)
{
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}

Kiki::JsonValue Parse(const char* text)
{
	Kiki::JsonValue value;
	std::string error;
	Check(Kiki::ParseJson(text, &value, &error), "document expected to parse");
	return value;
}

bool Fails(const char* text)
{
	Kiki::JsonValue value;
	std::string error;
	const bool ok = Kiki::ParseJson(text, &value, &error);
	if (!ok)
		Check(!error.empty(), "failures carry an error message");
	return !ok;
}
} // namespace

int main()
{
	using Kind = Kiki::JsonValue::Kind;

	const Kiki::JsonValue doc = Parse(
		"{\"version\": 1, \"image\": \"topper.png\", \"scale\": -2.5e1,"
		" \"on\": true, \"off\": false, \"none\": null,"
		" \"lamps\": [{\"lamp\": 225}, {\"r\": 810, \"g\": 811, \"b\": 812}]}");
	Check(doc.kind == Kind::Object && doc.members.size() == 7, "object members parsed in order");
	Check(doc.Find("version")->number == 1.0, "integer number");
	Check(doc.Find("image")->text == "topper.png", "string value");
	Check(doc.Find("scale")->number == -25.0, "negative exponent number");
	Check(doc.Find("on")->boolean && !doc.Find("off")->boolean, "booleans");
	Check(doc.Find("none")->kind == Kind::Null, "null");
	Check(doc.Find("absent") == nullptr, "absent key finds nothing");
	const Kiki::JsonValue& lamps = *doc.Find("lamps");
	Check(lamps.kind == Kind::Array && lamps.items.size() == 2, "nested array");
	Check(lamps.items[1].Find("g")->number == 811.0, "nested object member");
	Check(lamps.items[0].Find("lamp")->Find("x") == nullptr, "Find on a non-object is null");

	const Kiki::JsonValue escapes =
		Parse("{\"text\": \"a\\\"b\\\\c\\/d\\n\\t\\u0041\\u00e9\\ud83c\\udfb0\"}");
	Check(escapes.Find("text")->text == "a\"b\\c/d\n\tA\xC3\xA9\xF0\x9F\x8E\xB0",
		"escapes incl. UTF-8 and surrogate pair");

	Check(Parse("[]").kind == Kind::Array, "empty array");
	Check(Parse("{}").members.empty(), "empty object");
	Check(Parse("  42  ").number == 42.0, "bare number with whitespace");

	Check(Fails(""), "empty document");
	Check(Fails("{"), "unterminated object");
	Check(Fails("[1, 2"), "unterminated array");
	Check(Fails("{\"a\": 1,}"), "trailing comma");
	Check(Fails("{\"a\" 1}"), "missing colon");
	Check(Fails("\"abc"), "unterminated string");
	Check(Fails("\"a\\q\""), "unknown escape");
	Check(Fails("\"\\ud800x\""), "lone high surrogate");
	Check(Fails("1."), "number without fraction digits");
	Check(Fails("-"), "sign without digits");
	Check(Fails("tru"), "truncated literal");
	Check(Fails("{} extra"), "trailing content");
	Check(Fails("\"\x01\""), "unescaped control character");
	std::string deep;
	for (int i = 0; i < 64; ++i)
		deep += "[";
	Check(Fails(deep.c_str()), "nesting cap");

	std::puts("PASS json: documents, escapes and malformed input");
	return 0;
}
