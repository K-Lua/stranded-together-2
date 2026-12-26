// testenv_tests <case> <st2-testenv.exe> <st2-fakegame.exe> <scenarios folder> <work folder>
// The cases that start games run the real supervisor on a made-up PC in <work folder>/<case>: own repository root, game folder with
// the fake game under a name of its own, own Documents. Nothing here knows where the real game or its saves are.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>

#include "journal.hpp"
#include "scenario.hpp"

using namespace te;

#define CHECK(x) do { if (!(x)) { std::printf("FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace {

std::string g_case;
fs::path g_supervisor, g_fake, g_scenarios, g_work;

void Write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}
std::string Read(const fs::path& p) { return ReadText(p).value_or("<none>"); }
template <class F> bool Throws(F&& f) {
    try { f(); } catch (const std::exception&) { return true; }
    return false;
}

// ---------------------------------------------------------------- the made-up PC

struct Pc {
    fs::path root = g_work / g_case, game = root / "game", saves = root / "docs/DEATH STRANDING 2 - ON THE BEACH/76561190000000001";
    std::wstring exe = L"fake-" + Wide(g_case) + L".exe";
    Handle process;
    DWORD pid = 0;

    explicit Pc(bool had_proxy = true) {
        fs::remove_all(root);
        fs::create_directories(game);
        fs::copy_file(g_fake, game / exe);
        if (had_proxy) Write(game / "winhttp.dll", "original");
        Write(root / "bin/winhttp.dll", "ours");
        Write(root / "bin/st2.dll", "the mod");
        Write(saves / "checkpointsave0.dat", "my save");
        Write(saves / "game_settings.cfg", "\"GameDifficulty\" \"2\"\r\n\"PauseOnFocusLost\" \"1\"\r\n");
        Write(root / "testenv-saves/seed/manualsave4.dat", "seed");
    }

    // games, steps and more as JSON; fast limits are added (the first of two equal keys counts).
    void Scenario(const std::string& games, const std::string& steps, const std::string& more = "") {
        Write(root / "testenv/scenarios/s.json", "{" + more + R"("ram_gb":0.05,"disk_gb":0.1,"stagger":0.1,"hang":1.5,"start_timeout":10,"quit_timeout":3,"timeout":30,"games":)" + games + R"(,"steps":)" + steps + "}");
    }

    void Start(const std::wstring& command) {
        std::wstring line = L"\"" + g_supervisor.native() + L"\" " + command + L" --root \"" + root.native() + L"\" --bin \"" + (root / "bin").native() + L"\" --game-dir \"" + game.native() +
                            L"\" --game-exe " + exe + L" --documents \"" + (root / "docs").native() + L"\" --tag " + Wide(g_case);
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        const Handle out = CreateFileW((root / "console.txt").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa, OPEN_ALWAYS, 0, nullptr);
        STARTUPINFOW si{.cb = sizeof(si), .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = out, .hStdError = out};
        PROCESS_INFORMATION pi{};
        CHECK(CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, nullptr, nullptr, &si, &pi));
        CloseHandle(pi.hThread);
        process = Handle(pi.hProcess);
        pid = pi.dwProcessId;
    }
    int End() {
        DWORD code = 99;
        CHECK(WaitForSingleObject(process, 40000) == WAIT_OBJECT_0);
        GetExitCodeProcess(process, &code);
        return static_cast<int>(code);
    }
    int Do(const std::wstring& command) { return Start(command), End(); }

    std::size_t Running() const { return FindProcesses(exe).size(); }
    void Await(const std::function<bool()>& f) const {
        for (int i = 0; i < 1000 && !f(); ++i) Sleep(20);
        CHECK(f());
    }
    fs::path RunDir() const {
        fs::path last;
        for (const auto& e : fs::directory_iterator(root / "testenv-runs")) if (e.path() > last) last = e.path();
        return last;
    }
    Json Result() const { return Json::parse(Read(RunDir() / "result.json")); }

    // As it was: no game left, the original file back, saves untouched.
    void Clean(const std::string& proxy = "original") const {
        Await([&] { return Running() == 0; });
        CHECK(Read(game / "winhttp.dll") == proxy);
        CHECK(!fs::exists(game / "winhttp.dll.st2tmp"));
        CHECK(!fs::exists(root / "testenv-local/journal.json"));
        CHECK(Read(saves / "checkpointsave0.dat") == "my save");
    }
};

