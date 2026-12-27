// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "session.hpp"
#include "../../native/mod/session_file.hpp"

#include <algorithm>
#include <charconv>
#include <ctime>
#include <fstream>

#include "../../native/core/crypto.hpp"
#include "../../native/mod/characters.hpp"
#include "system.hpp"

namespace st2 {
namespace {
int Number(const std::string& s, int lo, int hi, int fallback) {
    int v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && v >= lo && v <= hi ? v : fallback;
}
std::string NewToken() {
    std::uint64_t v = 0;
    while (!v) RandomBytes(reinterpret_cast<std::uint8_t*>(&v), sizeof v);
    return std::to_string(v);
}
bool ValidToken(const std::string& s) {
    std::uint64_t v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return !s.empty() && r.ec == std::errc() && r.ptr == s.data() + s.size() && v != 0;
}
}  // namespace

bool ValidSecret(std::string_view s) { return s.size() == kSecretChars && std::ranges::all_of(s, IsCanonicalSecretChar); }
bool ValidPort(int port) { return port >= 1024 && port <= 65535; }
bool ValidStart(std::string_view s) {
    if (s == "menu" || s == "continue") return true;
    const auto number = [](std::string_view n) { return !n.empty() && n.size() <= 3 && n.find_first_not_of("0123456789") == n.npos; };
    if (int n = 0; s.starts_with("session:")) { bool old = false; return kept::ParseRef(s.substr(8), n, old); }
    const std::size_t colon = s.find(':', 5);
    return s.starts_with("slot:") && colon != s.npos && number(s.substr(5, colon - 5)) && number(s.substr(colon + 1));
}

std::string CleanName(std::string_view s) {
    std::string out;
    int letters = 0;
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 32 || c == ';' || u == 127) continue;
        if ((u & 0xC0) != 0x80 && ++letters > 32) break;        // 32 letters, whatever their size
        out += c;
    }
    return Trim(out);
}

Settings LoadSettings(const fs::path& file) {
    const Ini ini = Ini::Parse(ReadFile(file).value_or(""));
    const auto get = [&](const char* key, const char* fallback = "") { return ini.Get("launcher", key, fallback); };
    Settings s;
    s.role = get("role") == "guest" ? Role::guest : Role::host;
    if (ValidSecret(get("host_secret"))) s.host_secret = get("host_secret");
    s.join_code = get("join_code");
    s.name = CleanName(get("name"));
    s.character = get("character");
    // Before 0.2.0 this was "model", and "sam" was written there without anybody having picked him.
    if (s.character.empty() && get("model") != "sam") s.character = get("model");
    s.lan = get("transport") == "udp";
    s.port = Number(get("port"), 1024, 65535, kDefaultPort);
    s.lan_address = get("lan_address");
    s.max_players = Number(get("max_players"), kMinPlayers, kMaxPlayers, kUsualPlayers);
    s.update_check = get("update_check", "1") != "0";
    s.debug = get("debug") == "1";
    s.test.save_folder = Wide(get("test_saves"));
    s.test.host = get("test_host");
    s.test.guest = get("test_guest");
    s.suit = get("suit");
    s.test.host_suit = get("test_host_suit");
    s.test.guest_suit = get("test_guest_suit");
    s.test.fps = Number(get("test_fps"), 0, 240, s.test.fps);
    s.test.load = get("test_load") == "1";
    return s;
}

bool SaveSettings(const fs::path& file, const Settings& s) {
    const std::string old = ReadFile(file).value_or("");
    Ini ini = Ini::Parse(old);
    const auto set = [&](const char* key, const std::string& v) { ini.Set("launcher", key, v); };
    set("role", s.role == Role::guest ? "guest" : "host");
    set("host_secret", s.host_secret);
    set("join_code", s.join_code);
    set("name", s.name);
    set("character", s.character);
    set("transport", s.lan ? "udp" : "steam");
    set("port", std::to_string(s.port));
    set("lan_address", s.lan_address);
    set("max_players", std::to_string(s.max_players));
    set("update_check", s.update_check ? "1" : "0");
    set("debug", s.debug ? "1" : "0");
    set("test_saves", PathText(s.test.save_folder));
    set("test_host", s.test.host);
    set("test_guest", s.test.guest);
    set("suit", s.suit);
    set("test_host_suit", s.test.host_suit);
    set("test_guest_suit", s.test.guest_suit);
    set("test_fps", std::to_string(s.test.fps));
    set("test_load", s.test.load ? "1" : "0");
    const std::string text = ini.Text();
    return text == old || WriteFile(file, text);
}

