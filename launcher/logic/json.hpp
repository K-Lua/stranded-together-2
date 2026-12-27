// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Reads JSON (status.json). Lenient about what is there: a missing key is an empty value, never an error.
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace st2 {

struct Json {
    enum class Type { null, boolean, number, text, array, object } type = Type::null;
    bool boolean = false;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    const Json& operator[](std::string_view key) const;   // an empty value when there is none
    double Num(double fallback = 0) const { return type == Type::number ? number : fallback; }
    bool Bool(bool fallback = false) const { return type == Type::boolean ? boolean : fallback; }
    std::string Str() const { return type == Type::text ? text : std::string(); }
    bool Is(Type t) const { return type == t; }
};
std::optional<Json> ParseJson(std::string_view text);

} // namespace st2