const char kSolo[] = R"([{"name":"solo","save":"seed"}])";
const char kTwo[] = R"([{"name":"host","set":{"game":{"start":"continue"}}},{"name":"g1","set":{"game":{"start":"join"}}}])";

// ---------------------------------------------------------------- cases without a game

void TestJson() {
    const Json j = Json::parse("\xEF\xBB\xBF {\"a\":[1,2.5,-3e2],\"id\":76561190000000001,\"s\":\"\\u00e4\\ud83d\\ude00\\n\",\"t\":true,\"n\":null}");
    CHECK(j["a"].a[2].n == -300);
    CHECK(j["s"].s == "\xC3\xA4\xF0\x9F\x98\x80\n");
    CHECK(j["id"].dump() == "76561190000000001");
    CHECK(!j["nope"] && !j["nope"]["deeper"]);
    CHECK(Json::parse(j.dump()).dump() == j.dump() && Json::parse(j.dump(2)).dump() == j.dump());
    for (const char* bad : {"", "{", "[1,]", "{\"a\" 1}", "\"x", "tru", "1 2", "{a:1}", "nan"}) CHECK(Throws([&] { Json::parse(bad); }));
}

void TestCondition() {
    const Json s = Json::parse(R"({"phase":"world","n":2,"up":true,"bits":["Pause","Map"],"players":[{"state":"here","ping":20},{"state":"here","ping":90}],"none":[]})");
    const auto is = [&](const char* c) { return Condition::Parse(c).Test(s); };
    for (const char* c : {"phase == world", "phase != menu", "n == 2", "n == 2.0", "n >= 2", "up == true", "bits has Map", "phase has orl", "players.# == 2", "players.1.ping > 50",
                          "players.*.state == here", "none.# == 0", "x missing", "n exists", "phase == \"world\""}) CHECK(is(c));
    // What is not there makes nothing true, and one element that differs is enough.
    for (const char* c : {"x == 1", "x != 1", "none.*.state == here", "players.*.ping < 50", "players.*.name != x", "players.2.ping > 0", "phase > 1", "n missing", "bits has map"}) CHECK(!is(c));
    for (const char* bad : {"", "n", "n =", "n = 2", "n ==", "n > x"}) CHECK(Throws([&] { Condition::Parse(bad); }));
}

void TestIni() {
    std::string ini = "; mine\n[session]\nrole=host ; a comment\n\n[test]\npad=0\nshots=x\n[game]\nstart=menu\n";
    CHECK(IniGet(ini, "session", "role") == "host" && IniGet(ini, "game", "role").empty());
    IniSet(ini, "session", "port", "5");
    IniSet(ini, "GAME", "Start", "join");
    IniDropSection(ini, "test");
    CHECK(ini == "; mine\r\n[session]\r\nrole=host ; a comment\r\nport=5\r\n\r\n[game]\r\nStart=join\r\n");

    // A ready file: everything of the launcher's stays, but for [test] and redirect.
    const fs::path dir = g_work / g_case;
    Write(dir / "launcher.ini", "\xEF\xBB\xBF[session]\r\nrole=guest\r\nhost=1.2.3.4:5\r\nodd = kept\r\n[game]\r\nredirect=0\r\noffline=1\r\n[test]\r\nmute=0\r\npad=0\r\n");
    Write(dir / "s.json", R"({"set":{"session":{"port":1234},"test":{"width":640,"mute":false}},"games":[{"name":"host"},{"name":"g1"},{"name":"g2","ini":"launcher.ini"}],"steps":[{"sleep":1}]})");
    const Scenario s = Scenario::Load(dir / "s.json");
    const IniFacts f{"st2-1-", "SECRET", L"C:\\shots"};
    std::string ignored;
    const std::string host = BuildIni(s, 0, f), g1 = BuildIni(s, 1, f), g2 = BuildIni(s, 2, f, &ignored);
    CHECK(IniGet(host, "session", "role") == "host" && IniGet(host, "session", "secret") == "SECRET" && IniGet(host, "session", "host").empty());
    CHECK(IniGet(g1, "session", "role") == "guest" && IniGet(g1, "session", "host") == "127.0.0.1:1234");
    CHECK(IniGet(g1, "session", "token") != IniGet(host, "session", "token"));
    CHECK(g2.starts_with("\xEF\xBB\xBF[session]\r\nrole=guest\r\nhost=1.2.3.4:5\r\nodd = kept\r\n[game]\r\nredirect=1\r\noffline=1\r\n[test]\r\n"));
    CHECK(ignored == "session.port" && IniGet(g2, "session", "port").empty());
    for (const auto& i : {host, g1, g2}) CHECK(IniGet(i, "test", "mute") == "1" && IniGet(i, "test", "hidden") == "1" && IniGet(i, "test", "pad") == "1" && IniGet(i, "game", "redirect") == "1" && IniGet(i, "test", "width") == "640");
    CHECK(IniGet(g2, "test", "pipe") == "st2-1-g2");

    const std::string cfg = ForceGameSettings("\"GameDifficulty\" \"2\"\r\n\"PauseOnFocusLost\" \"1\"\r\n");
    CHECK(cfg == "\"GameDifficulty\" \"2\"\r\n\"PauseOnFocusLost\" \"0\"\r\n\"SyncGameObject\" \"0\"\r\n\"AutoLogin\" \"0\"\r\n\"TelemetryEnabled\" \"0\"\r\n");
}

