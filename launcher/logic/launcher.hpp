// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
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
#include "update.hpp"

namespace st2 {

enum class Fix { none, start_steam, open_folder, look, update };         // look: for a new version. update: one is on its way, its own card shows it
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
    std::string takeover;               // why the sessions of 0.1.0 could not be taken over; empty: nothing is left to do
    bool alone_here = false;            // when not placed: winhttp.dll is not beside the launcher, as when it was opened inside the zip
    bool test_runs = false;             // the test with two windows
    std::vector<LanAddress> lan;
    Saves saves;
    Backup backup;
    bool copying = false;               // a copy is being made right now
    int copy_done = 0, copy_total = 0;  // its files; total 0: still looking
    bool copy_stopping = false;         // told to stop, the file it is at has to end first
    std::string begin;                  // a Save::start chosen on the Host page, for the next start only: after that it is the menu again
    Play play = Play::idle;
    Role role = Role::host;             // of the running or last game
    LiveView live;
    std::string live_code;              // the code of the running host session
    std::vector<Problem> after;         // why the last game ended, when that is worth a word
    UpdateView update;
    bool Updating() const { return update.step >= UpdateStep::loading; }
    bool Installing() const { return update.step >= UpdateStep::installing; }          // the program files are being moved
};
std::vector<Notice> Notices(const State& s);
// Why no new version can be put in place right now; empty: it can.
std::string WhyNoUpdate(const State& s);
// What the next start as host begins with, as st2.ini says it: the save that was chosen while it is there, else "menu".
std::string StartValue(const State& s);
// The address in the host's code: SteamID64 or ip:port. Empty: not known, or the chosen one of this PC is not there.
std::string HostAddress(const State& s);
std::string HostCode(const State& s);
// In LAN mode: the address that was chosen in the settings, when this PC does not have it right now; else empty.
std::string MissingAddress(const State& s);

struct Folders {
    fs::path own;                       // the launcher and winhttp.dll: the game's folder
    fs::path instance;                  // ST2_DIR: stranded_together_2 in it
    fs::path documents;
    fs::path old;                       // where 0.1.0 kept its files
};

class Launcher {
public:
    Launcher(Folders folders, std::string version, std::shared_ptr<Http> http = SystemHttp(), Source releases = GitHub());
    ~Launcher() { StopBackup(); }                       // a copy that goes on would keep the program running without a window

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
    void StopBackup();                                  // after the file it is at
    bool BackupDone(std::string& error);                // true once, when it has ended; `error` is empty when all is well or it was stopped

    // Judges by `s` as it is: LookAround first. alone: a host whom nobody can join, for looking for faults. False: `error` says why.
    bool Start(Role role, const JoinCode& code, std::string& error, bool alone = false);
    bool StartTest(std::string& error);
    void CloseTest() { test.Close(); s.test_runs = false; }
    std::string LogTail(const fs::path& instance) const;
    fs::path Report();

    // After the first picture: says how the last update ended, clears up after it, and looks for a new version, when that is switched on.
    void Begin(Recovered last);
    void LookForUpdate(const std::string& wanted = "");
    void Update(const std::string& version);
    void CancelUpdate();
    void SeenUpdate();                                  // the player knows that he has the new version
    // Every round of the window. `free`: no dialog and no question is open, so the files may be moved now.
    void ReadUpdate(bool free);
    AskGame ask_game;                                   // whether DS2.exe runs; asked from another thread too
    int back_ms = 15000;
    int sign_ms = 60000;

private:
    void Open();
    std::string About() const;
    Folders dirs_;
    bool open_ = false;                                 // the settings were read, and could be written
    std::shared_ptr<BackupWatch> watch_;                // of the copy that is being made
    std::future<std::string> backup_;
    std::uint32_t pid_ = 0;                             // what we started
    std::int64_t started_ = 0, seen_alive_ = 0;         // unix ms
    Updater updater_;
};

} // namespace st2
