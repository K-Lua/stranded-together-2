// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "pipe.hpp"

#include <sddl.h>

#include <condition_variable>
#include <deque>
#include <sstream>
#include <thread>

#include "../net/udp_transport.hpp"
#include "feature.hpp"
#include "json.hpp"
#include "platform.hpp"
#include "probe.hpp"
#include "shot.hpp"
#include "title.hpp"
#include "status.hpp"
#include "transfer.hpp"
#include "transfer_rules.hpp"
#include "world.hpp"

namespace st2::pipe {
namespace {
struct Job { std::string line, answer; bool done = false; };
std::mutex g_mutex;
std::condition_variable g_cv;
std::deque<std::shared_ptr<Job>> g_jobs;
std::atomic<bool> g_run{false};

std::string Ask(const std::string& line) {
    // `ping` and `status` answer from here: also while the game loads or hangs.
    if (line == "ping") return Feature::Ok(Json().Str("phase", kPhaseNames[static_cast<int>(g_world.phase)]).Fields());
    auto j = std::make_shared<Job>();
    j->line = line;
    std::unique_lock l(g_mutex);
    g_jobs.push_back(j);
    if (!g_cv.wait_for(l, std::chrono::seconds(20), [&] { return j->done; })) { j->line.clear(); return Feature::Fail("the game's thread does not answer"); }
    return j->answer;
}
void Serve(HANDLE h) {
    std::string in;
    char b[4096];
    DWORD n = 0;
    while (g_run && ReadFile(h, b, sizeof b, &n, nullptr) && n) {
        in.append(b, n);
        if (in.size() > 1 << 20) break;
        for (std::size_t e; (e = in.find('\n')) != in.npos;) {
            std::string line = in.substr(0, e);
            in.erase(0, e + 1);
            while (!line.empty() && line.back() == '\r') line.pop_back();
            const std::string a = Ask(line) + "\n";
            DWORD w = 0;
            if (!WriteFile(h, a.data(), static_cast<DWORD>(a.size()), &w, nullptr)) return;
        }
    }
}
void Listen() {
    const std::wstring name = L"\\\\.\\pipe\\" + Wide(g_set.pipe);
    // Only this user, only this PC.
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, FALSE};
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;OW)(A;;GA;;;SY)", SDDL_REVISION_1, &sa.lpSecurityDescriptor, nullptr);
    while (g_run) {
        const HANDLE h = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 8, 1 << 16, 1 << 16, 0, &sa);
        if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY) { Sleep(20); continue; }    // all 8 are in use for the moment
        if (h == INVALID_HANDLE_VALUE) { LogError("control pipe: error %lu", GetLastError()); return; }
        if (!ConnectNamedPipe(h, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) { CloseHandle(h); continue; }
        std::thread([h] { Serve(h); FlushFileBuffers(h); DisconnectNamedPipe(h); CloseHandle(h); }).detach();
    }
}
u16 Buttons(const std::string& s) {
    static const struct { const char* name; u16 bit; } names[] = {{"up", 1}, {"down", 2}, {"left", 4}, {"right", 8}, {"start", 0x10}, {"back", 0x20},
        {"l3", 0x40}, {"r3", 0x80}, {"lb", 0x100}, {"rb", 0x200}, {"a", 0x1000}, {"b", 0x2000}, {"x", 0x4000}, {"y", 0x8000}};
    u16 v = 0;
    std::stringstream t(s);
    for (std::string one; std::getline(t, one, '+');) for (const auto& n : names) if (one == n.name) v |= n.bit;
    return v;
}
u64 Number(const std::string& s) { return std::strtoull(s.c_str(), nullptr, 0); }

}  // namespace

