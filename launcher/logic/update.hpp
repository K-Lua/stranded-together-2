// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A newer version of the mod: finding it, loading it, putting it in the place of this one, and starting it. The rules are in docs/launcher.md, "Updates".
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "http.hpp"
#include "system.hpp"
#include "update_rules.hpp"
#include "util.hpp"

namespace st2 {

enum class GameCheck { closed, runs, unknown };
using AskGame = std::function<GameCheck()>;

// ---------------------------------------------------------------- the files
enum class Recovered { nothing, finished, undone, foreign, stuck };      // stuck: not all files are back, the next start tries again

// <game>\stranded_together_2\update:  lock  new\ (what comes)  old\ (what was replaced)  journal.ini (written before the first move).
// Everything can be stopped at any point, also by a power cut: Recover then puts all back or has nothing left to do. The launcher itself moves last.
class UpdateFolder {
public:
    UpdateFolder(fs::path own, fs::path instance) : own_(std::move(own)), dir_(std::move(instance) / L"update") {}
    ~UpdateFolder() { Unlock(); }
    UpdateFolder(const UpdateFolder&) = delete;
    UpdateFolder& operator=(const UpdateFolder&) = delete;

    bool Lock(int wait_ms);                             // against another Windows user
    void Unlock();
    // Both: empty when it went well, else a sentence. Stage touches nothing of the player's. Swap that fails has put all back, but when stuck().
    std::string Stage(const ZipReader& zip, const std::string& from, const std::string& to);
    std::string Swap(const AskGame& game);
    bool Undo();
    bool stuck() const { return stuck_; }
    bool moved() const { return moved_; }               // Swap has begun to move files
    // At every start, before anything else. CleanUp takes what is left over, later: the program that was replaced may still be ending.
    Recovered Recover(const std::string& version);
    bool CleanUp(const std::string& version);

    std::function<bool(const std::string&)> before;     // tests: asked before every change on disk. False: it fails
    // Who signed a program. When the running launcher is signed, both new programs have to be signed by the same one.
    std::function<std::string(const fs::path&)> signer = Signer;
    int patience_ms = 2000;                             // how long a file may be held by somebody
    std::uint32_t number = 0;                           // Windows' error of the last failure
    std::string file;                                   // and the file it was about

private:
    struct Journal { std::string from, to; std::vector<std::string> files, added; };
    fs::path Place(const std::string& name) const { return own_ / fs::path(Wide(name)).make_preferred(); }
    fs::path Aside(const wchar_t* folder, const std::string& name) const { return dir_ / folder / fs::path(Wide(name)).filename(); }
    bool Do(const std::string& what, const std::string& name, const std::function<bool()>& act);
    bool Move(const fs::path& from, const fs::path& to, const std::string& name);
    bool CopyBack(const std::string& name);
    bool Remove(const fs::path& file);
    bool Write(const fs::path& to, const std::string& data, const std::string& name);
    bool WriteJournal();
    bool ReadJournal();                                 // false: there is none that can be read
    bool Empty(const wchar_t* folder);                  // deletes our own files in it, then the folder

    fs::path own_, dir_;
    void* lock_ = nullptr;
    Journal journal_;
    bool stuck_ = false, moved_ = false;
};

// ---------------------------------------------------------------- from the old program to the new one
// Starts the new launcher and waits for its sign. Empty: it runs and waits for us to end, else why not. `log` gets the times.
std::string StartSuccessor(const fs::path& exe, int wait_ms, std::string& log);
// The new one's side: the event that the word after --updated names, or nullptr: this is an ordinary start.
void* OpenHandover(const std::vector<std::wstring>& arguments);
// The mutex that makes this the only launcher. nullptr: another one has it, also after waiting.
void* OnlyLauncher(const wchar_t* name, int wait_ms);

// A line in <instance>\update.log: steps, versions and numbers, never a path.
void UpdateLog(const fs::path& instance, const std::string& line);

// ---------------------------------------------------------------- the work beside the window
// stuck: it did not work, and not all files are back. The thread goes on trying as long as the program runs; the window may be closed.
enum class UpdateStep { idle, looking, loading, ready, stuck, installing, restart };
struct UpdateView {
    UpdateStep step = UpdateStep::idle;
    bool looked = false, usable = true;                 // a list has come; there is a release in it that we could take
    std::vector<Release> all;
    std::string wanted;                                 // the last look was for this version; empty: just for a newer one
    std::string look_error;                             // why the last look did not work
    std::string version, error;                         // the one that is, or was to be, installed; why it is not
    float part = 0;                                     // of loading
    std::string updated_to;                             // this start is the first one of a new version
};

// The thread owns all it uses, so the program can end without waiting for a slow network. It never sees the launcher's State.
class Updater {
public:
    Updater(std::shared_ptr<Http> http, Source from, std::string own_version, fs::path instance);
    ~Updater() { Cancel(); }
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;

    void Begin(const UpdateView& last);                 // what is known at the start
    void Seen();                                        // that this is a new version
    void Look(const std::string& wanted = "");
    void Load(const std::string& version, const fs::path& own, AskGame game);    // and lays the files ready
    // At `ready` the window decides: nothing of the player's was touched until then.
    void Go();
    void Stop(const std::string& why);
    void Cancel();
    UpdateView View() const;
    bool used() const { return job_ != nullptr; }
    int sign_ms = 60000;                                // how long the new launcher has for its sign: a virus scanner may look at it first
    int back_ms = 15000;                                // how long it tries to put files back before it says so

private:
    struct Job;
    std::shared_ptr<Job> Next(UpdateStep step);
    static void RunLook(std::shared_ptr<Job> j);
    static void RunLoad(std::shared_ptr<Job> j, Release r, fs::path own, AskGame game, int sign_ms, int back_ms);

    std::shared_ptr<Http> http_;
    Source from_;
    std::string own_;
    fs::path instance_;
    std::shared_ptr<Job> job_;
};

} // namespace st2
