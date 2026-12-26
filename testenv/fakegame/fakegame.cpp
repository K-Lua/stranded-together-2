// A stand-in for DS2.exe with the mod in it: takes the same environment and st2.ini, writes status.json, answers on the control pipe.
// Games of one run see each other through files in <run>/fake-session that vanish with their process.
// Commands of its own: fake crash | hang | exit <code> | touch <file> | error (in the log) | mute (quits without an answer) |
// late <file> (does not quit, writes the file instead). [test] fake=crash crashes at start.
#include <intrin.h>

#include <atomic>
#include <fstream>
#include <mutex>
#include <thread>

#include "json.hpp"
#include "scenario.hpp"

using namespace te;

namespace {

fs::path g_dir;
std::string g_ini, g_phase = "boot", g_shots, g_late;
std::atomic<bool> g_hang, g_quit, g_mute;
std::mutex g_mutex;

std::string Env(const wchar_t* name) {
    wchar_t b[2048];
    return Utf8(std::wstring_view(b, GetEnvironmentVariableW(name, b, 2048)));
}

void Log(const std::string& text) { std::ofstream(g_dir / "st2.log", std::ios::app) << NowMs() << " " << text << "\n"; }

[[noreturn]] void Crash() {
    Log("[error] about to crash");
    fs::create_directories(g_dir / "crash");
    std::ofstream(g_dir / "crash/fake.dmp") << "MDMP";
    RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    std::abort();
}

// What the supervisor promised about how a game is started.
Json Surroundings() {
    wchar_t desktop[128] = {}, exe[1024], cwd[1024];
    DWORD n;
    GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop, sizeof(desktop), &n);
    GetModuleFileNameW(nullptr, exe, 1024);
    GetCurrentDirectoryW(1024, cwd);
    DWORD_PTR mine = 0, all = 0;
    GetProcessAffinityMask(GetCurrentProcess(), &mine, &all);
    JOBOBJECT_BASIC_UI_RESTRICTIONS ui{};
    QueryInformationJobObject(nullptr, JobObjectBasicUIRestrictions, &ui, sizeof(ui), nullptr);
    Json j = Json::Object();
    j.set("desktop", Utf8(desktop)).set("args", Utf8(GetCommandLineW())).set("cwd_is_game_folder", fs::path(cwd) == fs::path(exe).parent_path())
        .set("winhttp", ReadText(fs::path(exe).parent_path() / "winhttp.dll").value_or("")).set("dll", ReadText(Wide(Env(L"ST2_DLL"))).value_or(""))
        .set("app", Env(L"SteamAppId") + "/" + Env(L"SteamGameId")).set("below_normal", GetPriorityClass(GetCurrentProcess()) == BELOW_NORMAL_PRIORITY_CLASS)
        .set("cpus_left_free", __popcnt64(all) - __popcnt64(mine)).set("ui_limits", ui.UIRestrictionsClass);
    return j;
}

Json Answer(const std::string& line) {
    const std::lock_guard lock(g_mutex);
    const Json ok = Json::Object().set("ok", true);
    if (line == "ping") return ok;
    if (line == "quit" && !g_late.empty()) return WriteFlushed(Wide(g_late), "written late"), ok;
    if (line == "quit" && g_mute) ExitProcess(0);
    if (line == "quit") return g_quit = true, ok;
    if (line == "fake error") return Log("ERROR made up"), ok;
    if (line == "fake mute") return g_mute = true, ok;
    if (line.starts_with("fake late ")) return g_late = line.substr(10), ok;
    if (line == "start continue") return g_phase = "world", ok;
    if (line.starts_with("shot ")) return WriteFlushed(fs::path(Wide(g_shots)) / (Wide(line.substr(5)) + L".png"), "a picture"), ok;
    if (line == "fake crash") Crash();
    if (line == "fake hang") return g_hang = true, ok;
    if (line.starts_with("fake exit ")) TerminateProcess(GetCurrentProcess(), static_cast<UINT>(std::stoi(line.substr(10))));
    if (line.starts_with("fake touch ")) return WriteFlushed(Wide(line.substr(11)), "written by the fake game"), ok;
    return Json::Object().set("ok", false).set("error", "unknown command");
}