void TestScenarios() {
    int n = 0;
    for (const auto& e : fs::directory_iterator(g_scenarios)) std::printf("%s: %zu steps\n", Utf8(e.path().stem()).c_str(), Scenario::Load(e.path()).steps.size()), ++n;
    CHECK(n >= 4);
    const fs::path f = g_work / g_case / "bad.json";
    for (const char* steps : {"[]", R"([{"wiat":"a == 1"}])", R"([{"wait":"a == 1","kill":"solo"}])", R"([{"kill":"nobody"}])", R"([{"wait":"a == 1","timout":5}])", R"([{"same":["x","y"]}])", R"([{"shot":"../x"}])"}) {
        Write(f, std::string(R"({"games":[{"name":"solo"}],"steps":)") + steps + "}");
        CHECK(Throws([&] { Scenario::Load(f); }));
    }
    Write(f, R"({"games":[{"name":"solo","save":"../../x"}],"steps":[{"sleep":1}]})");
    CHECK(Throws([&] { Scenario::Load(f); }));
    // The launcher's code may start only a guest with the launcher's settings: the host's name the user's own folders.
    for (const char* games : {R"([{"name":"host","ini":"a.ini","launcher":true},{"name":"g1"}])", R"([{"name":"host"},{"name":"g1","launcher":true}])"}) {
        Write(f, std::string(R"({"games":)") + games + R"(,"steps":[{"sleep":1}]})");
        CHECK(Throws([&] { Scenario::Load(f); }));
    }
}

void TestJournal() {
    const fs::path d = g_work / g_case, file = d / "game/winhttp.dll";
    Journal j(d / "local");
    const auto fresh = [&](const char* had) {
        fs::remove_all(d);
        Write(d / "ours.dll", "ours");
        fs::create_directories(d / "game");
        if (had) Write(file, had);
    };
    fresh("original");
    const auto time = WriteTime(file);
    j.Install(d / "ours.dll", d / "game", "1");
    CHECK(Read(file) == "ours" && j.open());
    CHECK(Throws([&] { j.Install(d / "ours.dll", d / "game", "2"); }));
    CHECK(j.Restore().ok && Read(file) == "original" && WriteTime(file) == time && !j.open());
    CHECK(j.Restore().ok && j.Restore().note.empty());

    fresh(nullptr);  // there was none
    j.Install(d / "ours.dll", d / "game", "1");
    CHECK(j.Restore().ok && !fs::exists(file));

    fresh("original");  // power cut between the journal and the change
    j.Install(d / "ours.dll", d / "game", "1");
    Write(file, "original");
    Write(d / "game/winhttp.dll.st2tmp", "our");
    CHECK(j.Restore().ok && Read(file) == "original" && !fs::exists(d / "game/winhttp.dll.st2tmp") && !j.open());

    fresh("original");  // somebody else put another file there: theirs stays
    j.Install(d / "ours.dll", d / "game", "1");
    Write(file, "a newer one");
    CHECK(j.Restore().ok && Read(file) == "a newer one" && !j.open());

    fresh("original");  // the file is in use: nothing is lost, the next try does it
    j.Install(d / "ours.dll", d / "game", "1");
    {
        const Handle busy = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(!j.Restore().ok && j.open());
    }
    CHECK(j.Restore().ok && Read(file) == "original");

    fresh("original");  // nothing to install from: nothing is changed
    CHECK(Throws([&] { j.Install(d / "missing.dll", d / "game", "1"); }));
    CHECK(Read(file) == "original" && !j.open());
}

