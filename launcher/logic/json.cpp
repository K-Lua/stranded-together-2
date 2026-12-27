// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "json.hpp"

#include <charconv>

namespace st2 {
namespace {

struct Reader {
    std::string_view s;
    std::size_t i = 0;

    void Blank() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i; }
    bool Take(char c) { Blank(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool Word(std::string_view w) { if (s.substr(i, w.size()) != w) return false; i += w.size(); return true; }

    bool Hex(unsigned& v) {
        if (i + 4 > s.size()) return false;
        const auto r = std::from_chars(s.data() + i, s.data() + i + 4, v, 16);
        i += 4;
        return r.ptr == s.data() + i;
    }
    static void Put(std::string& o, unsigned c) {
        if (c < 0x80) o += static_cast<char>(c);
        else if (c < 0x800) { o += static_cast<char>(0xC0 | c >> 6); o += static_cast<char>(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += static_cast<char>(0xE0 | c >> 12); o += static_cast<char>(0x80 | (c >> 6 & 63)); o += static_cast<char>(0x80 | (c & 63)); }
        else { o += static_cast<char>(0xF0 | c >> 18); o += static_cast<char>(0x80 | (c >> 12 & 63)); o += static_cast<char>(0x80 | (c >> 6 & 63)); o += static_cast<char>(0x80 | (c & 63)); }
    }
    bool Text(std::string& o) {
        if (!Take('"')) return false;
        while (i < s.size()) {
            char c = s[i++];
            if (c == '"') return true;
            if (c != '\\') { o += c; continue; }
            if (i >= s.size()) return false;
            c = s[i++];
            switch (c) {
            case 'n': o += '\n'; break;
            case 't': o += '\t'; break;
            case 'r': o += '\r'; break;
            case 'b': case 'f': break;
            case 'u': {
                unsigned a = 0, b = 0;
                if (!Hex(a)) return false;
                if (a >= 0xD800 && a < 0xDC00 && Word("\\u") && Hex(b) && b >= 0xDC00 && b < 0xE000) a = 0x10000 + ((a - 0xD800) << 10) + (b - 0xDC00);
                Put(o, a >= 0xD800 && a < 0xE000 ? 0xFFFD : a);
                break;
            }
            default: o += c;
            }
        }
        return false;
    }
    bool Value(Json& v, int depth) {
        Blank();
        if (i >= s.size() || depth > 32) return false;
        if (s[i] == '"') { v.type = Json::Type::text; return Text(v.text); }
        if (Take('{')) {
            v.type = Json::Type::object;
            if (Take('}')) return true;
            do {
                std::string key;
                Json m;
                if (!Text(key) || !Take(':') || !Value(m, depth + 1)) return false;
                v.members.emplace_back(std::move(key), std::move(m));
            } while (Take(','));
            return Take('}');
        }
        if (Take('[')) {
            v.type = Json::Type::array;
            if (Take(']')) return true;
            do {
                v.items.emplace_back();
                if (!Value(v.items.back(), depth + 1)) return false;
            } while (Take(','));
            return Take(']');
        }
        if (Word("null")) return true;
        if (Word("true")) { v.type = Json::Type::boolean; v.boolean = true; return true; }
        if (Word("false")) { v.type = Json::Type::boolean; return true; }
        v.type = Json::Type::number;
        const auto r = std::from_chars(s.data() + i, s.data() + s.size(), v.number);
        if (r.ec != std::errc()) return false;
        i = static_cast<std::size_t>(r.ptr - s.data());
        return true;
    }
};

}  // namespace

const Json& Json::operator[](std::string_view key) const {
    static const Json none;
    for (const auto& [k, v] : members) if (k == key) return v;
    return none;
}

std::optional<Json> ParseJson(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    Reader r{text};
    Json v;
    if (!r.Value(v, 0)) return std::nullopt;
    r.Blank();
    if (r.i != text.size()) return std::nullopt;
    return v;
}

} // namespace st2