void Pipe(const std::string& name) {
    for (;;) {
        const Handle h = CreateNamedPipeW((L"\\\\.\\pipe\\" + Wide(name)).c_str(), PIPE_ACCESS_DUPLEX, PIPE_REJECT_REMOTE_CLIENTS, 1, 4096, 4096, 0, nullptr);
        if (!ConnectNamedPipe(h, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) continue;
        std::string in;
        char b[512];
        DWORD n = 0;
        while (ReadFile(h, b, sizeof(b), &n, nullptr) && n) {
            in.append(b, n);
            for (std::size_t e; (e = in.find('\n')) != in.npos; in.erase(0, e + 1)) {
                while (g_hang) Sleep(1000);
                const std::string out = Answer(in.substr(0, e)).dump() + "\n";
                WriteFile(h, out.data(), static_cast<DWORD>(out.size()), &n, nullptr);
            }
        }
    }
}

void WriteStatus(const Json& around, const fs::path& session, const std::string& me, ULONGLONG t0) {
    Json players = Json::Array();
    std::size_t count = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(session, ec)) {
        ++count;
        if (const std::string n = Utf8(e.path().filename()); n != me)
            players.push(Json::Object().set("id", count).set("name", n).set("state", "here").set("phase", "world").set("synced", true).set("behind", 0));
    }
    const std::string role = IniGet(g_ini, "session", "role");
    Json game = Json::Object(), j = Json::Object();
    game.set("phase", g_phase).set("area", 200).set("pos", Json::Array().push(1.5).push(2).push(3)).set("fps", 30.5).set("tick_ms", 0.4);
    j.set("v", 1).set("pid", GetCurrentProcessId()).set("build", "fake").set("t", NowMs()).set("uptime", static_cast<std::int64_t>((GetTickCount64() - t0) / 1000))
        .set("role", role).set("state", role == "off" ? "off" : "up").set("game_state", game)
        .set("session", Json::Object().set("players", count).set("max", 8).set("code_ok", true)).set("players", players)
        .set("features", Json::Object().set("cargo", Json::Object().set("state", "ok"))).set("errors", Json::Array()).set("around", around);
    WriteAtomic(g_dir / "status.json", j.dump());
}

}  // namespace

int main() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    g_dir = Wide(Env(L"ST2_DIR"));
    if (g_dir.empty()) return Sleep(20000), 0;  // started without the mod: just a running program
    g_ini = ReadText(g_dir / "st2.ini").value_or("");
    fs::remove(g_dir / "st2.log");
    Log("fake game, role " + IniGet(g_ini, "session", "role"));
    g_shots = IniGet(g_ini, "test", "shots");
    if (IniGet(g_ini, "game", "redirect") != "1" || IniGet(g_ini, "test", "hidden") != "1") return 9;
    if (IniGet(g_ini, "test", "fake") == "crash") Crash();

    CreateWindowExW(0, L"STATIC", L"fake game", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 320, 200, nullptr, nullptr, nullptr, nullptr);
    std::ofstream(g_dir / "sandbox/Documents" / L"DEATH STRANDING 2 - ON THE BEACH" / L"DEATH STRANDING 2 - ON THE BEACH.log") << "started\n";
    const fs::path session = g_dir.parent_path() / "fake-session";
    fs::create_directories(session);
    const std::string me = Utf8(g_dir.filename());
    const Handle here = CreateFileW((session / Wide(me)).c_str(), GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    const Json around = Surroundings();
    std::thread(Pipe, IniGet(g_ini, "test", "pipe")).detach();
    const ULONGLONG t0 = GetTickCount64();
    while (!g_quit) {
        {
            const std::lock_guard lock(g_mutex);
            if (g_phase == "boot" && GetTickCount64() - t0 > 200) g_phase = IniGet(g_ini, "game", "start") == "menu" ? "title" : "world";
            if (!g_hang) try { WriteStatus(around, session, me, t0); } catch (const std::exception& e) { Log(e.what()); }
        }
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        Sleep(50);
    }
    Log("quit");
    Sleep(50);  // the answer to "quit" gets out
    ExitProcess(0);
}