std::string CharacterFor(const std::string& picked, Role role) { return !picked.empty() ? picked : role == Role::host ? kHostCharacter : kRecommendedCharacter; }

std::string SuitFor(const std::string& character, const std::string& suit) { return character == kRecommendedCharacter ? suit : ""; }

std::string HostCode(const std::string& secret, const std::string& address, const std::string& version) {
    return secret.empty() || address.empty() ? "" : FormatCode({secret, address, version});
}

int CompareVersions(std::string_view a, std::string_view b) {
    for (int part = 0; part < 4; ++part) {
        const auto next = [](std::string_view& s) {
            int v = 0;
            const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
            s.remove_prefix(static_cast<std::size_t>(r.ptr - s.data()));
            if (s.starts_with('.')) s.remove_prefix(1); else s = {};
            return v;
        };
        const int x = next(a), y = next(b);
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

CodeCheck CheckCode(std::string_view typed, std::string_view own_secret, const std::string& version) {
    CodeCheck c;
    const CodeStatus status = ParseCode(typed, c.code);
    c.text = CodeStatusText(status);
    if (status == CodeStatus::empty) return c;
    if (status != CodeStatus::ok) { c.state = CodeState::bad; return c; }
    if (c.code.secret == own_secret) {
        c.state = CodeState::own;
        c.text = "This is your own code. Paste the code of the friend who hosts.";
        return c;
    }
    const int d = c.code.version.empty() ? 0 : CompareVersions(c.code.version, version);
    if (d) {
        // The version in the code is the one it was made with, and the code stays the same when the host updates. In the game the two compare for real.
        c.state = d > 0 ? CodeState::version : CodeState::older;
        c.text = d > 0 ? "The host has version " + c.code.version + ", you have " + version + ". You need the same one to join."
                       : "This code was made with version " + c.code.version + ", you have " + version + ". If the host has updated since, you can join.";
        return c;
    }
    c.state = CodeState::good;
    c.text = "The code is fine.";
    return c;
}

void WriteSession(Ini& ini, const Session& s) {
    const bool guest = s.role == Role::guest;
    const auto set = [&](const char* key, const std::string& v) { ini.Set("session", key, v); };
    // Where a guest finds the host is in the code: a SteamID, or an address in the LAN.
    const bool lan = guest ? s.code.steam_id() == 0 : s.lan;
    int port = s.port;
    if (guest && lan) port = Number(s.code.address.substr(s.code.address.find(':') + 1), 1, 65535, s.port);
    set("role", guest ? "guest" : "host");
    set("transport", lan ? "udp" : "steam");
    set("secret", s.code.secret);
    set("host", guest ? s.code.address : "");
    set("port", std::to_string(port));
    set("loopback", s.loopback ? "1" : "0");
    set("name", CleanName(s.name));
    // The token is how the host knows a returning player: made once, kept for good.
    if (guest && !ValidToken(ini.Get("session", "token"))) set("token", NewToken());
    set("max_players", std::to_string(s.max_players));
    set("model", s.model);
    set("suit", s.suit);
    set("version", s.version);
    ini.Set("game", "redirect", guest ? "1" : "0");
    ini.Set("game", "start", guest ? "join" : s.start);
    ini.Set("game", "offline", "1");
    if (!s.sandbox.empty() || !ini.Get("game", "sandbox").empty()) ini.Set("game", "sandbox", PathText(s.sandbox));
}

std::string When(std::int64_t unix_ms, std::int64_t now_ms) {
    const auto local = [](std::int64_t ms) { const std::time_t t = static_cast<std::time_t>(ms / 1000); std::tm v{}; localtime_s(&v, &t); return v; };
    const std::tm t = local(unix_ms), today = local(now_ms), yesterday = local(now_ms - 86400000);
    const auto same = [&t](const std::tm& d) { return t.tm_year == d.tm_year && t.tm_yday == d.tm_yday; };
    char b[64];
    std::strftime(b, sizeof b, same(today) ? "today at %H:%M" : same(yesterday) ? "yesterday at %H:%M" : "%Y-%m-%d at %H:%M", &t);
    return b;
}
std::string Describe(const Save& s, std::int64_t now_ms) {
    const unsigned minutes = s.play_s / 60;
    const std::string played = !s.play_s ? "" : minutes < 60 ? std::to_string(minutes) + " min, " : std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min, ";
    return played + When(s.ms, now_ms);
}
Saves FindSaves(const fs::path& documents, const fs::path& instance, std::uint64_t steam_id, const Saves* seen) {
    const fs::path folder = instance / kept::kFolder;
    const std::uint64_t owner = kept::Owner(steam_id);
    Saves s;
    s.files = kept::List(folder, owner, true, seen ? &seen->files : nullptr);
    int damaged = 0, other = 0, busy = 0;
    for (const kept::File& f : s.files) {
        damaged += f.is == kept::Is::damaged;
        other += f.is == kept::Is::other;
        busy += f.is == kept::Is::busy;
        if (f.is == kept::Is::good) s.all.push_back({"session:" + kept::Ref(f), f.head.unix_ms, f.head.play_s});
    }
    s.trouble = damaged ? "A save of a session is damaged. It stays where it is." : other ? "A save of a session is another version's of the mod, and stays as it is."
              : busy ? "A save of a session cannot be opened just now." : "";
    // The newest is the one with the highest number. The files of 0.1.0 have no such number, only a time.
    const auto key = [&](const Save& x) {
        for (const kept::File& f : s.files) if (f.is == kept::Is::good && x.start == "session:" + kept::Ref(f)) return f.old ? x.ms : static_cast<std::int64_t>(f.head.order);
        return x.ms;
    };
    std::ranges::stable_sort(s.all, std::ranges::greater{}, key);
    const int newest = kept::Newest(s.files), longer = kept::Longer(s.files, newest);
    // Of the game's own files only the names and times are looked at. What the mod noted about them says more.
    Save game{"continue"};
    for (const fs::path& p : FilesIn(documents / kDocumentsGame / std::to_wstring(steam_id))) {
        if (!IsSave(p)) continue;
        std::error_code ec;
        const auto t = fs::last_write_time(p, ec);
        if (!ec) game.ms = std::max(game.ms, UnixMs(t));
    }
    if (game.ms) {
        const kept::Journal journal = owner ? kept::ReadJournal(folder, owner) : kept::Journal();
        const kept::GameSave* known = journal.At(game.ms);
        if (known) game.play_s = known->play_s;
        const auto before = [&](const Save& x) {
            for (const kept::File& f : s.files) if (f.is == kept::Is::good && !f.old && x.start == "session:" + kept::Ref(f))
                return kept::Ahead(f.head, {true, known ? known->order : 0, game.play_s, game.ms, false});
            return x.ms > game.ms;
        };
        s.all.insert(std::ranges::find_if_not(s.all, before), game);
    }
    if (longer >= 0 && s.session_first() && s.all[0].start == "session:" + kept::Ref(s.files[static_cast<std::size_t>(newest)]))
        for (std::size_t i = 0; i < s.all.size(); ++i) if (s.all[i].start == "session:" + kept::Ref(s.files[static_cast<std::size_t>(longer)])) s.longer = static_cast<int>(i);
    return s;
}

bool IsSave(const fs::path& file) {
    const std::string name = Lower(PathText(file.filename()));
    return name.ends_with(".dat") && name.find("save") != name.npos;
}

fs::path SandboxFor(const fs::path& instance, const fs::path& other) {
    const fs::path usual = instance / L"sandbox";
    // The longest the game makes: Documents\<its folder>\<17 digits>\<file>, with room for a file name of 48.
    return usual.native().size() + sizeof "\\Documents\\DEATH STRANDING 2 - ON THE BEACH\\" + 17 + 1 + 48 < 260 ? usual : other;
}

void CopyGuestOptions(const fs::path& documents, const fs::path& sandbox, std::uint64_t steam_id) {
    const fs::path below = fs::path(kDocumentsGame) / std::to_wstring(steam_id);
    const fs::path from = documents / below, to = sandbox / L"Documents" / below;
    for (const wchar_t* name : {L"game_settings.cfg", L"bindings.cfg"}) {
        std::error_code ec, none;
        const auto ours = fs::last_write_time(from / name, ec);
        if (ec) continue;                                            // he has none yet: the game makes its own
        const auto theirs = fs::last_write_time(to / name, none);
        if (!none && theirs >= ours) continue;                       // changed while playing as a guest: keep that
        fs::create_directories(to, ec);
        if (fs::copy_file(from / name, to / name, fs::copy_options::overwrite_existing, ec)) fs::last_write_time(to / name, ours, ec);
    }
}

} // namespace st2
