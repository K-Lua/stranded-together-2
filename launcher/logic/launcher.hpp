#pragma once
// Everything the launcher knows and does, without a window. The pages (ui/) draw `s` and call the functions.
#include <functional>
#include <future>
#include <string>
#include <vector>

#include "backup.hpp"
#include "localtest.hpp"
#include "modfile.hpp"
#include "session.hpp"
#include "status.hpp"
#include "steam.hpp"
#include "system.hpp"

namespace st2 {

enum class Fix { none, start_steam, open_folder };
// Something that is in the way of playing, or good to know before.
struct Notice {
    Tone tone = Tone::bad;
    std::string title, text;
    Fix fix = Fix::none;
    std::string button;
    bool blocks = true;
};

struct State {
    std::string version;
    Settings set;
    bool placed = true;                 // the launcher lies in the game's folder
    fs::path elsewhere;                 // when it does not: where Steam has the game, if that is known
    bool writable = true;               // the mod's folder in there
    ModDll mod{ModFile::ours, ""};      // the winhttp.dll beside the launcher
    Game game;
    Steam steam;
    bool game_runs_alone = false;       // the game runs, but we did not start it
    bool test_runs = false;             // the test with two windows
    std::vector<LanAddress> lan;
    Saves saves;
    Backup backup;
    bool copying = false;               // a copy is being made right now
    std::string begin;                  // a Save::start chosen on the Host page, for the next start only: after that it is the menu again
    Play play = Play::idle;
    Role role = Role::host;             // of the running or last game
    LiveView live;
    std::string live_code;              // the code of the running host session
    std::vector<Problem> after;         // why the last game ended, when that is worth a word
};
std::vector<Notice> Notices(const State& s);
// What the next start as host begins with, as st2.ini says it: the save that was chosen while it is there, else "menu".
std::string StartValue(const State& s);
// The address in the host's code: SteamID64 or ip:port. Empty: not known.
std::string HostAddress(const State& s);
std::string HostCode(const State& s);

struct Folders {
    fs::path own;                       // the launcher and winhttp.dll: the game's folder
    fs::path instance;                  // ST2_DIR: stranded_together_2 in it
    fs::path documents;
    fs::path old;                       // where 0.1.0 kept its files
};

class Launcher {
public:
    Launcher(Folders folders, std::string version);

    State s;
    LocalTest test;
    const Folders& folders() const { return dirs_; }
    fs::path BackupFolder() const { return dirs_.instance / L"backups"; }
    std::uint32_t pid() const { return pid_; }          // the game that was started; 0: none

    void LookAround();                                  // Steam, the game, the files: at start and every few seconds
    void ReadLive();                                    // the running games: every second
    void Save();
    void NewCode();

    // A host plays on his own saves: they are copied first, beside the window, because OneDrive may have to fetch them.
    void StartBackup();
    bool BackupDone(std::string& error);                // true once, when it has ended; `error` is empty when all is well

    // Judges by `s` as it is: LookAround first. alone: a host whom nobody can join, for looking for faults. False: `error` says why.
    bool Start(Role role, const JoinCode& code, std::string& error, bool alone = false);
    bool StartTest(std::string& error);
    void CloseTest() { test.Close(); s.test_runs = false; }
    std::string LogTail(const fs::path& instance) const;
    fs::path Report();

private:
    void Open();
    std::string About() const;
    Folders dirs_;
    bool open_ = false;                                 // the settings were read, and could be written
    std::future<std::string> backup_;
    std::uint32_t pid_ = 0;                             // what we started
    std::int64_t started_ = 0, seen_alive_ = 0;         // unix ms
};

} // namespace st2
