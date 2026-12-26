#include "launcher.hpp"

#include <windows.h>

#include <chrono>
#include <cstdio>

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
}  // namespace

std::int64_t UnixMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string HostAddress(const State& s) {
    if (!s.set.lan) return s.steam.account.id ? std::to_string(s.steam.account.id) : "";
    for (const LanAddress& a : s.lan) if (a.ip == s.set.lan_address) return a.ip + ":" + std::to_string(s.set.port);
    return s.lan.empty() ? "" : s.lan[0].ip + ":" + std::to_string(s.set.port);
}
std::string HostCode(const State& s) { return HostCode(s.set.host_secret, HostAddress(s), s.version); }

Begin HowToBegin(const State& s) {
    if (s.begin == Begin::last_session && s.saves.last >= 0) return Begin::last_session;
    if (s.begin == Begin::session_before && s.saves.before >= 0) return Begin::session_before;
    if (!s.set.continue_save) return Begin::menu;
    return !s.begin && s.saves.newer() ? Begin::last_session : Begin::game_save;
}
std::string StartValue(const State& s) {
    switch (HowToBegin(s)) {
    case Begin::last_session: return "session:" + std::to_string(s.saves.last);
    case Begin::session_before: return "session:" + std::to_string(s.saves.before);
    case Begin::menu: return "menu";
    default: return "continue";
    }
}

std::vector<Notice> Notices(const State& s) {
    std::vector<Notice> n;
    if (!s.files_ok)
        n.push_back({Tone::bad, "Some files of the mod are missing",
                     "winhttp.dll and st2.dll belong in the same folder as StrandedTogether2.exe. Extract the whole zip again. If they disappear again, look into your virus scanner's quarantine."});
    if (s.game.dir.empty())
        n.push_back({Tone::bad, "Death Stranding 2 was not found",
                     "Steam does not have it installed on this PC, or it is somewhere unusual. You can show the launcher where it is.", Fix::pick_game, "Choose the folder"});
    if (!s.steam.running)
        n.push_back({Tone::bad, "Steam is not running", "The game needs it. Start Steam and log in; this message goes away by itself.", Fix::start_steam, "Start Steam"});
    else if (!s.steam.logged_in)
        n.push_back({Tone::bad, "You are not logged in to Steam", "Log in to Steam; this message goes away by itself.", Fix::start_steam, "Show Steam"});
    if (s.game_runs_alone)
        n.push_back({Tone::bad, "The game is already running", "It was not started from here. Close it, then use the button below."});
    if (!s.game.dir.empty() && s.game.updating)
        n.push_back({Tone::warn, "Steam has an update for the game", "Let Steam finish it first: everyone who plays together needs the same version of the game.", Fix::none, "", false});
    else if (!s.game.dir.empty() && s.game.build.empty())
        n.push_back({Tone::warn, "The version of your game is not known", "Steam's information about it could not be read. If the mod does not fit, it says so and stays off.", Fix::none, "", false});
    else if (!s.game.dir.empty() && s.game.build != kKnownBuild)
        n.push_back({Tone::warn, "The mod does not know this version of the game",
                     std::string("It was made for build ") + kKnownBuild + ", yours is " + s.game.build + ". You can try: parts that do not fit stay off. Look for a newer version of the mod.", Fix::none, "", false});
    return n;
}

Launcher::Launcher(Folders folders, std::string version) : dirs_(std::move(folders)) {
    s.version = std::move(version);
    s.set = LoadSettings(dirs_.instance / L"launcher.ini");
    if (s.set.host_secret.empty()) {
        s.set.host_secret = NewSecret(RandomBytes);
        Save();
    }
    s.role = s.set.role;
}

void Launcher::LookAround() {
    s.steam = ReadSteam();
    std::error_code ec;
    s.files_ok = fs::exists(dirs_.own / L"winhttp.dll", ec) && fs::exists(dirs_.own / L"st2.dll", ec);
    s.game = s.set.game_dir.empty() ? Game() : GameAt(s.set.game_dir);
    if (s.game.dir.empty()) s.game = FindGame(s.steam.dir);
    s.lan = LanAddresses();
    s.saves = s.steam.account.id ? FindSaves(dirs_.documents, dirs_.instance, s.steam.account.id) : Saves{};
    s.game_runs_alone = s.play != Play::starting && s.play != Play::running && FindProcess(kGameExe) != 0;
}

void Launcher::ReadLive() {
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
            s.live_code = v.role == Role::host ? HostCode(then) : "";
        }
        s.after.clear();
        s.play = v.valid ? Play::running : Play::starting;
        s.game_runs_alone = false;
        seen_alive_ = now;
        if (v.valid) { s.live = v; s.role = v.role; }
        if (!v.valid && started_ && now - started_ > 90000)
            s.after = {{Tone::warn, "The mod has not reported from the game yet",
                s.game.build == kKnownBuild ? "If the game's menu is there and nothing changes here, the mod did not load. Close the game, start it from here again, and make a problem report if it stays like this."
                                            : "Your version of the game is new to the mod, so the mod probably stayed off. Close the game and look for a newer version of the mod."}};
        return;
    }
    if (s.play != Play::starting && s.play != Play::running) return;
    if (now - seen_alive_ < 5000 && s.play == Play::starting) return;   // between two processes
    const bool early = s.play == Play::starting;
    s.play = Play::closed;
    pid_ = 0;
    s.after.clear();
    if (CrashedSince(dirs_.instance, started_ ? started_ : seen_alive_ - 60000))
        s.after.push_back({Tone::bad, "The game crashed", "Your last save is still there: the Host page offers the newest one. Please make a problem report, so that this can be fixed."});
    else if (early)
        s.after.push_back({Tone::warn, "The game closed before the mod was ready", "Try once more. If it happens again, start the game from Steam one time to see whether it works without the mod."});
}

