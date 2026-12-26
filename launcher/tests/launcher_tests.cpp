// The launcher without its window, on folders made for the test. Usage: launcher_tests <group> [<program>]
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "../logic/json.hpp"
#include "../logic/launcher.hpp"
#include "../logic/report.hpp"

using namespace st2;

namespace {
int g_bad = 0, g_checks = 0;
#define CHECK(x) (++g_checks, (x) ? void() : (++g_bad, void(std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x))))
template <class A, class B> void Same(const A& a, const B& b, int line) {
    ++g_checks;
    if (a == b) return;
    ++g_bad;
    std::printf("line %d: got \"%s\", expected \"%s\"\n", line, std::string(a).c_str(), std::string(b).c_str());
}
#define SAME(a, b) Same(std::string(a), std::string(b), __LINE__)

// A folder of its own, gone at the end.
struct Temp {
    fs::path dir;
    Temp() {
        dir = fs::temp_directory_path() / (L"st2-launcher-test-" + std::to_wstring(GetCurrentProcessId()));
        fs::remove_all(dir);
        fs::create_directories(dir);
    }
    ~Temp() { std::error_code ec; fs::remove_all(dir, ec); }
    void Put(const fs::path& p, std::string_view text) const { fs::create_directories((dir / p).parent_path()); CHECK(WriteFile(dir / p, text)); }
    std::string Get(const fs::path& p) const { return ReadFile(dir / p).value_or("(none)"); }
    bool Has(const fs::path& p) const { return fs::exists(dir / p); }
};

constexpr char kSecret[] = "7QK2MX9RT4PB8WZ3HCNA", kOther[] = "K4M8TW2ZR6XC0VJ5DQ9P", kHostId[] = "76561197960291111";
const std::string kOurs = std::string("MZ ours ") + std::string("S\0T\0" "2\0_\0D\0I\0R\0", 14) + " v1";

// ---------------------------------------------------------------- groups
void TestIni() {
    const std::string text = "; mine\n[session]\nrole=host            ; host, guest\nname=\nodd line\nunknown=7\n\n[test]\nhidden=1\n";
    Ini ini = Ini::Parse(text);
    SAME(ini.Text(), text);
    SAME(ini.Get("session", "role"), "host");
    SAME(ini.Get("SESSION", "Role"), "host");
    SAME(ini.Get("session", "hidden", "none"), "none");
    SAME(Ini::Parse("[a]\nx=                ; empty: the Steam name").Get("a", "x"), "");
    ini.Set("session", "role", "guest");
    ini.Set("session", "secret", "ABC");
    ini.Set("game", "redirect", "1");
    SAME(ini.Text(), "; mine\n[session]\nrole=guest ; host, guest\nname=\nodd line\nunknown=7\nsecret=ABC\n\n[test]\nhidden=1\n\n[game]\nredirect=1\n");
    SAME(Ini::Parse(ini.Text()).Text(), ini.Text());
    SAME(Ini::Parse("\xEF\xBB\xBF[a]\r\nx=1\r\ny=2").Get("a", "y"), "2");
    SAME(Ini::Parse("").Text(), "");

    const auto j = ParseJson(R"({"a":[1,-2.5e1,true,null],"s":"x\u00e9\ud83d\ude00\n\"","o":{"k":false}})");
    CHECK(j && (*j)["a"].items.size() == 4 && (*j)["a"].items[1].Num() == -25 && (*j)["a"].items[2].Bool());
    if (j) SAME((*j)["s"].Str(), "x\xC3\xA9\xF0\x9F\x98\x80\n\"");
    CHECK(j && (*j)["no"]["such"]["key"].Is(Json::Type::null));
    for (const char* bad : {"", "{", "{\"a\"}", "[1,]", "{\"a\":1} x", "\"abc", "nope"}) CHECK(!ParseJson(bad));
    CHECK(!ParseJson(std::string(1000, '[')));
}