// ---------------------------------------------------------------- cases with games

void TestOne() {
    Pc pc(false);
    pc.Scenario(kSolo, R"([
        {"wait":["game_state.phase == title","around.desktop has st2-"],"timeout":10,"text":"title"},
        {"check":["around.winhttp == ours","around.dll == \"the mod\"","around.app == 3280350/3280350","around.args has -nolauncher","around.args has -noStreamline","around.cwd_is_game_folder == true",
                  "around.below_normal == true","around.cpus_left_free == 1","state == off"]},
        {"send":"start continue"}, {"wait":"game_state.phase == world"}, {"sleep":0.2},
        {"send":"nonsense","expect":"ok == false"}, {"shot":"world"}])", R"("leave_cpus":1,"user_settings":true,)");
    CHECK(pc.Do(L"check s") == 0 && pc.Do(L"check s.json") == 0 && !fs::exists(pc.root / "testenv-runs"));
    const std::wstring fake = std::exchange(pc.exe, L"DS2.exe");  // other Documents would leave the real saves unwatched
    CHECK(pc.Do(L"check s") == 2 && Read(pc.root / "console.txt").find("--tag and --documents are for a fake game") != std::string::npos);
    pc.exe = fake;
    CHECK(pc.Do(L"run s") == 0);
    pc.Clean("<none>");
    const fs::path run = pc.RunDir(), docs = run / "solo/sandbox/Documents/DEATH STRANDING 2 - ON THE BEACH/76561190000000001";
    CHECK(Read(docs / "manualsave4.dat") == "seed" && !fs::exists(docs / "checkpointsave0.dat"));
    CHECK(Read(docs / "game_settings.cfg").starts_with("\"GameDifficulty\" \"2\"\r\n\"PauseOnFocusLost\" \"0\""));
    CHECK(fs::exists(run / "shots/world-solo.png") && Lines(Read(run / "steps.jsonl")).size() == 7);
    const Json r = pc.Result();
    CHECK(r["verdict"].s == "pass" && r["games"]["solo"]["state"].s == "quit" && r["games"]["solo"]["peak_ram_mb"].n > 0 && r["games"]["solo"]["fps"]["max"].n == 30.5);
    std::printf("UI limits in force: %s\n", Json::parse(Read(run / "solo/status.json"))["around"]["ui_limits"].s.c_str());
    // one copy of the user's saves; list, show, prune
    CHECK(Read(fs::directory_iterator(pc.root / "testenv-local/saves-backup")->path() / "76561190000000001/checkpointsave0.dat") == "my save");
    CHECK(pc.Do(L"list") == 0 && pc.Do(L"show last") == 0 && pc.Do(L"prune --keep 1") == 0 && fs::exists(run));
    CHECK(pc.Do(L"prune --keep five") == 2 && pc.Do(L"prune") == 2 && fs::exists(run));  // a typing error deletes nothing
    CHECK(pc.Do(L"prune --keep 0") == 0 && !fs::exists(run));
}