void Launcher::NewCode() {
    s.set.host_secret = NewSecret(RandomBytes);
    Save();
}

bool Launcher::PickGame(const fs::path& picked) {
    const Game g = GameAt(picked);
    if (g.dir.empty()) return false;
    s.set.game_dir = g.dir;
    s.game = g;
    Save();
    return true;
}

Started Launcher::Start(Role role, const JoinCode& code, bool replace_foreign, std::string& error) {
    error.clear();
    for (const Notice& n : Notices(s)) if (n.blocks) { error = n.title + ". " + n.text; return Started::no; }
    const std::string own_code = HostCode(s);
    if (role == Role::host && own_code.empty()) {
        error = s.set.lan ? "This PC has no network address, so nobody could join. Connect it to the network first." : "Your Steam account could not be read. Restart Steam, then try again.";
        return Started::no;
    }
    const fs::path dll = dirs_.instance / L"st2.dll";       // also where an accepted Steam invitation looks for it
    if (!CopyIfDifferent(dirs_.own / L"st2.dll", dll)) { error = "The mod's st2.dll could not be copied. " + LastErrorText(); return Started::no; }
    if (!replace_foreign && CheckModFile(dirs_.own / L"winhttp.dll", s.game.dir) == ModFile::foreign) return Started::foreign_dll;
    if (!Install(dirs_.own / L"winhttp.dll", s.game.dir, replace_foreign, error)) return Started::no;

    Session session;
    session.role = role;
    session.code = role == Role::guest ? code : JoinCode{s.set.host_secret, "", ""};
    session.lan = s.set.lan;
    session.port = s.set.port;
    session.name = s.set.name;
    session.model = s.set.model;
    session.start = StartValue(s);
    session.version = s.version;
    session.max_players = s.set.max_players;
    const fs::path file = dirs_.instance / L"st2.ini";
    Ini ini = Ini::Parse(ReadFile(file).value_or(""));
    WriteSession(ini, session);
    if (!WriteFile(file, ini.Text())) { error = "The settings for the game could not be written. " + LastErrorText(); return Started::no; }
    if (role == Role::guest) CopyGuestOptions(dirs_.documents, dirs_.instance, s.steam.account.id);

    started_ = seen_alive_ = UnixMs();
    pid_ = StartProgram(s.game.exe, L"-nolauncher",
                        {{L"ST2_DIR", dirs_.instance.native()}, {L"ST2_DLL", dll.native()}, {L"SteamAppId", Wide(kAppId)}, {L"SteamGameId", Wide(kAppId)}});
    if (!pid_) { error = "The game did not start. " + LastErrorText(); return Started::no; }
    s.play = Play::starting;
    s.role = role;
    s.live = {};
    s.after.clear();
    s.live_code = role == Role::host ? own_code : "";
    s.begin.reset();                                        // the next start looks anew at which save is the newest
    s.set.role = role;
    if (role == Role::guest) s.set.join_code = FormatCode(code);
    Save();
    return Started::yes;
}

bool Launcher::Remove(std::string& error) {
    if (s.game.dir.empty()) { error = "The game was not found, so there is nothing to remove."; return false; }
    return Uninstall(s.game.dir, error);
}

std::string Launcher::About() const {
    std::string t = "Stranded Together 2, version " + s.version + "\n";
    t += "Game build " + (s.game.build.empty() ? "unknown" : s.game.build) + (s.game.updating ? " (Steam has an update)" : "") + ", the mod knows " + kKnownBuild + "\n";
    t += "Game folder " + PathText(s.game.dir) + "\n";
    const ModFile m = s.game.dir.empty() ? ModFile::missing : CheckModFile(dirs_.own / L"winhttp.dll", s.game.dir);
    t += std::string("winhttp.dll in it: ") + (m == ModFile::missing ? "none" : m == ModFile::current ? "ours" : m == ModFile::old ? "ours, another version" : "somebody else's") + "\n";
    t += std::string("Connection: ") + (s.set.lan ? "LAN" : "Steam") + ", players up to " + std::to_string(s.set.max_players) + ", model " + s.set.model + "\n";
    for (const Notice& n : Notices(s)) t += "Notice: " + n.title + "\n";
    for (const Problem& p : s.live.problems) t += "Problem: " + p.title + " | " + p.advice + "\n";
    for (const Problem& p : s.after) t += "Problem: " + p.title + "\n";
    return t;
}

fs::path Launcher::Report() {
    JoinCode friends;
    ParseCode(s.set.join_code, friends);
    return MakeReport(dirs_.instance, About(), {s.set.host_secret, friends.secret}, Stamp());
}

} // namespace st2
