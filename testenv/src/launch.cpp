// st2-launch.exe <folder with st2.dll and winhttp.dll> <instance folder> <DS2.exe> <the user's Documents>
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
    Launcher launcher({a[1], a[2], a[4]}, ini.Get("session", "version"));
    launcher.s.set.name = ini.Get("session", "name");
    launcher.s.set.model = ini.Get("session", "model");
    launcher.LookAround();
    launcher.s.game_runs_alone = false;          // that is the host of this run
    std::error_code ec;
    if (!fs::equivalent(launcher.s.game.exe, a[3], ec)) return fail(92, "the launcher found another game: " + PathText(launcher.s.game.exe));
    if (CheckModFile(launcher.folders().own / L"winhttp.dll", launcher.s.game.dir) != ModFile::current) return fail(93, "winhttp.dll is not in place");
    std::string error;
    const JoinCode code{ini.Get("session", "secret"), ini.Get("session", "host"), launcher.s.version};
    if (launcher.Start(Role::guest, code, false, error) != Started::yes) return fail(94, "the launcher did not start the game: " + error);
    const HANDLE game = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, launcher.pid());
    if (!game) return fail(95, "the game is gone at once");
    while (WaitForSingleObject(game, 1000) == WAIT_TIMEOUT) {
        launcher.ReadLive();
        std::string seen = launcher.s.play == Play::running ? "running" : launcher.s.play == Play::starting ? "starting" : launcher.s.play == Play::closed ? "closed" : "idle";
        for (const Problem& p : launcher.s.live.problems) seen += "\nproblem: " + p.title;
        for (const Problem& p : launcher.s.after) seen += "\nafter: " + p.title;
        fail(0, seen);                           // what the launcher's page would say
    }
    DWORD exit_code = 1;
    GetExitCodeProcess(game, &exit_code);
    launcher.ReadLive();
    return static_cast<int>(exit_code);
}