void TestTwo() {
    Pc pc;
    pc.Scenario(kTwo, R"([{"wait":["game_state.phase == world","session.players == 2","players.*.state == here"],"timeout":10}, {"same":"game_state.pos"},
        {"same":["host:game_state.area","g1:game_state.area"]}, {"same":["host:session.players","g1:game_state.pos.1"],"tolerance":0.5},
        {"check":"role == guest","game":"g1"}, {"shot":"both"}])");
    CHECK(pc.Do(L"run s") == 0);
    pc.Clean();
    CHECK(fs::exists(pc.RunDir() / "shots/both-g1.png") && fs::exists(pc.RunDir() / "shots/both-host.png"));
    // the same with a guest's st2.ini as a launcher wrote it
    Write(pc.root / "launcher.ini", "[session]\nrole=guest\nname=Launched\n[game]\nstart=join\nredirect=0\noffline=1\n[test]\nmute=0\n");
    CHECK(pc.Do(L"run s --ini g1=\"" + (pc.root / "launcher.ini").native() + L"\"") == 0);
    pc.Clean();
    const std::string ini = Read(pc.RunDir() / "g1/st2.ini");
    CHECK(IniGet(ini, "session", "name") == "Launched" && IniGet(ini, "session", "secret").empty() && IniGet(ini, "game", "redirect") == "1" && IniGet(ini, "test", "mute") == "1");
}

void TestEight() {
    Pc pc;
    std::string games;
    for (int i = 0; i < 8; ++i) games += (i ? ",{\"name\":\"g" + std::to_string(i) : std::string("[{\"name\":\"host")) + "\",\"set\":{\"game\":{\"start\":\"continue\"}}}";
    pc.Scenario(games + "]", R"([{"wait":["session.players == 8","players.# == 7"],"timeout":20}, {"send":"ping"}])");
    CHECK(pc.Do(L"run s") == 0);
    pc.Clean();
    CHECK(pc.Result()["games"].o.size() == 8);
}

void TestReconnect() {
    Pc pc;
    pc.Scenario(R"([{"name":"host"},{"name":"g1"},{"name":"g2","autostart":false}])", R"([{"wait":"session.players == 2","timeout":10}, {"send":"fake error","game":"g1"}, {"kill":"g1"}, {"wait":"session.players == 1"}, {"start":"g1"},
        {"wait":"session.players == 2","timeout":10}, {"start":"g2"}, {"wait":"session.players == 3","timeout":10}, {"quit":"g1"}, {"wait":"session.players == 2"}, {"send":"fake mute","game":"g2"}, {"quit":"g2"}, {"wait":"session.players == 1"}])");
    CHECK(pc.Do(L"run s") == 0);
    pc.Clean();
    const Json r = pc.Result();
    CHECK(r["games"]["g1"]["starts"].n == 2 && r["games"]["g2"]["starts"].n == 1 && r["games"]["g1"]["log_errors"].a.size() == 1 && fs::exists(pc.RunDir() / "g1/st2.start1.log"));
}

void TestCrash() {
    Pc pc;
    pc.Scenario(kTwo, R"([{"wait":"session.players == 2","timeout":10}, {"send":"fake crash","game":"g1","timeout":5}, {"sleep":1}])");
    CHECK(pc.Do(L"run s") == 1);
    pc.Clean();
    const Json r = pc.Result(), &g1 = r["games"]["g1"];
    CHECK(r["reason"].s == "g1 crashed (0xC0000005)" && r["steps"].a.size() == 2 && !r["steps"].a[1]["ok"].b);
    CHECK(g1["state"].s == "crashed" && g1["exit_code"].s == "0xC0000005" && g1["crash_dumps"].a.size() == 1 && g1["crash_dumps"].a[0].s == "g1/crash/fake.dmp");
    CHECK(g1["log_errors"].a.size() == 1 && g1["last_log"].a.size() == 2 && r["games"]["host"]["state"].s == "quit");
    CHECK(fs::exists(pc.RunDir() / "shots/end-host.png"));  // a last look at the others
}

void TestBootCrash() {
    Pc pc;
    pc.Scenario(R"([{"name":"solo","set":{"test":{"fake":"crash"}}}])", R"([{"wait":"game_state.phase == title"}])");
    CHECK(pc.Do(L"run s") == 1);
    pc.Clean();
    CHECK(pc.Result()["reason"].s == "solo crashed (0xC0000005)");
}

