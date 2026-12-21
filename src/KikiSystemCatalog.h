// license:GPLv3+
#pragma once
#include "KikiJson.h"
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>

namespace Kiki {
// Host-side index of a validated native catalog. Original device semantics stay
// in the module; this only resolves names/roles and electrical contact polarity.
class SystemCatalogIndex {
public:
    struct Contact { uint32_t number; bool reversed, connected, disabled; std::string name; };
    std::map<std::string, Contact> contacts;
    std::map<std::string, std::string> roles;
    static std::string CanonicalRole(const std::string& role) {
        if (role == "service_up") return "service_plus";
        if (role == "service_down") return "service_minus";
        return role;
    }
    bool Load(const JsonValue& inputs, std::string* error) {
        contacts.clear(); roles.clear();
        std::set<uint32_t> addresses;
        if (inputs.kind != JsonValue::Kind::Array || inputs.items.size() > 512) {
            *error = "Invalid native catalog contact count"; return false;
        }
        for (const auto& item : inputs.items) {
            const auto symbol = item.Find("symbol"), number = item.Find("number"), name = item.Find("display_name");
            const auto reversed = item.Find("reversed"), connected = item.Find("connected"), disabled = item.Find("disabled");
            const auto role = item.Find("role");
            if (!symbol || symbol->kind != JsonValue::Kind::String || symbol->text.empty() || symbol->text.size() > 128 ||
                symbol->text.find('\0') != std::string::npos || !name || name->kind != JsonValue::Kind::String ||
                !number || number->kind != JsonValue::Kind::Number || !std::isfinite(number->number) ||
                number->number < 0 || number->number > 511 || std::floor(number->number) != number->number ||
                !reversed || reversed->kind != JsonValue::Kind::Boolean ||
                !connected || connected->kind != JsonValue::Kind::Boolean ||
                !disabled || disabled->kind != JsonValue::Kind::Boolean ||
                (role && (role->kind != JsonValue::Kind::String || role->text.find('\0') != std::string::npos))) {
                *error = "Invalid native catalog contact"; return false;
            }
            Contact value{uint32_t(number->number), reversed->boolean, connected->boolean, disabled->boolean, name->text};
            if (!addresses.insert(value.number).second || !contacts.emplace(symbol->text, value).second) {
                *error = "Ambiguous native catalog contact"; return false;
            }
            if (role && !role->text.empty() && value.connected && !value.disabled &&
                !roles.emplace(CanonicalRole(role->text), symbol->text).second) {
                *error = "Ambiguous native catalog cabinet role"; return false;
            }
        }
        return true;
    }
};
}
