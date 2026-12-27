// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "steam.hpp"

#include <windows.h>

#include "system.hpp"

namespace st2 {
namespace {

struct VdfReader {
    std::string_view s;
    std::size_t i = 0;

    // The next word, or '{', '}' or 0 at the end.
    char Next(std::string& word) {
        word.clear();
        while (i < s.size()) {
            if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '/') { while (i < s.size() && s[i] != '\n') ++i; }
            else if (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n') ++i;
            else break;
        }
        if (i >= s.size()) return 0;
        const char c = s[i];
        if (c == '{' || c == '}') { ++i; return c; }
        if (c != '"') {
            while (i < s.size() && std::string_view(" \t\r\n{}\"").find(s[i]) == std::string_view::npos) word += s[i++];
            return 'w';
        }
        for (++i; i < s.size() && s[i] != '"'; ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) ++i;
            word += s[i];
        }
        ++i;
        return 'w';
    }
    void Children(Vdf& v, int depth) {
        std::string key, value;
        while (depth < 32 && Next(key) == 'w') {
            Vdf child;
            const char c = Next(value);
            if (c == '{') Children(child, depth + 1);
            else if (c == 'w') child.value = value;
            else return;
            v.children.emplace_back(std::move(key), std::move(child));
        }
    }
};

std::wstring RegText(HKEY root, const wchar_t* key, const wchar_t* name) {
    wchar_t v[1024];
    DWORD size = sizeof v;
    return RegGetValueW(root, key, name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, v, &size) == ERROR_SUCCESS ? v : L"";
}

Game FromManifest(const fs::path& steamapps) {
    Game g;
    const auto text = ReadFile(steamapps / ("appmanifest_" + std::string(kAppId) + ".acf"), 1u << 20);
    if (!text) return g;
    const Vdf root = ParseVdf(*text);
    const Vdf* app = root.Find("AppState");
    if (!app || app->Get("installdir").empty()) return g;
    g.dir = steamapps / L"common" / Wide(app->Get("installdir"));
    g.exe = g.dir / kGameExe;
    g.build = app->Get("buildid");
    g.updating = app->Get("StateFlags") != "4";     // 4: installed, nothing else to do
    return g;
}

bool HasGame(const fs::path& dir) {
    std::error_code ec;
    return !dir.empty() && fs::is_regular_file(dir / kGameExe, ec);
}

}  // namespace

const Vdf* Vdf::Find(std::string_view key) const {
    for (const auto& [k, v] : children) if (SameText(k, key)) return &v;
    return nullptr;
}
std::string Vdf::Get(std::string_view key) const { const Vdf* v = Find(key); return v ? v->value : std::string(); }

Vdf ParseVdf(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    Vdf root;
    VdfReader{text}.Children(root, 0);
    return root;
}

std::vector<fs::path> SteamLibraries(const fs::path& steam) {
    std::vector<fs::path> out{steam};
    const auto text = ReadFile(steam / L"steamapps" / L"libraryfolders.vdf", 4u << 20);
    if (!text) return out;
    const Vdf root = ParseVdf(*text);
    if (const Vdf* list = root.Find("libraryfolders"))
        for (const auto& [name, lib] : list->children) {
            // Older files have  "1" "D:\\Games"  instead of a block with a path.
            const std::string path = lib.children.empty() ? lib.value : lib.Get("path");
            if (path.size() > 2 && (path[1] == ':' || path.starts_with("\\\\"))) out.emplace_back(Wide(path));
        }
    return out;
}

Game FindGame(const fs::path& steam) {
    if (steam.empty()) return {};
    for (const fs::path& lib : SteamLibraries(steam)) {
        const Game g = FromManifest(lib / L"steamapps");
        if (HasGame(g.dir)) return g;
    }
    return {};
}

Game GameAt(const fs::path& dir) {
    if (!HasGame(dir)) return {};
    // <library>\steamapps\common\<game>: the manifest is two folders up.
    Game g = FromManifest(dir.parent_path().parent_path());
    std::error_code ec;
    if (!fs::equivalent(g.dir, dir, ec)) g = {};
    g.dir = dir;
    g.exe = dir / kGameExe;
    return g;
}

std::uint32_t StartGame(const fs::path& exe, const fs::path& instance, void** keep) {
    // With the two Steam variables Steam does not start the game a second time by itself.
    return StartProgram(exe, L"-nolauncher", {{L"ST2_DIR", instance.native()}, {L"SteamAppId", Wide(kAppId)}, {L"SteamGameId", Wide(kAppId)}}, keep);
}

Account FindAccount(const fs::path& steam, std::uint32_t active) {
    const std::string wanted = std::to_string(kSteamIdBase + active);
    Account latest;
    std::string latest_time;
    if (const auto text = ReadFile(steam / L"config" / L"loginusers.vdf", 1u << 20)) {
        const Vdf root = ParseVdf(*text);
        if (const Vdf* users = root.Find("users"))
            for (const auto& [id, u] : users->children) {
                if (id.size() != 17 || id.find_first_not_of("0123456789") != id.npos) continue;
                const Account a{std::stoull(id), u.Get("PersonaName")};
                if (active && id == wanted) return a;
                const std::string t = u.Get("Timestamp");
                if (!latest.id || t.size() > latest_time.size() || (t.size() == latest_time.size() && t > latest_time)) { latest = a; latest_time = t; }
            }
    }
    if (latest.id || !active) return latest;
    return {kSteamIdBase + active, ""};
}

Steam ReadSteam() {
    Steam s;
    std::wstring dir = RegText(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    if (dir.empty()) dir = RegText(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath");
    s.dir = fs::path(dir).make_preferred();
    s.running = FindProcess(L"steam.exe") != 0;
    DWORD active = 0, size = sizeof active;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser", RRF_RT_REG_DWORD, nullptr, &active, &size);
    s.logged_in = s.running && active != 0;
    s.account = FindAccount(s.dir, active);
    return s;
}

} // namespace st2