void TestHang() {
    Pc pc;
    pc.Scenario(kTwo, R"([{"wait":"session.players == 2","timeout":10}, {"send":"fake hang","game":"host"}, {"wait":"game_state.phase == title","timeout":20}])");
    CHECK(pc.Do(L"run s") == 1);
    pc.Clean();
    const Json r = pc.Result();
    CHECK(r["reason"].s.starts_with("host hangs") && r["games"]["host"]["state"].s == "hung" && r["games"]["host"]["last_log"].a.size() == 1);
    CHECK(fs::file_size(pc.RunDir() / "host/crash/hung.dmp") > 1000);
}

void TestKilled() {  // the supervisor itself is killed
    Pc pc;
    pc.Scenario(kTwo, R"([{"sleep":25}])");
    pc.Start(L"run s");
    pc.Await([&] { return pc.Running() == 2 && Read(pc.game / "winhttp.dll") == "ours"; });
    TerminateProcess(pc.process, 77);
    CHECK(pc.End() == 77);
    pc.Await([&] { return pc.Running() == 0; });
    CHECK(Read(pc.game / "winhttp.dll") == "ours");
    CHECK(pc.Do(L"restore") == 0);
    pc.Clean();
    // and without "restore" the next run does it
    pc.Start(L"run s");
    pc.Await([&] { return pc.Running() == 2; });
    TerminateProcess(pc.process, 77);
    pc.End();
    pc.Await([&] { return pc.Running() == 0; });
    pc.Scenario(kSolo, R"([{"wait":"state == off"}])");
    CHECK(pc.Do(L"run s") == 0);
    pc.Clean();
}

void TestClosed() {  // Ctrl+C or Ctrl+Break in its console
    Pc pc;
    pc.Scenario(kTwo, R"([{"sleep":25}])");
    pc.Start(L"run s");
    pc.Await([&] { return pc.Running() == 2; });
    FreeConsole();
    CHECK(AttachConsole(pc.pid));
    CHECK(GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, pc.pid));
    FreeConsole();
    CHECK(pc.End() == 3);
    pc.Clean();
}

void TestAsked() {  // steps from outside, during a sleep
    Pc pc;
    pc.Scenario(kTwo, R"([{"wait":"session.players == 2","timeout":10}, {"sleep":25}])");
    pc.Start(L"run s");
    pc.Await([&] { return pc.Running() == 2 && Read(pc.RunDir() / "steps.jsonl").find("wait") != std::string::npos; });
    const auto ask = [&](const char* step) {
        Write(pc.RunDir() / "next-step.tmp", step);
        fs::rename(pc.RunDir() / "next-step.tmp", pc.RunDir() / "next-step.json");
        pc.Await([&] { return !fs::exists(pc.RunDir() / "next-step.json"); });
    };
    ask(R"({"kill":"g1"})");
    CHECK(pc.Running() == 1);
    ask(R"({"start":"g9"})");      // no such game: noted, the run goes on
    ask(R"({"start":"g1"})");
    CHECK(pc.Running() == 2);
    const Handle first = std::move(pc.process);
    CHECK(pc.Do(L"stop") == 0);
    pc.Clean();
    const Json r = pc.Result();
    CHECK(r["steps"].a.size() == 5 && r["steps"].a[1]["ok"].b && !r["steps"].a[2]["ok"].b && r["steps"].a[3]["ok"].b && r["games"]["g1"]["starts"].n == 2);
}

void TestStop() {
    Pc pc;
    pc.Scenario(kTwo, R"([{"sleep":25}])");
    CHECK(pc.Do(L"stop") == 0);  // nothing runs
    pc.Start(L"run s");
    pc.Await([&] { return pc.Running() == 2; });
    const Handle first = std::move(pc.process);
    CHECK(pc.Do(L"run s") == 2);      // one at a time
    CHECK(pc.Do(L"restore") == 2);
    CHECK(pc.Do(L"stop 20200101-000000-other") == 2 && pc.Running() == 2);
    CHECK(pc.Do(L"stop " + pc.RunDir().filename().native()) == 0);
    DWORD code = 0;
    CHECK(WaitForSingleObject(first, 2000) == WAIT_OBJECT_0 && GetExitCodeProcess(first, &code) && code == 3);
    pc.Clean();
    CHECK(pc.Result()["verdict"].s == "stopped");
}