std::string Run(const std::string& line) {
    std::vector<std::string> a;
    std::stringstream s(line);
    for (std::string w; s >> w;) a.push_back(w);
    if (a.empty()) return Feature::Fail("empty");
    const std::string& c = a[0];
    if (c == "status") return status::Make();
    if (c == "log") { Log("note: %s", line.size() > 4 ? line.substr(4).c_str() : ""); return Feature::Ok(); }
    if (c == "pad") {
        platform::Pad p;
        unsigned ms = 100;
        if (a.size() == 3) { p.buttons = Buttons(a[1]); ms = static_cast<unsigned>(Number(a[2])); }
        else if (a.size() == 9) {  // buttons lx ly rx ry lt rt ms, sticks -1..1
            p.buttons = Buttons(a[1]);
            const auto stick = [](const std::string& v) { return static_cast<i16>(std::clamp(std::atof(v.c_str()), -1.0, 1.0) * 32767); };
            p.lx = stick(a[2]); p.ly = stick(a[3]); p.rx = stick(a[4]); p.ry = stick(a[5]);
            p.lt = static_cast<u8>(std::clamp(std::atof(a[6].c_str()), 0.0, 1.0) * 255);
            p.rt = static_cast<u8>(std::clamp(std::atof(a[7].c_str()), 0.0, 1.0) * 255);
            ms = static_cast<unsigned>(Number(a[8]));
        } else return Feature::Fail("pad <a+b+..> <ms>  or  pad <buttons> <lx> <ly> <rx> <ry> <lt> <rt> <ms>");
        platform::Press(p, ms);
        return Feature::Ok();
    }
    if (c == "shot") {
        const std::wstring dir = g_set.shots.empty() ? Dir() + L"\\shots" : Wide(g_set.shots);
        CreateDirectoryW(dir.c_str(), nullptr);
        std::string name = a.size() > 1 ? a[1] : "shot";
        for (char& ch : name) if (!isalnum(static_cast<unsigned char>(ch)) && ch != '-' && ch != '_') ch = '_';
        const std::wstring path = dir + L"\\" + Wide(name) + L".png";
        shot::Take(path);
        Log("picture %s", name.c_str());        // the games of a run share one folder: this says whose it is
        return Feature::Ok(Json().Str("path", Utf8(path)).Fields());
    }
    if (c == "start") {
        if (a.size() >= 2 && a[1] == "continue") title::Start("continue");
        else if (a.size() >= 4 && a[1] == "slot") title::Start("slot:" + a[2] + ":" + a[3]);
        else if (a.size() >= 2 && a[1] == "title") return title::Return() ? Feature::Ok() : Feature::Fail("not possible in this game version");
        else return Feature::Fail("start continue | start slot <type> <n> | start title");
        return Feature::Ok();
    }
    if (c == "save") {
        std::string why;
        if (a.size() == 2 && a[1] == "load") return transfer::Load(why) ? Feature::Ok() : Feature::Fail(why);
        if (a.size() > 2 && a[1] == "keep") return transfer::Keep(std::string(transfer::After(line, 2)), why) ? Feature::Ok() : Feature::Fail(why);
        if (a.size() > 2 && a[1] == "from") return transfer::From(std::string(transfer::After(line, 2)), why) ? Feature::Ok() : Feature::Fail(why);
        if (a.size() == 3 && a[1] == "spoil") { transfer::Spoil(std::atoi(a[2].c_str())); return Feature::Ok(); }
        if (a.size() > 1) return Feature::Fail("save | save load | save keep <absolute path> | save from <absolute path> | save spoil <copies>");
        return transfer::Snapshot() ? Feature::Ok() : Feature::Fail("busy");
    }
    if (c == "cut") { UdpTransport::Cut(static_cast<u64>(a.size() > 1 ? Number(a[1]) : 0) * 1000); return Feature::Ok(); }
    if (c == "quit") { session::Stop(); platform::Quit(); return Feature::Ok(); }
    if (probe::Is(c)) return probe::Run(a);
    if (c == "help") {
        std::vector<std::string> v = {"ping", "status", "pad", "shot", "start", "save", "cut", "quit", "log"};
        v.insert(v.end(), probe::kHelp.begin(), probe::kHelp.end());
        for (Feature* f : Features()) v.push_back(f->name);
        return Feature::Ok("\"commands\":" + JsonList(v, Quote));
    }
    if (Feature* f = FindFeature(c)) {
        std::string answer = Feature::Fail("fault");
        const std::vector<std::string> rest(a.begin() + 1, a.end());
        Guarded(f->name, [&] { answer = f->Command(rest); });
        return answer;
    }
    return Feature::Fail("unknown command; try help");
}
void Start() {
    if (g_set.pipe.empty() || g_run.exchange(true)) return;
    std::thread(Listen).detach();
}
void Frame() {
    std::vector<std::shared_ptr<Job>> v;
    { std::lock_guard l(g_mutex); v.assign(g_jobs.begin(), g_jobs.end()); g_jobs.clear(); }
    for (auto& j : v) {
        std::string answer = Feature::Fail("fault");
        if (!j->line.empty()) Guarded("command", [&] { answer = Run(j->line); });
        { std::lock_guard l(g_mutex); j->answer = answer; j->done = true; }
        g_cv.notify_all();
    }
}
void Stop() { g_run = false; }
} // namespace st2::pipe
