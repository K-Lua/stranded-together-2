// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "join_code.hpp"

#include <algorithm>
#include <cctype>

#include "../core/crypto.hpp"

namespace st2 {
namespace {
constexpr std::string_view kPrefix = "DST2";
bool Digits(std::string_view s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }
bool SteamAddress(std::string_view s) { return s.size() == 17 && Digits(s) && s.substr(0, 4) == "7656"; }
bool LanAddress(std::string_view s) {
    const std::size_t colon = s.find(':');
    if (colon == s.npos || !Digits(s.substr(colon + 1)) || s.size() - colon > 6) return false;
    int parts = 0;
    std::string_view ip = s.substr(0, colon);
    while (true) {
        const std::size_t dot = ip.find('.');
        const std::string_view p = ip.substr(0, dot);
        if (!Digits(p) || p.size() > 3 || std::stoi(std::string(p)) > 255) return false;
        ++parts;
        if (dot == ip.npos) break;
        ip.remove_prefix(dot + 1);
    }
    const int port = std::stoi(std::string(s.substr(colon + 1)));
    return parts == 4 && port > 0 && port < 65536;
}
std::string CheckChars(const std::string& secret, const std::string& address) {
    const std::string m = std::string(kPrefix) + "|" + secret + "|" + address;
    u8 d[kSha256Size];
    Sha256Digest(m.data(), m.size(), d);
    return {kCrockford[d[0] >> 3], kCrockford[(d[0] & 7) << 2 | d[1] >> 6]};
}
}  // namespace

const char* CodeStatusText(CodeStatus s) {
    switch (s) {
    case CodeStatus::ok: return "The code is fine.";
    case CodeStatus::empty: return "Paste the host's join code.";
    case CodeStatus::other_game: return "This is not a Stranded Together 2 code (it starts with DST2).";
    case CodeStatus::bad_char: return "The code has a character that no code contains.";
    case CodeStatus::bad_length: return "A part of the code is missing.";
    case CodeStatus::bad_check: return "The code has a typing mistake: copy it again.";
    default: return "The host's address in the code is not valid.";
    }
}

u64 JoinCode::steam_id() const { return SteamAddress(address) ? std::stoull(address) : 0; }

std::string NewSecret(void (*random)(u8*, std::size_t)) {
    u8 b[kSecretChars];
    random(b, sizeof b);
    std::string s;
    for (u8 c : b) s += kCrockford[c & 31];
    return s;
}

std::string FormatCode(const JoinCode& c) {
    std::string s(kPrefix);
    for (std::size_t i = 0; i < c.secret.size(); ++i) {
        if (i % 5 == 0) s += '-';
        s += c.secret[i];
    }
    s += '-' + CheckChars(c.secret, c.address) + '@' + c.address;
    if (!c.version.empty()) s += '#' + c.version;
    return s;
}

CodeStatus ParseCode(std::string_view text, JoinCode& out) {
    out = {};
    std::string t;
    for (char c : text) if (!std::isspace(static_cast<unsigned char>(c)) && c != '-') t += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (t.empty()) return CodeStatus::empty;
    const std::size_t start = t.find(kPrefix);
    if (start == t.npos) return CodeStatus::other_game;
    t.erase(0, start + kPrefix.size());
    const std::size_t at = t.find('@');
    if (at == t.npos) return CodeStatus::bad_length;
    std::string s = t.substr(0, at), a = t.substr(at + 1);
    for (char& c : s) {
        if (c == 'O') c = '0';
        if (c == 'I' || c == 'L') c = '1';
        if (std::string_view(kCrockford).find(c) == std::string_view::npos) return CodeStatus::bad_char;
    }
    if (s.size() != kSecretChars + 2) return CodeStatus::bad_length;
    // The address ends where its characters end; a version may follow.
    std::size_t n = 0;
    while (n < a.size() && (std::isdigit(static_cast<unsigned char>(a[n])) || a[n] == '.' || a[n] == ':')) ++n;
    std::string version;
    if (n < a.size() && a[n] == '#') {
        std::size_t v = n + 1;
        while (v < a.size() && (std::isdigit(static_cast<unsigned char>(a[v])) || a[v] == '.') && v - n <= 16) version += a[v++];
    }
    a.resize(n);
    while (!a.empty() && a.back() == '.') a.pop_back();  // the end of a sentence
    if (!SteamAddress(a) && !LanAddress(a)) return CodeStatus::bad_address;
    const std::string secret = s.substr(0, kSecretChars);
    if (s.substr(kSecretChars) != CheckChars(secret, a)) return CodeStatus::bad_check;
    out = {secret, a, version};
    return CodeStatus::ok;
}

std::string ConnectString(const JoinCode& c) { return std::string(kConnectVerb) + ' ' + FormatCode(c); }
bool ParseConnectString(std::string_view text, JoinCode& out) {
    const std::size_t at = text.find(kConnectVerb);
    if (at == text.npos) return false;
    text.remove_prefix(at + sizeof(kConnectVerb) - 1);
    return !text.empty() && text[0] == ' ' && ParseCode(text, out) == CodeStatus::ok;
}

} // namespace st2