void TestVdf() {
    Temp t;
    const std::string lib = PathText(t.dir / L"Games D");
    std::string escaped;
    for (const char c : lib) { escaped += c; if (c == '\\') escaped += c; }
    // Steam's own list does not name the game: only the manifest counts.
    t.Put(L"Steam/steamapps/libraryfolders.vdf", "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"C:\\\\Nowhere\"\n\t}\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"" + escaped + "\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"10\"\t\t\"5\"\n\t\t}\n\t}\n}\n");
    CHECK(SteamLibraries(t.dir / L"Steam").size() == 3);
    CHECK(FindGame(t.dir / L"Steam").dir.empty());
    const auto manifest = [](const char* build, const char* flags) {
        return std::string("\"AppState\"\n{\n\t\"appid\"\t\t\"3280350\"\n\t\"StateFlags\"\t\t\"") + flags + "\"\n\t\"installdir\"\t\t\"DEATH STRANDING 2 - ON THE BEACH\"\n\t\"buildid\"\t\t\"" + build + "\"\n\t\"UserConfig\"\n\t{\n\t\t\"buildid\"\t\t\"1\"\n\t}\n}\n";
    };
    const fs::path game = L"Games D/steamapps/common/DEATH STRANDING 2 - ON THE BEACH";
    t.Put(L"Games D/steamapps/appmanifest_3280350.acf", manifest("23923251", "4"));
    CHECK(FindGame(t.dir / L"Steam").dir.empty());                       // the manifest alone is not a game
    t.Put(game / L"DS2.exe", "x");
    Game g = FindGame(t.dir / L"Steam");
    CHECK(fs::equivalent(g.dir, t.dir / game));
    SAME(g.build, kKnownBuild);
    CHECK(!g.updating);
    t.Put(L"Games D/steamapps/appmanifest_3280350.acf", manifest("24000000", "1026"));
    for (const fs::path& picked : {game, game / L"DS2.exe", game.parent_path()}) {
        g = GameAt(t.dir / picked);
        CHECK(!g.dir.empty() && fs::equivalent(g.dir, t.dir / game));
        SAME(g.build, "24000000");
        CHECK(g.updating);
    }
    CHECK(GameAt(t.dir / L"Steam").dir.empty());
    CHECK(GameAt(t.dir / L"not there").dir.empty());
    t.Put(L"Copy/DS2.exe", "x");
    CHECK(!GameAt(t.dir / L"Copy").dir.empty() && GameAt(t.dir / L"Copy").build.empty());   // not Steam's: the build is unknown

    t.Put(L"Steam/config/loginusers.vdf", "\"users\"\n{\n\t\"76561197960265738\"\n\t{\n\t\t\"PersonaName\"\t\t\"Old \\\"One\\\"\"\n\t\t\"Timestamp\"\t\t\"100\"\n\t}\n\t\"76561197960265748\"\n\t{\n\t\t\"PersonaName\"\t\t\"New\"\n\t\t\"Timestamp\"\t\t\"200\"\n\t}\n}\n");
    SAME(FindAccount(t.dir / L"Steam", 10).name, "Old \"One\"");
    SAME(FindAccount(t.dir / L"Steam", 0).name, "New");
    CHECK(FindAccount(t.dir / L"Steam", 4660).id == 76561197960265748ull);   // a left-over number that is nobody's
    CHECK(FindAccount(t.dir / L"no", 10).id == kSteamIdBase + 10);
    CHECK(FindAccount(t.dir / L"no", 0).id == 0);
    CHECK(ParseVdf("\"a\" { \"b\" \"c\"").Find("a") != nullptr);             // cut off: what is there counts
}

void TestCode() {
    const std::string good = HostCode(kOther, kHostId, "0.1.0");
    CodeCheck c = CheckCode(good, kSecret, "0.1.0");
    CHECK(c.state == CodeState::good);
    SAME(c.code.address, kHostId);
    CHECK(CheckCode("hey, join me:  " + Lower(good) + " \r\n", kSecret, "0.1.0").state == CodeState::good);
    CHECK(CheckCode("", kSecret, "0.1.0").state == CodeState::empty);
    CHECK(CheckCode("hello", kSecret, "0.1.0").state == CodeState::bad);
    std::string typo = good;
    typo[6] = typo[6] == 'A' ? 'B' : 'A';
    CHECK(CheckCode(typo, kSecret, "0.1.0").state == CodeState::bad);
    CHECK(CheckCode(good, kOther, "0.1.0").state == CodeState::own);
    c = CheckCode(good, kSecret, "0.2.0");
    CHECK(c.state == CodeState::version && c.text.find("0.1.0") != c.text.npos && c.text.find("The host has to update") != c.text.npos);
    c = CheckCode(HostCode(kOther, kHostId, "0.10.0"), kSecret, "0.9.1");
    CHECK(c.state == CodeState::version && c.text.find("on this PC") != c.text.npos);
    CHECK(CheckCode(HostCode(kOther, kHostId, ""), kSecret, "0.1.0").state == CodeState::good);
    CHECK(CheckCode(HostCode(kOther, "192.168.1.5:27020", "0.1.0"), kSecret, "0.1.0").state == CodeState::good);
    SAME(HostCode(kOther, "", "0.1.0"), "");
    CHECK(CompareVersions("1.0", "1.0.0") == 0 && CompareVersions("0.10", "0.9") > 0 && CompareVersions("0.1.0", "0.1.1") < 0);
    CHECK(ValidSecret(NewSecret(RandomBytes)) && !ValidSecret("short") && !ValidSecret("7QK2MX9RT4PB8WZ3HCNI"));
}

