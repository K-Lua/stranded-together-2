// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "launcher.hpp"
#include "../../native/mod/session_file.hpp"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <thread>

#include "report.hpp"

namespace st2 {
namespace {
constexpr wchar_t kStatus[] = L"status.json";

std::string Stamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char b[32];
    snprintf(b, sizeof b, "%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return b;
}
// A crash leaves a file in crash\ that is newer than the start of the game.
bool CrashedSince(const fs::path& instance, std::int64_t since) {
    const auto oldest = fs::file_time_type::clock::now() - std::chrono::milliseconds(UnixMs() - since);
    for (const fs::path& p : FilesIn(instance / L"crash")) {
        std::error_code ec;
        if (const auto t = fs::last_write_time(p, ec); !ec && t >= oldest) return true;
    }
    return false;
}
// 0.1.0 kept its files in %LOCALAPPDATA%. They are copied once; the old ones stay. launcher.ini comes last: when it is there, all is.
// Empty: nothing is left to do, else why a file could not be copied.
std::string TakeOver(const fs::path& old, const fs::path& instance) {
    std::error_code ec;
    if (fs::exists(instance / L"launcher.ini", ec) || !fs::exists(old / L"launcher.ini", ec)) return "";
    std::vector<std::pair<fs::path, fs::path>> files;
    for (int n = 0; n < kept::kOldFiles; ++n) files.emplace_back(kept::PathOf(old / kept::kFolder, 0, n, true), kept::PathOf(instance / kept::kFolder, 0, n, true));
    for (const wchar_t* name : {L"st2.ini", L"launcher.ini"}) files.emplace_back(old / name, instance / name);
    fs::create_directories(instance / kept::kFolder, ec);
    for (const auto& [from, to] : files) {
        std::error_code failed;
        if (!fs::exists(from, failed)) continue;
        fs::copy_file(from, to, fs::copy_options::skip_existing, failed);
        if (!failed) continue;
        SetLastError(static_cast<DWORD>(failed.value()));
        return "\"" + PathText(from.filename()) + "\" could not be copied. " + LastErrorText();
    }
    return "";
}
}  // namespace

std::string HostAddress(const State& s) {
    if (!s.set.lan) return s.steam.logged_in && s.steam.account.id ? std::to_string(s.steam.account.id) : "";
    for (const LanAddress& a : s.lan) if (a.ip == s.set.lan_address) return a.ip + ":" + std::to_string(s.set.port);
    return s.lan.empty() || !s.set.lan_address.empty() ? "" : s.lan[0].ip + ":" + std::to_string(s.set.port);     // never another one than he chose
}
std::string MissingAddress(const State& s) {
    return s.set.lan && !s.set.lan_address.empty() && std::ranges::none_of(s.lan, [&](const LanAddress& a) { return a.ip == s.set.lan_address; }) ? s.set.lan_address : "";
}
std::string HostCode(const State& s) { return HostCode(s.set.host_secret, HostAddress(s), s.version); }

std::string StartValue(const State& s) {
    return std::ranges::any_of(s.saves.all, [&](const Save& x) { return x.start == s.begin; }) ? s.begin : "menu";
}

std::vector<Notice> Notices(const State& s) {
    std::vector<Notice> n;
    if (!s.placed) return {{Tone::bad, "Put these files into the game's folder", "StrandedTogether2.exe has to lie beside DS2.exe."}};
    if (s.update.step == UpdateStep::stuck) return {{Tone::bad, "Not all files are back after the update", "See above for what to do.", Fix::update}};
    if (s.Updating()) return {{Tone::busy, "Version " + s.update.version + " is on its way", "The launcher starts again by itself when it is in place.", Fix::update}};
    const auto folder = [&](std::string title, std::string text) { n.push_back({Tone::bad, std::move(title), std::move(text), Fix::open_folder, "Open the folder"}); };
    switch (s.mod.what) {
    case ModFile::ours: break;
    case ModFile::missing:
        folder("winhttp.dll is missing", "The mod itself is in this file. Extract the whole zip into the game's folder again. If the file disappears again, a virus scanner may have taken it: README.txt in the folder stranded_together_2 has more about that.");
        break;
    case ModFile::other_version:
        folder("winhttp.dll is from another version of the mod", "It has version " + s.mod.version + ", the launcher has " + s.version + ". Extract the whole zip into the game's folder again and let Windows replace the files.");
        break;
    case ModFile::foreign:
        folder("Another mod's winhttp.dll is in the game's folder", "Only one file of that name can be there. Move it somewhere else, then extract winhttp.dll from the zip of Stranded Together 2 again.");
        break;
    case ModFile::unreadable:
        folder("winhttp.dll cannot be opened", "Another program holds it, or a virus scanner has blocked it. Close the game and wait a moment. README.txt in the folder stranded_together_2 has more about virus scanners.");
        break;
    }
    if (!s.takeover.empty())
        n.push_back({Tone::bad, "Your sessions from version 0.1.0 could not be taken over", s.takeover + " They are in %LOCALAPPDATA%\\StrandedTogether2. Make room on the game's drive; the launcher tries again by itself."});
    else if (!s.writable)
        folder("The game's folder cannot be written to", "The mod keeps its settings, logs and copies of your saves in stranded_together_2 there. Check that your Windows account may write in this folder and that the disk is not full.");
    if (!s.steam.running)
        n.push_back({Tone::bad, "Steam is not running", "The game needs it. Start Steam and log in; this message goes away by itself.", Fix::start_steam, "Start Steam"});
    else if (!s.steam.logged_in)
        n.push_back({Tone::bad, "You are not logged in to Steam", "Log in to Steam; this message goes away by itself.", Fix::start_steam, "Show Steam"});
    if (s.test_runs) n.push_back({Tone::bad, "The local test is running", "Close both games on the Debug page first."});
    else if (s.game_runs_alone) n.push_back({Tone::bad, "The game is already running", "Close it, then use the button below."});
    if (!s.game.dir.empty() && s.game.updating)
        n.push_back({Tone::warn, "Steam has an update for the game", "Let Steam finish it first: everyone who plays together needs the same version of the game.", Fix::none, "", false});
    else if (!s.game.dir.empty() && s.game.build.empty())
        n.push_back({Tone::warn, "The version of your game is not known", "Steam's information about it could not be read. If the mod does not fit, it says so and stays off.", Fix::none, "", false});
    else if (!s.game.dir.empty() && s.game.build != kKnownBuild)
        n.push_back({Tone::warn, "The mod does not know this version of the game",
                     std::string("It was made for build ") + kKnownBuild + ", yours is " + s.game.build + ". You can try: parts that do not fit stay off.", Fix::look, "Look for an update", false});
    return n;
}

std::string WhyNoUpdate(const State& s) {
    if (!s.placed) return "The launcher does not lie in the game's folder.";
    if (s.play == Play::starting || s.play == Play::running || s.game_runs_alone || s.test_runs) return "Close the game first.";
    if (s.copying) return "Your saves are being copied right now.";
    if (s.mod.what == ModFile::foreign) return "The winhttp.dll in the game's folder is another mod's.";
    if (s.mod.what == ModFile::unreadable) return "winhttp.dll in the game's folder cannot be opened.";
    if (!s.writable) return "The game's folder cannot be written to.";
    return "";
}

Launcher::Launcher(Folders folders, std::string version, std::shared_ptr<Http> http, Source releases)
    : test(folders.instance / L"local", folders.old), dirs_(std::move(folders)), updater_(std::move(http), std::move(releases), version, dirs_.instance) {
    ask_game = [] { const auto runs = ProgramRuns(kGameExe); return !runs ? GameCheck::unknown : *runs ? GameCheck::runs : GameCheck::closed; };
    s.version = std::move(version);
    s.placed = !GameAt(dirs_.own).dir.empty();
    s.set.host_secret = NewSecret(RandomBytes);
    if (s.placed) Open();
}

// Nothing is written outside the game's folder, and nothing at all as long as the launcher is somewhere else.
void Launcher::Open() {
    s.takeover = TakeOver(dirs_.old, dirs_.instance);
    if (!s.takeover.empty()) { s.writable = true; return; }       // a launcher.ini of ours would end the trying
    const std::string made = s.set.host_secret;
    s.set = LoadSettings(dirs_.instance / L"launcher.ini");
    if (s.set.host_secret.empty()) s.set.host_secret = made;
    s.role = s.set.role;
    open_ = s.writable = SaveSettings(dirs_.instance / L"launcher.ini", s.set);
}

void Launcher::Save() {
    if (open_) SaveSettings(dirs_.instance / L"launcher.ini", s.set);
}

void Launcher::LookAround() {
    s.steam = ReadSteam();
    s.game = GameAt(dirs_.own);
    s.placed = !s.game.dir.empty();
    s.elsewhere = s.placed ? fs::path() : FindGame(s.steam.dir).dir;
    s.alone_here = !s.placed && ReadModDll(dirs_.own / L"winhttp.dll", s.version).what == ModFile::missing;
    if (!s.placed) return;
    if (!open_) Open();
    if (s.update.step < UpdateStep::stuck) s.mod = ReadModDll(dirs_.own / L"winhttp.dll", s.version);        // else the file is just being moved
    s.lan = LanAddresses();
    s.saves = FindSaves(dirs_.documents, dirs_.instance, s.steam.account.id, &s.saves);
    s.backup = NewestBackup(BackupFolder());
    s.game_runs_alone = s.play != Play::starting && s.play != Play::running && ask_game() == GameCheck::runs;
}

void Launcher::ReadLive() {
    test.Look();
    s.test_runs = test.Running();
    const std::int64_t now = UnixMs();
    LiveView v;
    if (const auto text = ReadFile(dirs_.instance / kStatus, 4u << 20)) v = ReadStatus(*text, s.set.name.empty() ? s.steam.account.name : s.set.name, now);
    if (v.time < started_) v = {};                      // from an earlier game
    // Steam may restart the game as another process: the status then has the new number.
    const bool alive = ProcessRuns(pid_, s.game.exe) || (v.valid && ProcessRuns(v.pid, s.game.exe));
    if (alive) {
        if (s.play == Play::idle || s.play == Play::closed) {           // the launcher was opened while the game ran
            started_ = 0;
            const Ini ini = Ini::Parse(ReadFile(dirs_.instance / L"st2.ini").value_or(""));
            State then = s;                                             // the settings may have changed since the start
            then.set.host_secret = ini.Get("session", "secret");
            then.set.lan = ini.Get("session", "transport") == "udp";
            then.set.port = std::atoi(ini.Get("session", "port").c_str());
            s.live_code = v.role == Role::host && ini.Get("session", "loopback") != "1" ? HostCode(then) : "";
        }
        s.after.clear();
        s.play = v.valid ? Play::running : Play::starting;
        s.game_runs_alone = false;
        seen_alive_ = now;
        if (v.valid) { s.live = v; s.role = v.role; }
        if (!v.valid && started_ && now - started_ > 90000)
            s.after = {{Tone::warn, "The mod has not reported from the game yet",
                s.game.build == kKnownBuild ? "If the game's menu is there and nothing changes here, the mod did not load. Close the game, start it from here again, and make a problem report if it stays like this."
                                            : "Your version of the game is new to the mod, so the mod probably stayed off. Close the game; a newer version of the mod may help.", s.game.build != kKnownBuild}};
        return;
    }
    if (s.play != Play::starting && s.play != Play::running) return;
    if (now - seen_alive_ < 5000 && s.play == Play::starting) return;   // between two processes
    const bool early = s.play == Play::starting;
    s.play = Play::closed;
    pid_ = 0;
    s.after.clear();
    if (CrashedSince(dirs_.instance, started_ ? started_ : seen_alive_ - 60000))
        s.after.push_back({Tone::bad, "The game crashed", "Your saves are still there. Please make a problem report, so that this can be fixed."});
    else if (early)
        s.after.push_back({Tone::warn, "The game closed before the mod was ready", "Try once more. If it happens again, start the game from Steam one time to see whether it works without the mod."});
}

void Launcher::NewCode() {
    s.set.host_secret = NewSecret(RandomBytes);
    Save();
}

void Launcher::StartBackup() {
    s.copying = true;
    s.copy_done = s.copy_total = 0;
    s.copy_stopping = false;
    watch_ = std::make_shared<BackupWatch>();
    backup_ = std::async(std::launch::async, [from = dirs_.documents / kDocumentsGame, to = BackupFolder(), watch = watch_] {
        std::string error;
        BackUp(from, to, error, watch.get());
        return error;
    });
}
void Launcher::StopBackup() {
    if (!watch_) return;
    watch_->stop = true;
    s.copy_stopping = s.copying;
}
bool Launcher::BackupDone(std::string& error) {
    if (!backup_.valid()) return false;
    s.copy_done = watch_->done;
    s.copy_total = watch_->total;
    if (backup_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    error = backup_.get();
    s.copying = s.copy_stopping = false;
    s.backup = NewestBackup(BackupFolder());
    return true;
}

bool Launcher::Start(Role role, const JoinCode& code, std::string& error, bool alone) {
    error.clear();
    for (const Notice& n : Notices(s)) if (n.blocks) { error = n.title + ". " + n.text; return false; }
    const std::string own_code = alone ? "" : HostCode(s);
    if (role == Role::host && !alone && own_code.empty()) {
        error = !MissingAddress(s).empty() ? "The address you chose, " + MissingAddress(s) + ", is not there right now. Start the VPN or choose another one in Settings."
                : s.set.lan                ? "This PC has no network address, so nobody could join. Connect it to the network first."
                                           : "Your Steam account could not be read. Restart Steam, then try again.";
        return false;
    }
    Session session;
    session.role = role;
    session.code = role == Role::guest ? code : JoinCode{s.set.host_secret, "", ""};
    session.lan = s.set.lan || alone;
    session.loopback = alone;
    session.port = s.set.port;
    session.name = s.set.name;
    session.model = CharacterFor(s.set.character, role);
    session.suit = SuitFor(session.model, s.set.suit);
    session.start = StartValue(s);
    session.version = s.version;
    session.max_players = s.set.max_players;
    if (role == Role::guest) {
        const fs::path usual = dirs_.instance / L"sandbox", sandbox = SandboxFor(dirs_.instance, dirs_.old / L"sandbox");
        if (sandbox != usual) session.sandbox = sandbox;
        CopyGuestOptions(dirs_.documents, sandbox, s.steam.account.id);
    }
    const fs::path file = dirs_.instance / L"st2.ini";
    Ini ini = Ini::Parse(ReadFile(file).value_or(""));
    WriteSession(ini, session);
    if (!WriteFile(file, ini.Text())) { error = "The settings for the game could not be written. " + LastErrorText(); return false; }

    started_ = seen_alive_ = UnixMs();
    pid_ = StartGame(s.game.exe, dirs_.instance);
    if (!pid_) { error = "The game did not start. " + LastErrorText(); return false; }
    s.play = Play::starting;
    s.role = role;
    s.live = {};
    s.after.clear();
    s.live_code = role == Role::host ? own_code : "";
    s.begin.clear();
    s.set.role = role;
    if (role == Role::guest) s.set.join_code = FormatCode(code);
    Save();
    return true;
}

bool Launcher::StartTest(std::string& error) {
    error.clear();
    for (const Notice& n : Notices(s)) if (n.blocks) { error = n.title + ". " + n.text; return false; }
    if (!test.Start({s.game.exe, dirs_.documents, s.steam.account.id, s.version, s.set.test}, error)) return false;
    s.test_runs = true;
    return true;
}

std::string Launcher::LogTail(const fs::path& instance) const { return ReadTail(instance / L"st2.log", 12u << 10).value_or(""); }

std::string Launcher::About() const {
    std::string t = "Stranded Together 2, version " + s.version + "\n";
    t += "Game build " + (s.game.build.empty() ? "unknown" : s.game.build) + (s.game.updating ? " (Steam has an update)" : "") + ", the mod knows " + kKnownBuild + "\n";
    t += "Game folder " + PathText(s.game.dir) + "\n";
    const ModFile m = s.mod.what;
    t += "winhttp.dll: " + (m == ModFile::missing ? "none" : m == ModFile::ours ? "ours" : m == ModFile::other_version ? "ours, version " + s.mod.version : m == ModFile::foreign ? "somebody else's" : std::string("cannot be read")) + "\n";
    t += std::string("Connection: ") + (s.set.lan ? "LAN" : "Steam") + ", players up to " + std::to_string(s.set.max_players) + ", character " + (s.set.character.empty() ? "not picked" : s.set.character) + "\n";
    t += "Update check: " + std::string(s.set.update_check ? "on" : "off") + (s.update.error.empty() ? "" : ", last update: " + s.update.error) + "\n";
    for (const Notice& n : Notices(s)) t += "Notice: " + n.title + "\n";
    for (const Problem& p : s.live.problems) t += "Problem: " + p.title + " | " + p.advice + "\n";
    for (const Problem& p : s.after) t += "Problem: " + p.title + "\n";
    return t;
}

void Launcher::Begin(Recovered last) {
    if (last == Recovered::finished) s.update.updated_to = s.version;
    if (last == Recovered::undone)
        s.update.error = s.mod.what == ModFile::missing || s.mod.what == ModFile::other_version
            ? "The last update was interrupted. The launcher is back, but winhttp.dll is not that of your version. Extract the zip of version " + s.version + " into the game's folder again."
            : "The last update was interrupted. Your version was put back.";
    if (last == Recovered::stuck) s.update.error = "The last update was interrupted, and not all files are back yet. Close the game and other programs that may use them, then start the launcher again.";
    if (last != Recovered::nothing)
        UpdateLog(dirs_.instance, s.version + " starts: the last update is " + (last == Recovered::finished ? "done" : last == Recovered::undone ? "undone" : last == Recovered::foreign ? "neither version's" : "stuck"));
    updater_.Begin(s.update);
    if (!s.placed) return;
    // The program that was replaced may still be ending. What cannot be deleted now is deleted at a later start.
    std::thread([own = dirs_.own, instance = dirs_.instance, version = s.version] {
        UpdateFolder left(own, instance);
        left.patience_ms = 10000;
        left.CleanUp(version);
    }).detach();
    if (s.set.update_check) LookForUpdate();
}
void Launcher::LookForUpdate(const std::string& wanted) {
    if (!s.placed) return;
    updater_.Look(wanted);
    ReadUpdate(false);
}
void Launcher::Update(const std::string& version) {
    if (!s.placed || s.Updating()) return;
    updater_.sign_ms = sign_ms;
    updater_.back_ms = back_ms;
    updater_.Load(version, dirs_.own, ask_game);
    ReadUpdate(false);
}
void Launcher::CancelUpdate() {
    updater_.Cancel();
    ReadUpdate(false);
}
void Launcher::SeenUpdate() {
    updater_.Seen();
    ReadUpdate(false);
    s.update.updated_to.clear();
}
void Launcher::ReadUpdate(bool free) {
    if (!updater_.used()) return;
    s.update = updater_.View();
    if (s.update.step != UpdateStep::ready || !free) return;
    LookAround();
    if (const std::string why = WhyNoUpdate(s); !why.empty()) updater_.Stop(why);
    else {
        Save();                                         // the new launcher reads it
        updater_.Go();
    }
    s.update = updater_.View();
}

fs::path Launcher::Report() {
    JoinCode friends;
    ParseCode(s.set.join_code, friends);
    std::vector<ReportFolder> from{{"", dirs_.instance}};
    if (s.set.debug) for (const Role side : {Role::host, Role::guest}) from.push_back({side == Role::host ? "test-host/" : "test-guest/", test.Folder(side)});
    return MakeReport(from, About(), {s.set.host_secret, friends.secret}, Stamp());
}

} // namespace st2
