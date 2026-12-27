// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A player's name as the game's own texts can take it: over his head, and in the title menu.
#include <string>
#include <string_view>

#include "../core/bytes.hpp"

namespace st2::text {

inline constexpr std::size_t kLetters = 24;     // a full-width one counts as two

// Whether a letter belongs in a name. Not: control and direction marks, the game's own symbols (private use), emoji (no font has them).
inline bool Letter(u32 c) {
    if (c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0xAD) return false;
    if ((c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F)) return false;
    if ((c >= 0xD800 && c <= 0xF8FF) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || (c >= 0xFFF0 && c <= 0xFFFF)) return false;
    return !(c >= 0x1F000 && c < 0x20000) && c < 0xE0000;
}
// Kana, Chinese characters, Hangul and full-width forms: twice as wide as a Latin letter.
inline bool FullWidth(u32 c) {
    return (c >= 0x1100 && c < 0x1160) || (c >= 0x2E80 && c < 0xA4D0) || (c >= 0xAC00 && c < 0xD7A4) || (c >= 0xF900 && c < 0xFB00) || (c >= 0xFF01 && c < 0xFF61) || (c >= 0xFFE0 && c < 0xFFE7) || c >= 0x20000;
}
// What the label's text parser takes: valid UTF-8 (it stops at a bad byte), no markup of the player's.
inline std::string Clean(const std::string& name) {
    std::string out;
    std::size_t letters = 0;
    for (std::size_t i = 0; i < name.size() && letters < kLetters;) {
        const u8 b = static_cast<u8>(name[i]);
        const std::size_t n = b < 0x80 ? 1 : b >= 0xC2 && b < 0xE0 ? 2 : b >= 0xE0 && b < 0xF0 ? 3 : b >= 0xF0 && b < 0xF5 ? 4 : 0;
        u32 c = n < 2 ? b : b & (0x7Fu >> n);
        std::size_t k = 1;
        for (; k < n && i + k < name.size() && (name[i + k] & 0xC0) == 0x80; ++k) c = c << 6 | (name[i + k] & 0x3F);
        if (!n || k < n || (n == 3 && c < 0x800) || (n == 4 && c < 0x10000)) { ++i; continue; }
        const std::string_view one(name.data() + i, n);
        i += n;
        if (!Letter(c) || (c == ' ' && out.empty())) continue;
        letters += FullWidth(c) ? 2 : 1;
        if (letters > kLetters) break;
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += one;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

} // namespace st2::text