// The mod's own saves of sessions, and what a start as host does with them.
void TestSaves() {
    CHECK(ValidStart("session:0") && ValidStart("session:1") && !ValidStart("session:2") && !ValidStart("session:"));
    Temp t;
    const std::uint64_t id = 76561197960265738ull;
    const auto find = [&] { return FindSaves(t.dir / L"docs", t.dir / L"st2", id); };
    const auto put = [&](int n, std::uint64_t session, std::int64_t ms, std::size_t lost) {
        kept::Head h;
        h.session = session;
        h.unix_ms = ms;
        h.bytes = 100;
        t.Put(fs::path(L"st2") / kept::kFolder / kept::kNames[n], std::string(reinterpret_cast<const char*>(&h), sizeof h) + std::string(100 - lost, 'x'));
    };
    const std::int64_t now = UnixMs();
    State s;
    s.saves = find();
    CHECK(s.saves.last < 0 && !s.saves.newer());
    SAME(StartValue(s), "continue");
    t.Put(fs::path(L"docs") / L"DEATH STRANDING 2 - ON THE BEACH" / std::to_wstring(id) / L"autosave3.dat", "x");
    put(0, 5, now - 7200000, 0);
    s.saves = find();
    CHECK(s.saves.last == 0 && s.saves.before < 0 && !s.saves.newer() && std::abs(s.saves.game_ms - now) < 60000);
    SAME(StartValue(s), "continue");                            // the game saved later
    put(1, 6, now + 60000, 0);
    s.saves = find();
    CHECK(s.saves.last == 1 && s.saves.before == 0 && s.saves.newer());
    SAME(StartValue(s), "session:1");
    s.begin = Begin::session_before;
    SAME(StartValue(s), "session:0");
    s.begin = Begin::game_save;
    SAME(StartValue(s), "continue");
    s.begin.reset();
    s.set.continue_save = false;
    SAME(StartValue(s), "menu");
    s.set.continue_save = true;
    put(1, 6, now + 60000, 1);                                  // cut off: the one before it counts
    s.saves = find();
    CHECK(s.saves.last == 0 && s.saves.before < 0);
    CHECK(When(now, now).starts_with("today at ") && When(now - 86400000, now).starts_with("yesterday at ") && When(now - 9 * 86400000ll, now).starts_with("20"));
}

