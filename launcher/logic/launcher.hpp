#pragma once
// Everything the launcher knows and does, without a window. The pages (ui/) draw `s` and call the functions.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "install.hpp"
#include "session.hpp"
#include "status.hpp"
#include "steam.hpp"
#include "system.hpp"

namespace st2 {

enum class Fix { none, start_steam, pick_game };
// Something that is in the way of playing, or good to know before.
struct Notice {
    Tone tone = Tone::bad;
    std::string title, text;
    Fix fix = Fix::none;
    std::string button;
    bool blocks = true;
};

enum class Play { idle, starting, running, closed };
enum class Begin { game_save, last_session, session_before, menu };      // what a host's game starts with

struct State {
    std::string version;
    Settings set;
    Game game;
    Steam steam;
    bool files_ok = true;               // winhttp.dll and st2.dll are beside the launcher
    bool game_runs_alone = false;       // the game runs, but we did not start it
    std::vector<LanAddress> lan;
    Saves saves;
    std::optional<Begin> begin;         // chosen on the Host page for the next start; else the newest save there is, or the menu
    Play play = Play::idle;
    Role role = Role::host;             // of the running or last game
    LiveView live;
    std::string live_code;              // the code of the running host session
    std::vector<Problem> after;         // why the last game ended, when that is worth a word
};
std::vector<Notice> Notices(const State& s);
// What the next start as host begins with, and how st2.ini says it.
Begin HowToBegin(const State& s);
std::string StartValue(const State& s);
// The address in the host's code: SteamID64 or ip:port. Empty: not known.
std::string HostAddress(const State& s);
std::string HostCode(const State& s);

struct Folders {
    fs::path own;                       // the launcher, winhttp.dll, st2.dll
    fs::path instance;                  // ST2_DIR
    fs::path documents;
};

enum class Started { yes, no, foreign_dll };   // foreign_dll: ask the player, then start again with replace_foreign

class Launcher {
public:
    Launcher(Folders folders, std::string version);

    State s;
    const Folders& folders() const { return dirs_; }
    std::uint32_t pid() const { return pid_; }          // the game that was started; 0: none

    void LookAround();                                  // Steam, the game, the files: at start and every few seconds
    void ReadLive();                                    // the running game: every second
    void Save() { if (!dirs_.instance.empty()) SaveSettings(dirs_.instance / L"launcher.ini", s.set); }
    void NewCode();
    bool PickGame(const fs::path& picked);              // false: no game there
    // Judges by `s` as it is: LookAround first.
    Started Start(Role role, const JoinCode& code, bool replace_foreign, std::string& error);
    bool Remove(std::string& error);
    fs::path Report();

private:
    std::string About() const;
    Folders dirs_;
    std::uint32_t pid_ = 0;                             // what we started
    std::int64_t started_ = 0, seen_alive_ = 0;         // unix ms
};
std::int64_t UnixMs();

} // namespace st2