void TestForeign() {  // the user's own game: refuse, and never end it
    Pc pc;
    pc.Scenario(kSolo, R"([{"wait":"state == off"}])");
    STARTUPINFOW si{.cb = sizeof(si)};
    PROCESS_INFORMATION pi{};
    CHECK(CreateProcessW((pc.game / pc.exe).c_str(), nullptr, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));
    const Handle own = pi.hProcess, thread = pi.hThread;
    CHECK(pc.Do(L"run s") == 2);
    CHECK(pc.Result()["verdict"].s == "refused" && Read(pc.game / "winhttp.dll") == "original");
    CHECK(WaitForSingleObject(own, 0) == WAIT_TIMEOUT);
    TerminateProcess(own, 0);  // ours after all
}

void TestSaves() {  // a game that writes into the user's own folder
    Pc pc;
    const std::string path = Json(Utf8(pc.saves / "checkpointsave1.dat")).dump();
    pc.Scenario(kTwo, R"([{"wait":"session.players == 2","timeout":10}, {"send":"fake touch )" + path.substr(1, path.size() - 2) + R"(","game":"g1"}, {"sleep":10}])");
    CHECK(pc.Do(L"run s") == 4);
    pc.Clean();
    const Json r = pc.Result();
    CHECK(r["verdict"].s == "fail" && r["reason"].s.starts_with("YOUR REAL SAVES") && r["safety"]["saves_changed"].a.size() == 1 && r["safety"]["put_back"].b);
    // The same while it is quitting, after the last step: it is ended at once, not after quit_timeout.
    pc.Scenario(kSolo, R"([{"wait":"state == off"}, {"send":"fake late )" + path.substr(1, path.size() - 2) + R"("}])", R"("quit_timeout":20,)");
    const ULONGLONG t0 = GetTickCount64();
    CHECK(pc.Do(L"run s") == 4 && GetTickCount64() - t0 < 10000);
    pc.Clean();
    CHECK(pc.Result()["verdict"].s == "fail" && pc.Result()["reason"].s.starts_with("YOUR REAL SAVES") && pc.Result()["games"]["solo"]["state"].s == "killed");
}

void TestBadStep() {
    Pc pc;
    pc.Scenario(kSolo, R"([{"wait":"game_state.phase == title","timeout":10}, {"check":"game_state.area == 7"}, {"sleep":9}])");
    CHECK(pc.Do(L"run s") == 1);
    pc.Clean();
    CHECK(pc.Result()["reason"].s == "step 2 (check game_state.area == 7): solo: game_state.area is 200");
    pc.Scenario(kSolo, R"([{"wait":"game_state.phase == world","timeout":3}])");
    CHECK(pc.Do(L"run s") == 1);
    CHECK(pc.Result()["reason"].s.find("game_state.phase is title") != std::string::npos);
    pc.Clean();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 6) return std::printf("see the top of testenv_tests.cpp\n"), 2;
    g_case = Utf8(argv[1]);
    g_supervisor = argv[2], g_fake = argv[3], g_scenarios = argv[4], g_work = argv[5];
    const std::pair<const char*, void (*)()> cases[] = {
        {"json", TestJson}, {"condition", TestCondition}, {"ini", TestIni}, {"scenarios", TestScenarios}, {"journal", TestJournal}, {"one", TestOne}, {"two", TestTwo},
        {"eight", TestEight}, {"reconnect", TestReconnect}, {"crash", TestCrash}, {"bootcrash", TestBootCrash}, {"hang", TestHang}, {"killed", TestKilled}, {"closed", TestClosed},
        {"stop", TestStop}, {"foreign", TestForeign}, {"saves", TestSaves}, {"badstep", TestBadStep}, {"asked", TestAsked}};
    for (const auto& [name, run] : cases)
        if (g_case == name) return run(), std::printf("ok\n"), 0;
    return std::printf("no such case\n"), 2;
}