void TestSession() {
    Temp t;
    // Settings: written, read, and what somebody added stays.
    t.Put(L"launcher.ini", "; note\n[launcher]\nextra=1\nport=99\nmax_players=300\nhost_secret=bad\n");
    Settings s = LoadSettings(t.dir / L"launcher.ini");
    CHECK(s.port == kDefaultPort && s.max_players == kUsualPlayers && s.host_secret.empty() && s.model == "sam" && !s.lan && s.continue_save);
    s = {Role::guest, kSecret, "code", "Sam; the \n porter", "tomorrow", true, 30000, "10.0.0.2", 12, false, L"C:\\Spiele\\\u00d6"};
    CHECK(SaveSettings(t.dir / L"launcher.ini", s));
    CHECK(t.Get(L"launcher.ini").find("; note\n[launcher]\nextra=1\n") == 0);
    s.name = CleanName(s.name);
    CHECK(SaveSettings(t.dir / L"launcher.ini", s));
    const Settings r = LoadSettings(t.dir / L"launcher.ini");
    CHECK(r.role == Role::guest && r.host_secret == kSecret && r.lan && r.port == 30000 && r.max_players == 12 && !r.continue_save && r.game_dir == s.game_dir && r.lan_address == "10.0.0.2");
    SAME(r.name, "Sam the  porter");
    SAME(CleanName(std::string(100, 'a')), std::string(32, 'a'));

    // A host plays on the real saves.
    Ini ini = Ini::Parse("[session]\ntoken=77\n[test]\npipe=x ; keep\n");
    Session h;
    h.code.secret = kSecret;
    h.name = "Sam";
    h.version = "0.1.0";
    WriteSession(ini, h);
    SAME(ini.Text(), std::string("[session]\ntoken=77\nrole=host\ntransport=steam\nsecret=") + kSecret +
                         "\nhost=\nport=27020\nloopback=0\nname=Sam\nmax_players=8\nmodel=sam\nversion=0.1.0\n[test]\npipe=x ; keep\n\n[game]\nredirect=0\nstart=continue\noffline=1\n");
    // A guest never does.
    Session g;
    g.role = Role::guest;
    g.version = "0.1.0";
    g.start = "menu";
    CHECK(ParseCode(HostCode(kOther, kHostId, "0.1.0"), g.code) == CodeStatus::ok);
    WriteSession(ini, g);
    SAME(ini.Get("game", "redirect"), "1");
    SAME(ini.Get("game", "start"), "join");
    SAME(ini.Get("session", "host"), kHostId);
    SAME(ini.Get("session", "secret"), kOther);
    SAME(ini.Get("session", "token"), "77");
    SAME(ini.Get("test", "pipe"), "x");
    CHECK(ParseCode(HostCode(kOther, "192.168.1.5:30001", "0.1.0"), g.code) == CodeStatus::ok);
    WriteSession(ini, g);
    SAME(ini.Get("session", "transport"), "udp");
    SAME(ini.Get("session", "host"), "192.168.1.5:30001");
    SAME(ini.Get("session", "port"), "30001");
    // Back to host: the sandbox is off again.
    WriteSession(ini, h);
    SAME(ini.Get("game", "redirect"), "0");
    SAME(ini.Get("session", "host"), "");
    // The token: made when there is none, then kept.
    for (const char* bad : {"", "token=0\n", "token=abc\n", "token=99999999999999999999999\n"}) {
        Ini fresh = Ini::Parse(std::string("[session]\n") + bad);
        WriteSession(fresh, g);
        const std::string token = fresh.Get("session", "token");
        CHECK(std::strtoull(token.c_str(), nullptr, 10) > 0 && std::to_string(std::strtoull(token.c_str(), nullptr, 10)) == token);
        WriteSession(fresh, g);
        SAME(fresh.Get("session", "token"), token);
    }

    // The guest's options go into the sandbox, saves do not, and his own folder stays as it is.
    const fs::path game = fs::path(L"DEATH STRANDING 2 - ON THE BEACH") / L"76561197960265738";
    t.Put(L"docs" / game / L"game_settings.cfg", "mine");
    t.Put(L"docs" / game / L"checkpointsave0.dat", "save");
    const auto copy = [&] { CopyGuestOptions(t.dir / L"docs", t.dir / L"st2", 76561197960265738ull); };
    const fs::path box = L"st2/sandbox/Documents" / game;
    copy();
    SAME(t.Get(box / L"game_settings.cfg"), "mine");
    CHECK(!t.Has(box / L"bindings.cfg") && !t.Has(box / L"checkpointsave0.dat"));
    const auto later = [&](const fs::path& p, int s) { fs::last_write_time(t.dir / p, fs::file_time_type::clock::now() + std::chrono::seconds(s)); };
    t.Put(box / L"game_settings.cfg", "changed as a guest");
    later(box / L"game_settings.cfg", 10);
    copy();
    SAME(t.Get(box / L"game_settings.cfg"), "changed as a guest");
    t.Put(L"docs" / game / L"game_settings.cfg", "newer at home");
    later(L"docs" / game / L"game_settings.cfg", 20);
    copy();
    SAME(t.Get(box / L"game_settings.cfg"), "newer at home");
    SAME(t.Get(L"docs" / game / L"checkpointsave0.dat"), "save");
}

