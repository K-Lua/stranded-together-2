// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "update.hpp"

#include <windows.h>

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "../../native/core/crypto.hpp"
#include "ini.hpp"
#include "modfile.hpp"
#include "session.hpp"
#include "system.hpp"

namespace st2 {
namespace {

bool Exists(const fs::path& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES || (GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND); }
bool Held(DWORD e) { return e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED || e == ERROR_LOCK_VIOLATION || e == ERROR_USER_MAPPED_FILE; }
int Rank(const std::string& name) { return name == kExeName ? 2 : name == kDllName; }
std::string Short(const std::string& name) { return name.substr(name.rfind('/') + 1); }

std::string Join(const std::vector<std::string>& words) {
    std::string s;
    for (const std::string& w : words) s += (s.empty() ? "" : "|") + w;
    return s;
}
std::vector<std::string> Split(const std::string& s) {
    std::vector<std::string> out;
    for (std::size_t from = 0; from < s.size();) {
        const std::size_t to = std::min(s.find('|', from), s.size());
        out.push_back(s.substr(from, to - from));
        from = to + 1;
    }
    return out;
}

std::string Digest(const std::string& data) {
    std::uint8_t d[kSha256Size];
    Sha256Digest(data.data(), data.size(), d);
    std::string s;
    for (const std::uint8_t b : d) { s += "0123456789abcdef"[b >> 4]; s += "0123456789abcdef"[b & 15]; }
    return s;
}

constexpr char kUntouched[] = " Nothing was changed.";

std::string GameText(GameCheck g) { return g == GameCheck::runs ? "Close the game first." : "Windows did not say whether the game is running. Try again."; }

std::string NetText(NetError e) {
    switch (e) {
    case NetError::offline: return "GitHub could not be reached. Check your connection.";
    case NetError::clock_or_certificate: return "There is no safe connection to GitHub. Check the date and time of this PC.";
    case NetError::limited: return "GitHub does not answer any more right now. Try again in an hour, or open the page.";
    case NetError::not_found: return "GitHub does not find it. Try again later, or open the page.";
    case NetError::server: return "GitHub has a problem right now. Try again later.";
    case NetError::too_big: return "GitHub's answer is not what it should be. Open the page instead.";
    default: return "Windows could not make a connection. Open the page instead.";
    }
}
std::string LogText(NetResult r) {
    static constexpr const char* names[] = {"fine", "offline", "certificate", "limited", "not found", "server", "too big", "cancelled", "system"};
    return std::string(names[static_cast<int>(r.what)]) + (r.number ? " " + std::to_string(r.number) : "");
}

std::wstring EventName(const std::wstring& hex) { return L"Local\\st2-launcher-updated-" + hex; }

}  // namespace

// ---------------------------------------------------------------- the files
bool UpdateFolder::Lock(int wait_ms) {
    if (lock_) return true;
    for (const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(wait_ms);; Sleep(50)) {
        // Every time: who had the lock takes the folder away when he is done.
        const DWORD made = CreateDirectoryW(dir_.c_str(), nullptr) ? 0 : GetLastError();
        const HANDLE h = CreateFileW((dir_ / L"lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (h != INVALID_HANDLE_VALUE) { lock_ = h; return true; }
        number = GetLastError();
        const bool gone = number == ERROR_PATH_NOT_FOUND;
        if (gone && made && made != ERROR_ALREADY_EXISTS) number = made;            // the better reason
        if ((!gone && !Held(number)) || GetTickCount64() >= end) return false;
    }
}
void UpdateFolder::Unlock() {
    if (lock_) { CloseHandle(lock_); RemoveDirectoryW(dir_.c_str()); }
    lock_ = nullptr;
}

// A held file is tried again: scanners look at everything that is new, and a program that has just ended is still there for a moment.
bool UpdateFolder::Do(const std::string& what, const std::string& name, const std::function<bool()>& act) {
    if (before && !before(what + " " + name)) { number = ERROR_ACCESS_DENIED; file = Short(name); return false; }
    for (const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(patience_ms);; Sleep(50)) {
        if (act()) return true;
        const DWORD e = GetLastError();
        if (Held(e) && GetTickCount64() < end) continue;
        number = e;
        file = Short(name);
        return false;
    }
}
bool UpdateFolder::Move(const fs::path& from, const fs::path& to, const std::string& name) {
    return Do("move to " + PathText(to.parent_path().filename()), name, [&] { return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE; });
}
// For the launcher only: somebody holds the kept one so that it cannot be moved, but it can be read. The folder must not be without one.
bool UpdateFolder::CopyBack(const std::string& name) {
    const fs::path made = dir_ / L"launcher.new";
    const auto data = ReadFile(Aside(L"old", name));
    return data && Write(made, *data, name) && Do("copy back", name, [&] { return MoveFileExW(made.c_str(), Place(name).c_str(), MOVEFILE_WRITE_THROUGH) != FALSE; });
}
bool UpdateFolder::Remove(const fs::path& p) {
    if (!Exists(p)) return true;
    return Do("delete", PathText(p.filename()), [&] {
        SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
        return DeleteFileW(p.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND;
    });
}
bool UpdateFolder::Write(const fs::path& to, const std::string& data, const std::string& name) {
    return Do("write", name, [&] {
        const HANDLE h = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD put = 0;
        const bool good = ::WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &put, nullptr) && put == data.size() && FlushFileBuffers(h);
        const DWORD e = GetLastError();
        CloseHandle(h);
        SetLastError(e);
        return good;
    });
}

bool UpdateFolder::WriteJournal() {
    Ini ini;
    ini.Set("update", "from", journal_.from);
    ini.Set("update", "to", journal_.to);
    ini.Set("update", "files", Join(journal_.files));
    ini.Set("update", "added", Join(journal_.added));
    return Write(dir_ / L"journal.new", ini.Text(), "journal.new") && Move(dir_ / L"journal.new", dir_ / L"journal.ini", "journal.ini");
}
bool UpdateFolder::ReadJournal() {
    const auto text = ReadFile(dir_ / L"journal.ini", 64u << 10);
    if (!text) return false;
    const Ini ini = Ini::Parse(*text);
    const auto get = [&](const char* key) { return ini.Get("update", key); };
    journal_ = {get("from"), get("to"), Split(get("files")), Split(get("added"))};
    std::erase_if(journal_.files, [](const std::string& n) { return !OurFile(n); });
    return true;
}
bool UpdateFolder::Empty(const wchar_t* folder) {
    bool all = true;
    for (const fs::path& p : FilesIn(dir_ / folder)) {
        const std::string name = PathText(p.filename());
        if (OurFile(name) || OurFile(kTexts + name)) all &= Remove(p);
    }
    return RemoveDirectoryW((dir_ / folder).c_str()) || !Exists(dir_ / folder) ? all : false;
}

std::string UpdateFolder::Stage(const ZipReader& zip, const std::string& from, const std::string& to) {
    const ModFile dll = ReadModDll(Place(kDllName), from).what;
    if (dll == ModFile::foreign) return "The winhttp.dll in the game's folder is another mod's.";
    if (dll == ModFile::unreadable) return "winhttp.dll cannot be opened. Another program holds it, or a virus scanner has blocked it.";
    // What an earlier update left has to be gone, or undoing this one could bring back a file of that one.
    if (Recover(from) == Recovered::stuck) return file + " of an earlier update could not be put back. Close the game and other programs that may use it, then try again.";
    if (!CleanUp(from)) return "Files of an earlier update in stranded_together_2\\update cannot be deleted. Close the launcher and start it again, then try once more. If that does not help, restart the PC.";
    CreateDirectoryW((dir_ / L"old").c_str(), nullptr);
    CreateDirectoryW((dir_ / L"new").c_str(), nullptr);
    journal_ = {from, to, {}, {}};
    for (const ZipEntry& e : zip.entries()) {
        std::string data;
        if (!zip.Extract(e, data)) return "The download is damaged.";
        if (!Write(Aside(L"new", e.name), data, e.name)) { SetLastError(number); return file + " could not be written. " + LastErrorText(); }
        journal_.files.push_back(e.name);
    }
    std::ranges::stable_sort(journal_.files, {}, Rank);
    // Read again when all are there: a virus scanner that takes one away does it before anything of the player's has moved.
    const std::string ours = signer(Place(kExeName));
    for (const ZipEntry& e : zip.entries()) {
        const fs::path p = Aside(L"new", e.name);
        std::string data;
        zip.Extract(e, data);
        if (ReadFile(p) != data) { file = Short(e.name); return file + " is not as it was written: a virus scanner may have taken it. README.txt in the folder stranded_together_2 has more about that."; }
        if (!Rank(e.name)) continue;
        const OwnFile info = ReadOwnFile(p);
        if (!Program64(data) || info.name != e.name || info.version != to) { file = Short(e.name); return file + " in the download is not that of version " + to + "."; }
        if (!ours.empty() && signer(p) != ours) { file = Short(e.name); return file + " in the download is not signed by the maker of this launcher."; }
    }
    return "";
}

std::string UpdateFolder::Swap(const AskGame& game) {
    if (const GameCheck g = game(); g != GameCheck::closed) return GameText(g);
    for (const std::string& name : journal_.files) if (!Exists(Place(name))) journal_.added.push_back(name);
    if (!WriteJournal()) return "The update could not be prepared.";
    moved_ = true;
    std::string why;
    for (const std::string& name : journal_.files) {
        // Steam can start the game at any moment, when somebody accepts an invitation.
        if (const GameCheck g = Rank(name) ? game() : GameCheck::closed; g != GameCheck::closed) { why = GameText(g); break; }
        if ((Exists(Place(name)) && !Move(Place(name), Aside(L"old", name), name)) || !Move(Aside(L"new", name), Place(name), name)) {
            SetLastError(number);
            why = file + " could not be replaced. " + LastErrorText();
            break;
        }
    }
    if (!why.empty()) Undo();
    return why;
}

// In the opposite order. By what lies where it sees how far each file has come, so it can be stopped and done again.
bool UpdateFolder::Undo() {
    stuck_ = true;
    for (auto name = journal_.files.rbegin(); name != journal_.files.rend(); ++name) {
        const fs::path place = Place(*name), old = Aside(L"old", *name), fresh = Aside(L"new", *name);
        const bool kept = Exists(old), added = std::ranges::count(journal_.added, *name) != 0;
        if (!kept && !added) continue;                                  // it never moved
        // The player has copied the old launcher back himself, and it is what runs now: moved aside, it could not be deleted.
        if (kept && *name == kExeName) if (const auto now = ReadFile(place); now && now == ReadFile(old)) continue;
        if (Exists(place) && !Exists(fresh) && !Move(place, fresh, *name)) return false;
        if (kept && !Exists(place) && !Move(old, place, *name) && !(*name == kExeName && CopyBack(*name))) return false;
    }
    stuck_ = !Remove(dir_ / L"journal.ini");
    return !stuck_;
}

Recovered UpdateFolder::Recover(const std::string& version) {
    if (!Exists(dir_)) return Recovered::nothing;
    const bool had = lock_ != nullptr;
    if (!Lock(3000)) return Recovered::nothing;
    const bool there = Exists(dir_ / L"journal.ini"), read = there && ReadJournal();
    Recovered r = there && !read ? Recovered::stuck : Recovered::nothing;
    if (r == Recovered::stuck) file = "journal.ini";
    switch (Decide(read, journal_.from, journal_.to, version)) {
    case Rest::none: break;
    case Rest::finish: r = Recovered::finished; break;
    case Rest::foreign: r = Recovered::foreign; break;
    case Rest::undo: r = Undo() ? Recovered::undone : Recovered::stuck; break;
    }
    if (!had) Unlock();
    return r;
}

bool UpdateFolder::CleanUp(const std::string& version) {
    if (!Exists(dir_)) return true;
    const bool had = lock_ != nullptr;
    if (!Lock(3000)) return false;
    const bool there = Exists(dir_ / L"journal.ini"), read = there && ReadJournal();
    bool done = false;
    if (there == read && Decide(read, journal_.from, journal_.to, version) != Rest::undo) {
        // The journal first: nothing is to be undone any more, also when a file in old\ stays for now.
        if (Remove(dir_ / L"journal.ini")) {
            const bool old = Empty(L"old"), fresh = Empty(L"new");
            done = old && fresh && Remove(dir_ / L"journal.new") && Remove(dir_ / L"launcher.new");
        }
    }
    if (!had) Unlock();
    return done;
}

// ---------------------------------------------------------------- from the old program to the new one
std::string StartSuccessor(const fs::path& exe, int wait_ms, std::string& log) {
    std::uint8_t random[8];
    RandomBytes(random, sizeof random);
    std::wstring hex;
    for (const std::uint8_t b : random) { hex += L"0123456789abcdef"[b >> 4]; hex += L"0123456789abcdef"[b & 15]; }
    const HANDLE sign = CreateEventW(nullptr, TRUE, FALSE, EventName(hex).c_str());
    if (!sign) return "The new version could not be started. " + LastErrorText();
    const ULONGLONG t0 = GetTickCount64();
    void* child = nullptr;
    const std::uint32_t pid = StartProgram(exe, L"--updated " + hex, {}, &child);
    const DWORD error = GetLastError();
    const ULONGLONG t1 = GetTickCount64();
    log = "start " + std::to_string(t1 - t0) + " ms";
    if (!pid) {
        CloseHandle(sign);
        log += ", error " + std::to_string(error);
        SetLastError(error);
        return "The new version could not be started. " + LastErrorText();
    }
    AllowSetForegroundWindow(pid);                                      // else its window may open behind others
    const HANDLE both[] = {sign, child};
    const DWORD which = WaitForMultipleObjects(2, both, FALSE, static_cast<DWORD>(wait_ms));
    log += ", wait " + std::to_string(GetTickCount64() - t1) + " ms";
    std::string why;
    if (which == WAIT_OBJECT_0 + 1) {
        DWORD code = 0;
        GetExitCodeProcess(child, &code);
        log += ", ended with " + std::to_string(code);
        why = "The new version ended at once.";
    } else if (which != WAIT_OBJECT_0) {
        TerminateProcess(child, 1);
        WaitForSingleObject(child, 5000);
        log += ", no sign";
        why = "The new version did not answer.";
    }
    CloseHandle(child);
    CloseHandle(sign);
    return why;
}

void* OpenHandover(const std::vector<std::wstring>& a) {
    const auto at = std::ranges::find(a, L"--updated");
    if (at == a.end() || at + 1 == a.end() || (at + 1)->size() != 16 || (at + 1)->find_first_not_of(L"0123456789abcdef") != std::wstring::npos) return nullptr;
    return OpenEventW(EVENT_MODIFY_STATE, FALSE, EventName(*(at + 1)).c_str());
}

void* OnlyLauncher(const wchar_t* name, int wait_ms) {
    for (const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(wait_ms);; Sleep(50)) {
        const HANDLE h = CreateMutexW(nullptr, FALSE, name);
        if (h && GetLastError() != ERROR_ALREADY_EXISTS) return h;
        if (h) CloseHandle(h);                                          // our own handle would keep it alive
        if (GetTickCount64() >= end) return nullptr;
    }
}

void UpdateLog(const fs::path& instance, const std::string& line) {
    static std::mutex one;
    const std::lock_guard lock(one);
    const fs::path file = instance / L"update.log";
    std::error_code ec;
    if (fs::file_size(file, ec) > (60u << 10) && !ec) WriteFile(file, ReadTail(file, 30u << 10).value_or(""));
    SYSTEMTIME t;
    GetLocalTime(&t);
    char stamp[32];
    snprintf(stamp, sizeof stamp, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    const HANDLE h = CreateFileW(file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    const std::string text = stamp + line + "\r\n";
    DWORD put;
    ::WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr);
    CloseHandle(h);
}

// ---------------------------------------------------------------- the work beside the window
struct Updater::Job {
    std::shared_ptr<Http> http;
    Source from;
    std::string own;
    fs::path instance;
    Progress progress;
    std::uint64_t size = 0;

    mutable std::mutex m;
    std::condition_variable answered;
    UpdateView view;                                    // with m
    bool go = false, stop = false;

    void Log(const std::string& line) const { UpdateLog(instance, line); }
    template <class F> void Set(F&& f) { const std::lock_guard l(m); f(view); }
    void Fail(const std::string& why) { if (!progress.cancel) Set([&](UpdateView& v) { v.step = UpdateStep::idle; v.error = why; }); }

    NetResult GetFeed(Feed& feed) {
        std::string text;
        const NetResult r = http->Get(from.feed, 4u << 20, text, progress);
        if (r.what != NetError::none) return r;
        const auto read = ReadFeed(text, from);
        if (!read) return {NetError::too_big};
        feed = *read;
        return r;
    }
};

Updater::Updater(std::shared_ptr<Http> http, Source from, std::string own_version, fs::path instance)
    : http_(std::move(http)), from_(std::move(from)), own_(std::move(own_version)), instance_(std::move(instance)) {}

// The old job, if its thread still runs, goes on alone and is not looked at any more.
std::shared_ptr<Updater::Job> Updater::Next(UpdateStep step) {
    auto j = std::make_shared<Job>();
    j->http = http_;
    j->from = from_;
    j->own = own_;
    j->instance = instance_;
    j->view = View();
    j->view.step = step;
    return job_ = j;
}

UpdateView Updater::View() const {
    if (!job_) return {};
    const std::lock_guard l(job_->m);
    UpdateView v = job_->view;
    if (v.step == UpdateStep::loading) v.part = job_->size ? std::min(1.0f, static_cast<float>(job_->progress.bytes.load()) / static_cast<float>(job_->size)) : 0;
    if (v.step == UpdateStep::ready) v.part = 1;
    return v;
}

void Updater::Begin(const UpdateView& last) {
    const auto j = Next(UpdateStep::idle);
    j->view = last;
}

void Updater::Seen() { if (job_) job_->Set([](UpdateView& v) { v.updated_to.clear(); }); }

void Updater::Look(const std::string& wanted) {
    const UpdateStep now = View().step;
    if (now == UpdateStep::looking) { job_->Set([&](UpdateView& v) { v.wanted = wanted; }); return; }
    if (now != UpdateStep::idle) return;
    const auto j = Next(UpdateStep::looking);
    j->view.wanted = wanted;
    j->view.look_error.clear();
    std::thread(RunLook, j).detach();
}

void Updater::RunLook(std::shared_ptr<Job> j) {
    Feed feed;
    const NetResult r = j->GetFeed(feed);
    if (j->progress.cancel) return;
    const Release* newest = Pick(feed.all, j->own);
    j->Log("look: " + (r.what != NetError::none ? LogText(r) : !feed.usable ? "no usable release" : CompareVersions(feed.refused, j->own) > 0 ? feed.refused + " cannot be used" : newest ? "there is " + newest->version : "nothing newer than " + j->own));
    j->Set([&](UpdateView& v) {
        v.step = UpdateStep::idle;
        if (r.what != NetError::none) { v.look_error = NetText(r.what); return; }
        v.looked = true;
        v.usable = feed.usable && CompareVersions(feed.refused, j->own) <= 0;
        v.all = std::move(feed.all);
        // There is something newer than the one that could not be installed: that one is offered now.
        if (!v.version.empty() && Pick(v.all, v.version)) { v.error.clear(); v.version.clear(); }
    });
}

void Updater::Load(const std::string& version, const fs::path& own, AskGame game) {
    const UpdateView v = View();
    const Release* r = Pick(v.all, own_, version);
    if (!r) return;
    if (v.step == UpdateStep::looking) Cancel();                        // the list is there already: nobody waits for the next one
    else if (v.step != UpdateStep::idle) return;
    const auto j = Next(UpdateStep::loading);
    j->view.version = r->version;
    j->view.error.clear();
    j->view.updated_to.clear();
    j->size = r->size;
    std::thread(RunLoad, j, *r, own, std::move(game), sign_ms, back_ms).detach();
}

void Updater::RunLoad(std::shared_ptr<Job> j, Release r, fs::path own, AskGame game, int sign_ms, int back_ms) {
    const auto fail = [&](const std::string& why, const std::string& log) { j->Log("update to " + r.version + ": " + log); j->Fail(why); };
    j->Log("update from " + j->own + " to " + r.version);
    ZipReader zip;
    for (int round = 0;; ++round) {
        std::string body;
        const NetResult got = j->http->Get(ZipAddress(j->from, r.version), r.size, body, j->progress);
        if (j->progress.cancel) { j->Log("cancelled"); return; }
        if (got.what != NetError::none && got.what != NetError::too_big) return fail(NetText(got.what) + kUntouched, LogText(got));
        if (got.what == NetError::none && body.size() == r.size && Digest(body) == r.sha256) {
            const std::string open = zip.Open(std::move(body)), bad = open.empty() ? CheckContents(zip) : open;
            if (!bad.empty()) return fail("This version has to be put in place by hand. Open the page, load the zip and extract it into the game's folder." + std::string(kUntouched), bad);
            break;
        }
        // The zip may have been published again since we looked: the list is asked once more, then it is enough.
        j->Log("the zip does not fit the list");
        Feed feed;
        const NetResult again = round ? NetResult{NetError::too_big} : j->GetFeed(feed);
        const Release* same = Pick(feed.all, j->own, r.version);
        if (j->progress.cancel) return;
        if (again.what != NetError::none || !same) return fail(std::string("The download is damaged. Try again later.") + kUntouched, "damaged");
        r = *same;
    }

    UpdateFolder files(own, j->instance);
    if (!files.Lock(3000)) {
        SetLastError(files.number);
        const std::string text = files.number == ERROR_SHARING_VIOLATION ? "The folder stranded_together_2\\update cannot be used right now. Another Windows user may be updating too."
                                                                         : "The folder stranded_together_2\\update cannot be written to. " + LastErrorText();
        return fail(text + kUntouched, "lock " + std::to_string(files.number));
    }
    std::string why = files.Stage(zip, j->own, r.version);
    if (why.empty()) {
        std::unique_lock l(j->m);
        if (!j->progress.cancel) j->view.step = UpdateStep::ready;
        j->answered.wait(l, [&] { return j->go || j->stop || j->progress.cancel; });
        if (!j->go) {
            l.unlock();
            files.CleanUp(j->own);
            j->Log("not installed");
            return;
        }
    } else {
        const std::string log = "stage " + files.file + " " + std::to_string(files.number);
        files.CleanUp(j->own);
        return fail(why + kUntouched, log);
    }
    const ModDll dll = ReadModDll(own / kDllName, j->own);
    why = files.Swap(game);
    std::string log = "swap " + (why.empty() ? "done" : files.file + " " + std::to_string(files.number));
    if (why.empty()) {
        std::string times;
        why = StartSuccessor(own / kExeName, sign_ms, times);
        log += ", " + times;
        if (!why.empty()) files.Undo();
    }
    if (why.empty()) {
        j->Log("update to " + r.version + ": " + log);
        files.Unlock();                                                 // the new one needs it
        j->Set([](UpdateView& v) { v.step = UpdateStep::restart; });
        return;
    }
    // This program is the one that can put it right, so it does not give up as long as it runs.
    if (files.stuck()) {
        j->Log("not all is back: " + files.file + " " + std::to_string(files.number));
        for (const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(back_ms); !files.Undo(); Sleep(200)) {
            if (j->progress.cancel) return;
            if (GetTickCount64() < end) continue;
            j->Set([&](UpdateView& v) {
                v.step = UpdateStep::stuck;
                v.error = why + " " + files.file + " could not be put back yet. " + (files.file == kExeName
                    ? "Leave this window open: it goes on trying. If the file is missing or does not start later, take it from stranded_together_2\\update\\old."
                    : "Close other programs that may use it and leave this window open: it goes on trying.");
            });
        }
        log += ", all is back";
    }
    files.CleanUp(j->own);
    const ModDll now = ReadModDll(own / kDllName, j->own);
    if (now.what != ModFile::unreadable && (now.what != dll.what || now.version != dll.version))
        return fail(why + " winhttp.dll of your version is gone: a virus scanner may have taken it. Extract the zip of version " + j->own + " into the game's folder again.", log + ", but the old dll is gone");
    fail(why + (files.moved() ? " Your version was put back." : kUntouched), log);
}

void Updater::Go() {
    if (View().step != UpdateStep::ready) return;
    job_->Set([&](UpdateView& v) { v.step = UpdateStep::installing; job_->go = true; });
    job_->answered.notify_all();
}
void Updater::Stop(const std::string& why) {
    if (View().step != UpdateStep::ready) return;
    job_->Set([&](UpdateView& v) { v.step = UpdateStep::idle; v.error = why + kUntouched; job_->stop = true; });
    job_->answered.notify_all();
}
void Updater::Cancel() {
    if (!job_) return;
    const auto old = job_;
    old->Set([&](UpdateView& v) {
        if (v.step != UpdateStep::looking && v.step != UpdateStep::loading && v.step != UpdateStep::ready && v.step != UpdateStep::stuck) return;
        old->progress.cancel = true;
        v.step = UpdateStep::idle;
    });
    old->answered.notify_all();
}

} // namespace st2
