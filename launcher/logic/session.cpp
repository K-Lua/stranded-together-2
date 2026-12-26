#include "session.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <ctime>
#include <fstream>

#include "../../native/core/crypto.hpp"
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
    if (s.starts_with("session:")) return s == "session:0" || s == "session:1";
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
    if (!get("model").empty()) s.model = get("model");
    s.lan = get("transport") == "udp";
    s.port = Number(get("port"), 1024, 65535, kDefaultPort);
    s.lan_address = get("lan_address");
    s.max_players = Number(get("max_players"), kMinPlayers, kMaxPlayers, kUsualPlayers);
    s.continue_save = get("start") != "menu";
    s.game_dir = Wide(get("game_dir"));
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
    set("model", s.model);
    set("transport", s.lan ? "udp" : "steam");
    set("port", std::to_string(s.port));
    set("lan_address", s.lan_address);
    set("max_players", std::to_string(s.max_players));
    set("start", s.continue_save ? "continue" : "menu");
    set("game_dir", PathText(s.game_dir));
    const std::string text = ini.Text();
    return text == old || WriteFile(file, text);
}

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
        c.state = CodeState::version;
        c.text = "The host has version " + c.code.version + ", you have " + version + ". "
               + (d > 0 ? "Update Stranded Together 2 on this PC, then join." : "The host has to update, then send you a new code.");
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
    set("version", s.version);
    ini.Set("game", "redirect", guest ? "1" : "0");
    ini.Set("game", "start", guest ? "join" : s.start);
    ini.Set("game", "offline", "1");
}

std::string When(std::int64_t unix_ms, std::int64_t now_ms) {
    const auto local = [](std::int64_t ms) { const std::time_t t = static_cast<std::time_t>(ms / 1000); std::tm v{}; localtime_s(&v, &t); return v; };
    const std::tm t = local(unix_ms), today = local(now_ms), yesterday = local(now_ms - 86400000);
    const auto same = [&t](const std::tm& d) { return t.tm_year == d.tm_year && t.tm_yday == d.tm_yday; };
    char b[64];
    std::strftime(b, sizeof b, same(today) ? "today at %H:%M" : same(yesterday) ? "yesterday at %H:%M" : "%Y-%m-%d at %H:%M", &t);
    return b;
}
Saves FindSaves(const fs::path& documents, const fs::path& instance, std::uint64_t steam_id) {
    Saves s;
    kept::Heads heads;
    for (std::size_t i = 0; i < heads.size(); ++i) {
        const fs::path file = instance / kept::kFolder / kept::kNames[i];
        std::error_code ec;
        const std::uint64_t size = fs::file_size(file, ec);
        kept::Head h;
        if (std::ifstream f(file, std::ios::binary); !ec && f.read(reinterpret_cast<char*>(&h), sizeof h) && kept::Good(h, size)) heads[i] = h;
    }
    s.last = kept::Newest(heads);
    if (s.last < 0) return s;
    s.last_ms = heads[static_cast<std::size_t>(s.last)].unix_ms;
    if (const auto& other = heads[static_cast<std::size_t>(1 - s.last)]; other.session) { s.before = 1 - s.last; s.before_ms = other.unix_ms; }
    // Of the game's own files only the names and times are looked at.
    for (const fs::path& p : FilesIn(documents / L"DEATH STRANDING 2 - ON THE BEACH" / std::to_wstring(steam_id))) {
        const std::string name = Lower(PathText(p.filename()));
        if (!name.ends_with(".dat") || name.find("save") == name.npos) continue;
        std::error_code ec;
        const auto t = fs::last_write_time(p, ec);
        if (!ec) s.game_ms = std::max<std::int64_t>(s.game_ms, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::clock_cast<std::chrono::system_clock>(t).time_since_epoch()).count());
    }
    return s;
}

void CopyGuestOptions(const fs::path& documents, const fs::path& instance, std::uint64_t steam_id) {
    const fs::path below = fs::path(L"DEATH STRANDING 2 - ON THE BEACH") / std::to_wstring(steam_id);
    const fs::path from = documents / below, to = instance / L"sandbox" / L"Documents" / below;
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