void TestInstall() {
    Temp t;
    t.Put(L"mod/winhttp.dll", kOurs);
    fs::create_directories(t.dir / L"game");
    const fs::path ship = t.dir / L"mod/winhttp.dll", game = t.dir / L"game";
    std::string why;
    CHECK(CheckModFile(ship, game) == ModFile::missing);
    CHECK(Install(ship, game, false, why) && CheckModFile(ship, game) == ModFile::current);
    CHECK(Install(ship, game, false, why));
    t.Put(L"mod/winhttp.dll", kOurs + " v2");
    CHECK(CheckModFile(ship, game) == ModFile::old);
    CHECK(Install(ship, game, false, why) && CheckModFile(ship, game) == ModFile::current);
    CHECK(!t.Has(L"game/winhttp.dll.before-st2"));                       // our own old file is not worth keeping
    CHECK(Uninstall(game, why) && fs::is_empty(game));
    CHECK(Uninstall(game, why));

    // Somebody else's file: only with permission, kept, and back afterwards.
    t.Put(L"game/winhttp.dll", "MZ other mod");
    CHECK(CheckModFile(ship, game) == ModFile::foreign);
    CHECK(!Install(ship, game, false, why) && !why.empty());
    SAME(t.Get(L"game/winhttp.dll"), "MZ other mod");
    CHECK(Uninstall(game, why));
    SAME(t.Get(L"game/winhttp.dll"), "MZ other mod");
    CHECK(Install(ship, game, true, why) && CheckModFile(ship, game) == ModFile::current);
    SAME(t.Get(L"game/winhttp.dll.before-st2"), "MZ other mod");
    t.Put(L"game/winhttp.dll", "MZ newer other mod");
    CHECK(Install(ship, game, true, why));
    SAME(t.Get(L"game/winhttp.dll.before-st2"), "MZ other mod");
    SAME(t.Get(L"game/winhttp.dll.before-st2-2"), "MZ newer other mod");
    CHECK(Uninstall(game, why));
    SAME(t.Get(L"game/winhttp.dll"), "MZ newer other mod");

    // A file that cannot even be read is not "removed".
    const HANDLE locked = CreateFileW((game / L"winhttp.dll").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(!Uninstall(game, why) && !why.empty());
    CloseHandle(locked);

    // The game holds the file: a sentence, and nothing is lost.
    fs::remove(game / L"winhttp.dll");
    CHECK(Install(ship, game, false, why));
    t.Put(L"mod/winhttp.dll", kOurs + " v3");
    const HANDLE held = CreateFileW((game / L"winhttp.dll").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(!Install(ship, game, false, why) && why.find("Close the game") != why.npos);
    CHECK(!Uninstall(game, why) && why.find("Close the game") != why.npos);
    CloseHandle(held);
    SAME(t.Get(L"game/winhttp.dll"), kOurs + " v2");
    CHECK(!t.Has(L"game/winhttp.dll.new"));
}

// A whole start with a fake game: install, st2.ini, environment, status, end.
void TestStart(const fs::path& fake) {
    Temp t;
    t.Put(L"mod/winhttp.dll", kOurs);
    t.Put(L"mod/st2.dll", "MZ the mod");
    fs::create_directories(t.dir / L"game");
    fs::copy_file(fake, t.dir / L"game/launcher_fake_game.exe");
    const fs::path instance = t.dir / L"in stance";
    Launcher l({t.dir / L"mod", instance, t.dir / L"docs"}, "0.1.0");
    CHECK(ValidSecret(l.s.set.host_secret));
    SAME(Launcher({t.dir / L"mod", instance, t.dir / L"docs"}, "0.1.0").s.set.host_secret, l.s.set.host_secret);   // the code stays
    const std::string before = l.s.set.host_secret;
    l.NewCode();
    CHECK(l.s.set.host_secret != before);

    JoinCode code;
    CHECK(ParseCode(HostCode(kOther, kHostId, "0.1.0"), code) == CodeStatus::ok);
    std::string why;
    CHECK(l.Start(Role::guest, code, false, why) == Started::no && !why.empty());        // no game, no Steam
    CHECK(Notices(l.s).size() == 2);
    l.s.game = {t.dir / L"game", t.dir / L"game/launcher_fake_game.exe", "1", false};
    l.s.steam = {{}, true, true, {76561197960265738ull, "Porter"}};
    CHECK(Notices(l.s).size() == 1 && !Notices(l.s)[0].blocks);                          // an unknown build is a warning
    t.Put(L"game/winhttp.dll", "MZ other mod");
    CHECK(l.Start(Role::guest, code, false, why) == Started::foreign_dll && l.s.play == Play::idle);
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"1500");
    SetEnvironmentVariableW(L"ST2_DIR", L"must be replaced");
    CHECK(l.Start(Role::guest, code, true, why) == Started::yes);
    SAME(why, "");
    CHECK(l.s.play == Play::starting);
    for (int i = 0; i < 40 && l.s.play == Play::starting; ++i) { Sleep(50); l.ReadLive(); }
    CHECK(l.s.play == Play::running && l.s.live.state == "joining" && l.s.role == Role::guest);
const std::string dir = PathText(t.dir);
    SAME(t.Get(instance / L"started.txt"), "\"" + PathText(l.s.game.exe) + "\" -nolauncher\n" + PathText(instance) + "\n" + PathText(instance / L"st2.dll") + "\n3280350\n3280350\n" + dir + "\\game\n");
    SAME(t.Get(instance / L"st2.dll"), "MZ the mod");
    for (int i = 0; i < 60 && l.s.play == Play::running; ++i) { Sleep(50); l.ReadLive(); }
    CHECK(l.s.play == Play::closed && l.s.after.empty());
    const Ini ini = Ini::Parse(t.Get(instance / L"st2.ini"));
    SAME(ini.Get("session", "role"), "guest");
    SAME(ini.Get("game", "redirect"), "1");
    SAME(t.Get(L"game/winhttp.dll.before-st2"), "MZ other mod");
    SAME(LoadSettings(instance / L"launcher.ini").join_code, FormatCode(code));

    // As host; the status of the last game must not count for this one. It ends before it reports: that is worth a word.
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"0");
    CHECK(l.Start(Role::host, {}, false, why) == Started::yes);
    SAME(l.s.live_code, HostCode(l.s));
    l.ReadLive();
    CHECK(l.s.play == Play::starting);
    SAME(Ini::Parse(t.Get(instance / L"st2.ini")).Get("game", "redirect"), "0");
    Sleep(1000);
    // A launcher that is opened while the game runs finds it, with the code the game was started with.
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"2500");
    l.s.set.lan = true;
    l.s.lan = {{"192.168.1.5", "Ethernet"}};
    l.s.play = Play::closed;
    CHECK(l.Start(Role::host, {}, false, why) == Started::yes);
    const std::string lan_code = HostCode(l.s);
    Launcher second({t.dir / L"mod", instance, t.dir / L"docs"}, "0.1.0");
    second.s.game = l.s.game;
    second.s.steam = l.s.steam;
    second.s.lan = l.s.lan;
    second.s.set.lan = false;
    for (int i = 0; i < 40 && second.s.play != Play::running; ++i) { Sleep(50); second.ReadLive(); }
    CHECK(second.s.play == Play::running && second.s.live.valid);
    SAME(second.s.live_code, second.s.role == Role::host ? lan_code : "");
    t.Put(L"in stance/crash/a.txt", "x");
    for (int i = 0; i < 80 && second.s.play == Play::running; ++i) { Sleep(50); second.ReadLive(); }
    CHECK(second.s.play == Play::closed && second.s.after.size() == 1 && second.s.after[0].title == "The game crashed");
    CHECK(l.Remove(why));
    SAME(t.Get(L"game/winhttp.dll"), "MZ other mod");
}

