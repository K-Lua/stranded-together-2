// st2-launch.exe <folder with winhttp.dll> <instance folder> <DS2.exe> <the user's Documents>
// Joins a session the way the launcher's button does, with the launcher's own code: for a guest of a hidden run. Stays until the game has
// ended and passes its exit code on. The game inherits this program's desktop and job, so it is as hidden and as bound as any other.
#include <windows.h>

#include <cstdio>

#include "../../launcher/logic/launcher.hpp"

using namespace st2;

int wmain(int n, wchar_t** a) {
    if (n != 5) return 90;
    const auto fail = [&](int code, const std::string& why) {
        WriteFile(fs::path(a[2]) / L"launch.txt", why + "\n");
        return code;
    };
    const Ini ini = Ini::Parse(ReadFile(fs::path(a[2]) / L"st2.ini").value_or(""));
    // The rest of the test environment promises that the user's saves stay out of it: only a guest's session does so by itself.
    if (ini.Get("session", "role") != "guest") return fail(91, "only a guest may be started like this");
    // The same place as a player's, only the instance folder is the run's. There are no files of 0.1.0 to take over.
    Launcher launcher({fs::path(a[3]).parent_path(), a[2], a[4], fs::path(a[2]) / L"no old version"}, ini.Get("session", "version"));
    launcher.s.set.name = ini.Get("session", "name");
    launcher.s.set.character = ini.Get("session", "model");
    launcher.LookAround();
    launcher.s.game_runs_alone = false;          // that is the host of this run
    std::error_code ec;
    if (!fs::equivalent(launcher.s.game.exe, a[3], ec)) return fail(92, "the launcher found another game: " + PathText(launcher.s.game.exe));
    // The game has to load the file of this run. Another version than the launcher's is allowed here: an older mod can be tried with it.
    const auto ours = ReadFile(fs::path(a[1]) / L"winhttp.dll"), there = ReadFile(launcher.folders().own / L"winhttp.dll");
    if (!ours || ours != there || launcher.s.mod.what == ModFile::foreign) return fail(93, "winhttp.dll is not in place");
    launcher.s.mod.what = ModFile::ours;
    std::string error;
    const JoinCode code{ini.Get("session", "secret"), ini.Get("session", "host"), launcher.s.version};
    if (!launcher.Start(Role::guest, code, error)) return fail(94, "the launcher did not start the game: " + error);
    const HANDLE game = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, launcher.pid());
    if (!game) return fail(95, "the game is gone at once");
    std::string titles, pages;                   // what the Session page said, one after the other
    while (WaitForSingleObject(game, 1000) == WAIT_TIMEOUT) {
        launcher.ReadLive();
        std::string seen = launcher.s.play == Play::running ? "running" : launcher.s.play == Play::starting ? "starting" : launcher.s.play == Play::closed ? "closed" : "idle";
        if (launcher.s.live.valid) seen += "\npage: " + launcher.s.live.title;
        if (launcher.s.live.valid && launcher.s.live.title != titles) { titles = launcher.s.live.title; pages += titles + "\n"; WriteFile(fs::path(a[2]) / L"launch-pages.txt", pages); }
        for (const Problem& p : launcher.s.live.problems) seen += "\nproblem: " + p.title;
        for (const Problem& p : launcher.s.after) seen += "\nafter: " + p.title;
        fail(0, seen);                           // what the launcher's page would say
    }
    DWORD exit_code = 1;
    GetExitCodeProcess(game, &exit_code);
    launcher.ReadLive();
    return static_cast<int>(exit_code);
}
