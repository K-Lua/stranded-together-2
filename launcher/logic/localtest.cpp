// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "localtest.hpp"

#include <windows.h>

#include <algorithm>

#include "../../native/core/crypto.hpp"
#include "steam.hpp"
#include "system.hpp"

namespace st2 {
namespace {
constexpr int kPort = 27555;                            // not a real session's
constexpr std::int64_t kGuestLater = 8000;              // ms: two games that start in the same moment slow each other down
constexpr wchar_t kFrom[] = L"saves-from.txt";          // which saves the copies were made of

struct Newest { fs::path file; fs::file_time_type time{}; };
Newest NewestSave(const fs::path& dir) {
    Newest n;
    for (const fs::path& p : FilesIn(dir)) {
        std::error_code ec;
        if (const auto t = fs::last_write_time(p, ec); !ec && IsSave(p) && (n.file.empty() || t > n.time)) n = {p, t};
    }
    return n;
}
}  // namespace

fs::path FindSaveFolder(const fs::path& picked) {
    if (!NewestSave(picked).file.empty()) return picked;
    fs::path best;
    fs::file_time_type time{};
    const auto look = [&](const fs::path& dir) {
        if (const Newest n = NewestSave(dir); !n.file.empty() && (best.empty() || n.time > time)) { best = dir; time = n.time; }
    };
    for (const fs::path& p : FilesIn(picked)) {
        look(p);
        for (const fs::path& q : FilesIn(p)) look(q);
    }
    return best;
}

LocalTest::~LocalTest() { Close(); }                   // without the launcher nobody else would close them

bool LocalTest::Running() const { return guest_at_ || processes_[0].handle || processes_[1].handle; }

void LocalTest::Forget(int side) {
    if (processes_[side].handle) CloseHandle(processes_[side].handle);
    processes_[side] = {};
}

// Only the host needs saves: a guest gets the world from him.
bool LocalTest::CopySaves(const How& how, std::string& error) {
    const fs::path from = FindSaveFolder(how.set.save_folder.empty() ? how.documents / kDocumentsGame / std::to_wstring(how.steam_id) : how.set.save_folder);
    if (from.empty()) {
        error = how.set.save_folder.empty() ? "You have no save of your own yet to make a copy of. Choose a folder with saves." : "There are no saves in the chosen folder.";
        return false;
    }
    const fs::path sandbox = SandboxFor(Folder(Role::host), other_ / L"local-host"), to = LongPath(sandbox / L"Documents" / kDocumentsGame / std::to_wstring(how.steam_id));
    const fs::path note = Folder(Role::host) / kFrom;
    const std::string source = PathText(how.set.save_folder.empty() ? fs::path(L"own") : from);
    if (ReadFile(note).value_or("") == source && !NewestSave(to).file.empty()) return true;        // the copies go on from the last test
    std::error_code ec;
    DeleteFileW(note.c_str());
    fs::create_directories(to, ec);
    for (const fs::path& p : FilesIn(to)) if (IsSave(p)) fs::remove(p, ec);
    for (const fs::path& p : how.set.save_folder.empty() ? std::vector{NewestSave(from).file} : FilesIn(from)) {
        if (!IsSave(p)) continue;
        if (fs::copy_file(p, to / p.filename(), fs::copy_options::overwrite_existing, ec)) continue;
        SetLastError(static_cast<DWORD>(ec.value()));
        error = "The saves could not be copied. " + LastErrorText();
        return false;
    }
    return WriteFile(note, source);
}

bool LocalTest::Start(const How& how, std::string& error) {
    if (Running()) return true;
    if (!CopySaves(how, error)) return false;
    exe_ = how.exe;
    const std::string secret = NewSecret(RandomBytes);
    for (const Role side : {Role::host, Role::guest}) {
        const bool host = side == Role::host;
        Session s;
        s.role = side;
        s.code = {secret, host ? "" : "127.0.0.1:" + std::to_string(kPort), ""};
        s.lan = s.loopback = true;
        s.port = kPort;
        s.name = host ? "Host" : "Guest";
        s.model = CharacterFor(host ? how.set.host : how.set.guest, side);
        s.suit = SuitFor(s.model, host ? how.set.host_suit : how.set.guest_suit);
        s.start = how.set.load ? "continue" : "menu";
        s.version = how.version;
        s.max_players = kMinPlayers;
        const fs::path usual = Folder(side) / L"sandbox", sandbox = SandboxFor(Folder(side), other_ / (host ? L"local-host" : L"local-guest"));
        if (sandbox != usual) s.sandbox = sandbox;
        const fs::path file = Folder(side) / L"st2.ini";
        Ini ini = Ini::Parse(ReadFile(file).value_or(""));
        WriteSession(ini, s);
        ini.Set("game", "redirect", "1");               // the host too: nothing here touches the player's own files
        ini.Set("test", "fps", std::to_string(how.set.fps));
        ini.Set("local", "window", host ? "left" : "right");
        ini.Set("local", "input", host ? "host" : "guest");
        if (!WriteFile(file, ini.Text())) { error = "The settings for the two games could not be written. " + LastErrorText(); return false; }
    }
    games = {};
    if (!Launch(Role::host, error)) return false;
    guest_at_ = UnixMs() + kGuestLater;
    games[1].play = Play::starting;
    return true;
}

bool LocalTest::Launch(Role side, std::string& error) {
    const int i = side == Role::guest;
    Process& p = processes_[i];
    p.started = UnixMs();
    p.pid = StartGame(exe_, Folder(side), &p.handle);
    if (!p.pid) { error = "The game did not start. " + LastErrorText(); p = {}; return false; }
    games[i].play = Play::starting;
    return true;
}

void LocalTest::Look() {
    if (guest_at_ && !processes_[0].handle) { guest_at_ = 0; games[1] = {}; }       // the host's game ended before
    if (guest_at_ && UnixMs() >= guest_at_) {
        guest_at_ = 0;
        std::string why;
        if (!Launch(Role::guest, why)) games[1] = {Play::closed, {}, why};
    }
    for (int i = 0; i < 2; ++i) {
        Process& p = processes_[i];
        if (!p.handle) continue;
        TestGame& g = games[i];
        const std::int64_t now = UnixMs();
        if (const auto text = ReadFile(Folder(i ? Role::guest : Role::host) / L"status.json", 4u << 20))
            if (LiveView v = ReadStatus(*text, i ? "Guest" : "Host", now); v.valid && v.time >= p.started) { g.live = std::move(v); g.play = Play::running; }
        DWORD code = 0;
        if (WaitForSingleObject(p.handle, 0) != WAIT_OBJECT_0) continue;
        GetExitCodeProcess(p.handle, &code);
        if (g.live.state == "failed" && !g.live.problems.empty()) g.why = g.live.problems[0].title + ".";
        else if (code) g.why = "It ended with the code " + std::to_string(code) + ".";
        g.play = Play::closed;
        Forget(i);
    }
}

void LocalTest::Close() {
    guest_at_ = 0;
    for (int i = 0; i < 2; ++i) {
        if (processes_[i].handle) {
            TerminateProcess(processes_[i].handle, 0);          // on copies: there is nothing to lose
            WaitForSingleObject(processes_[i].handle, 5000);
        }
        Forget(i);
        if (games[i].play != Play::idle) games[i] = {Play::closed, {}, ""};
    }
}

bool LocalTest::Reset(std::string& error) {
    if (Running()) { error = "Close both games first."; return false; }
    for (const Role side : {Role::host, Role::guest}) {
        const fs::path sandbox = SandboxFor(Folder(side), other_ / (side == Role::host ? L"local-host" : L"local-guest"));
        std::error_code ec;
        fs::remove_all(LongPath(sandbox), ec);
        if (ec) { SetLastError(static_cast<DWORD>(ec.value())); error = "The copies could not be deleted. " + LastErrorText(); return false; }
    }
    games = {};
    return true;
}

} // namespace st2