void TestStatus() {
    const std::int64_t now = 1735000100000;
    CHECK(!ReadStatus("", "Sam", now).valid && !ReadStatus("{\"v\":1", "Sam", now).valid && !ReadStatus("[]", "Sam", now).valid);
    // The example of docs/architecture.md, on the host.
    const char* example = R"({"v":1,"pid":1234,"build":"0.1.0+abc","game":"23923251","t":1735000099000,"uptime":61,"role":"host","state":"up","reason":"","self":0,
      "game_state":{"phase":"world","area":200,"pos":[1.0,2.0,3.0],"bits":["PauseMenu"],"fps":60.1,"tick_ms":0.4,"tick_max_ms":2.1},"session":{"players":2,"max":8,"code_ok":true},
      "players":[{"id":1,"name":"B","state":"here","phase":"world","ping":43,"loss":0.01,"path":"relay","up":31000,"down":9000,"queued":0,"synced":true,"behind":0,"heals":0,"area":200,"pos":[1,2,3],
      "types":{"cargo":{"objects":812,"behind":0,"heals":0}}}],"features":{"cargo":{"state":"ok","note":"","counters":{"applied":10}}},"errors":[{"t":1735000000000,"text":"old"}]})";
    LiveView v = ReadStatus(example, "Sam", now + 5 * 60000 - 100000);
    CHECK(v.valid && v.pid == 1234 && v.role == Role::host && v.tone == Tone::good && v.players.size() == 2 && v.max_players == 8);
    v = ReadStatus(example, "Sam", now);
    SAME(v.title, "Playing together");
    SAME(v.players[0].name, "Sam (you)");
    CHECK(v.players[1].ping == 43 && v.players[1].synced && v.players[1].objects == 812);
    CHECK(v.problems.size() == 1 && v.problems[0].advice.find("old") == 0);              // the error is under five minutes old

    v = ReadStatus(R"({"state":"up","role":"host","players":[{"id":3,"name":"C","state":"here","phase":"loading","synced":false,"behind":14,"types":{"cargo":{"objects":20,"behind":3},"build_sites":{"objects":30,"behind":11}}},{"id":4,"state":"away"}]})", "", now);
    SAME(v.players[0].name, "You");
    SAME(v.players[1].missing, "11 build sites, 3 cargo");
    SAME(v.players[1].doing, "Loading");
    CHECK(v.players[1].behind == 14 && v.players[1].objects == 50 && v.players[1].ping == -1 && v.problems.empty());
    SAME(v.players[2].name, "Player 4");
    SAME(v.players[2].doing, "Connection lost, the place is kept");

    for (const char* reason : {"wrong join code", "different mod version", "the session is full", "removed by the host", "the host closed the session", "something else"}) {
        v = ReadStatus(std::string(R"({"state":"rejected","role":"guest","reason":")") + reason + "\"}", "", now);
        CHECK(v.tone == Tone::bad && v.problems.size() == 1 && !v.problems[0].advice.empty());
        CHECK((v.problems[0].title == "The host did not let you in") == (std::string(reason) == "something else"));
    }
    for (const char* reason : {"UDP port 27020 is in use", "no session secret in st2.ini", "the host's address is not ip:port", "the host's Steam ID is missing", "strange"}) {
        v = ReadStatus(std::string(R"({"state":"failed","role":"host","reason":")") + reason + "\"}", "", now);
        CHECK(v.problems.size() == 1 && (v.problems[0].title == "Strange") == (std::string(reason) == "strange"));
    }
    CHECK(ReadStatus(R"({"state":"joining","role":"guest","uptime":20})", "", now).problems.empty());
    CHECK(ReadStatus(R"({"state":"joining","role":"guest","uptime":100})", "", now).problems.size() == 1);
    CHECK(ReadStatus(R"({"state":"up","players":[{"name":"D","ping":300,"loss":0.1}],"features":{"a_b":{"state":"failed","note":"x"},"c":{"state":"degraded"},"d":{"state":"new"}}})", "", now).problems.size() == 3);
    CHECK(ReadStatus(R"({"state":"up","t":1735000070000})", "", now).problems.size() == 1);   // silent for 30 s
    CHECK(ReadStatus(R"({"state":7,"players":{"a":1},"errors":"x","features":[1],"session":null})", "", now).valid);   // wrong types: no crash
}

void TestReport() {
    Temp t;
    const std::string code = HostCode(kSecret, kHostId, "0.1.0");
    t.Put(L"st2.ini", std::string("[session]\nrole=guest\nsecret=") + kOther + "\nhost=" + kHostId + "\ntoken=1234567890123\nname=Higgs\n");
    t.Put(L"launcher.ini", std::string("[launcher]\nhost_secret=") + kSecret + "\n");
    t.Put(L"st2.log", "start C:\\Users\\Jane Doe\\AppData\\Local\\x.dll\njoin " + code + " now\ntoken 1234567890123 secret " + kOther + "\npeer steam:" + kHostId + "\n");
    t.Put(L"st2.prev.log", std::string("host secret ") + kSecret + "\n");
    t.Put(L"status.json", R"({"path":"C:\\Users\\Jane Doe\\a","name":"B"})");
    t.Put(L"crash/a.txt", "crashed in c:/users/Jane Doe/b");
    t.Put(L"crash/a.dmp", "MEMORY");
    t.Put(L"sandbox/Documents/checkpointsave0.dat", "SAVEGAME");
    t.Put(L"st2.dll", "MZ");
    const fs::path zip = MakeReport(t.dir, "about C:\\Users\\Jane Doe\\Games", {kSecret}, "x");
    CHECK(!zip.empty());
    const std::string all = ReadFile(zip).value_or("");
    for (const char* never : {kSecret, kOther, kHostId, "Jane", "1234567890123", "MEMORY", "SAVEGAME", "launcher.ini", "st2.dll", ".dmp", "7QK2M-"}) {
        if (all.find(never) != all.npos) std::printf("the report contains %s\n", never);
        CHECK(all.find(never) == all.npos);
    }
    for (const char* there : {"about.txt", "st2.ini", "st2.log", "st2.prev.log", "status.json", "crash/a.txt", "secret=(removed)", "token=(removed)", "role=guest", "name=Higgs", "steam:...1111",
                              "C:\\Users\\(user)\\AppData", "\"C:\\\\Users\\\\(user)\\\\a\"", "c:/users/(user)/b", "DST2-(removed) now"}) {
        if (all.find(there) == all.npos) std::printf("the report lacks %s\n", there);
        CHECK(all.find(there) != all.npos);
    }
    // A long log is cut at a line, never inside a join code.
    const std::string line = "join " + code + "\n";
    std::string log = "0";
    while (log.size() < (4u << 20) + 20) log += line;
    for (std::size_t more = 0; more < line.size(); more += 7) {
        t.Put(L"st2.log", log + std::string(more, 'x'));
        const std::string cut = ReadFile(MakeReport(t.dir, "", {kSecret}, "cut")).value_or("");
        for (const char* never : {"7QK2M", "X9RT4", "PB8WZ", "3HCNA", "0291111"}) CHECK(!cut.empty() && cut.find(never) == cut.npos);
    }
    // Windows itself can open it.
    const fs::path out = t.dir / L"out";
    fs::create_directories(out);
    CHECK(_wsystem((L"%SystemRoot%\\System32\\tar.exe -xf \"" + zip.native() + L"\" -C \"" + out.native() + L"\"").c_str()) == 0);
    SAME(t.Get(L"out/crash/a.txt"), "crashed in c:/users/(user)/b");
    CHECK(t.Get(L"out/st2.log").find("DST2-(removed)") != std::string::npos);
}

void TestWriteIni(const fs::path& exe) {
    Temp t;
    const auto run = [&](const std::wstring& args) {
        return _wsystem((L"\"\"" + exe.native() + L"\" --write-ini \"" + (t.dir / L"a b").native() + L"\" " + args + L" > \"" + (t.dir / L"out.txt").native() + L"\"\"").c_str());
    };
    const auto ini = [&] { return Ini::Parse(t.Get(L"a b/st2.ini")); };
    CHECK(run(L"--role host --loopback --udp 27031 --name \"Sam P\" --players 4 --start menu") == 0);
    const std::string code = Trim(t.Get(L"out.txt"));
    JoinCode c;
    CHECK(ParseCode(code, c) == CodeStatus::ok);
    SAME(c.address, "127.0.0.1:27031");
    CHECK(!c.version.empty());
    SAME(ini().Get("session", "secret"), c.secret);
    SAME(ini().Get("session", "transport"), "udp");
    SAME(ini().Get("session", "loopback"), "1");
    SAME(ini().Get("session", "port"), "27031");
    SAME(ini().Get("session", "name"), "Sam P");
    SAME(ini().Get("session", "max_players"), "4");
    SAME(ini().Get("game", "redirect"), "0");
    SAME(ini().Get("game", "start"), "menu");
    CHECK(run(L"--role host --loopback --udp 27031") == 0);
    SAME(Trim(t.Get(L"out.txt")), code);                                 // the same folder keeps its code
    CHECK(run(L"--role guest --loopback --model tomorrow --code " + Wide(code)) == 0);
    SAME(ini().Get("session", "role"), "guest");
    SAME(ini().Get("session", "host"), "127.0.0.1:27031");
    SAME(ini().Get("session", "transport"), "udp");
    SAME(ini().Get("session", "model"), "tomorrow");
    SAME(ini().Get("session", "loopback"), "1");
    SAME(ini().Get("game", "redirect"), "1");
    SAME(ini().Get("game", "start"), "join");
    CHECK(!ini().Get("session", "token").empty());
    const std::string good = t.Get(L"a b/st2.ini");
    for (const wchar_t* bad : {L"", L"--role x", L"--role guest", L"--role guest --code DST2-1", L"--role host --udp 5", L"--role host --players 99", L"--role host --start x", L"--role host --start slot:1"}) CHECK(run(bad) == 2);
    SAME(t.Get(L"a b/st2.ini"), good);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::string group = argc > 1 ? Utf8(argv[1]) : "";
    const fs::path program = argc > 2 ? argv[2] : L"";
    if (group == "ini") TestIni();
    else if (group == "vdf") TestVdf();
    else if (group == "code") TestCode();
    else if (group == "session") { TestSession(); TestSaves(); }
    else if (group == "install") TestInstall();
    else if (group == "start") TestStart(program);
    else if (group == "status") TestStatus();
    else if (group == "report") TestReport();
    else if (group == "write_ini") TestWriteIni(program);
    else { std::printf("no such group\n"); return 2; }
    std::printf("%s: %d checks, %d failed\n", group.c_str(), g_checks, g_bad);
    return g_bad ? 1 : 0;
}
