// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The launcher without its window, on folders made for the test. Usage: launcher_tests <group> [<program>]
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "../../native/mod/session_file.hpp"
#include "../../native/mod/characters.hpp"
#include "../../native/mod/local_rules.hpp"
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
const std::string kFirst = std::string("MZ first ") + std::string("S\0T\0" "2\0_\0D\0I\0R\0", 14) + " v1";      // 0.1.0 had no version information
const fs::path kGameFolder = fs::path(L"DEATH STRANDING 2 - ON THE BEACH") / L"76561197960265738";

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
    g = GameAt(t.dir / game);
    CHECK(!g.dir.empty() && fs::equivalent(g.dir, t.dir / game));
    SAME(g.build, "24000000");
    CHECK(g.updating);
    CHECK(GameAt(t.dir / game.parent_path()).dir.empty());               // the folder itself has to be it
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
    CHECK(c.state == CodeState::older && c.joins() && c.text.find("0.1.0") != c.text.npos && c.text.find("If the host has updated") != c.text.npos);     // the code outlives the host's update
    c = CheckCode(HostCode(kOther, kHostId, "0.10.0"), kSecret, "0.9.1");
    CHECK(c.state == CodeState::version && !c.joins() && c.text.find("0.10.0") != c.text.npos && c.text.find("0.9.1") != c.text.npos);
    CHECK(CheckCode(HostCode(kOther, kHostId, ""), kSecret, "0.1.0").state == CodeState::good);
    CHECK(CheckCode(HostCode(kOther, "192.168.1.5:27020", "0.1.0"), kSecret, "0.1.0").state == CodeState::good);
    SAME(HostCode(kOther, "", "0.1.0"), "");
    CHECK(CompareVersions("1.0", "1.0.0") == 0 && CompareVersions("0.10", "0.9") > 0 && CompareVersions("0.1.0", "0.1.1") < 0);
    CHECK(ValidSecret(NewSecret(RandomBytes)) && !ValidSecret("short") && !ValidSecret("7QK2MX9RT4PB8WZ3HCNI"));
}

// The mod's own saves of sessions, and what a start as host does with them.
void TestSaves() {
    CHECK(ValidStart("session:0") && ValidStart("session:17") && ValidStart("session:old1") && !ValidStart("session:old2") && !ValidStart("session:") && !ValidStart("session:x"));
    Temp t;
    const std::uint64_t id = 76561197960265738ull, owner = kept::Owner(id);
    const fs::path folder = t.dir / L"st2" / kept::kFolder;
    const auto find = [&](std::uint64_t who = 76561197960265738ull) { return FindSaves(t.dir / L"docs", t.dir / L"st2", who); };
    const std::int64_t now = UnixMs();
    const auto put = [&](std::uint64_t line, std::uint64_t base, std::int64_t ms, std::uint32_t play) {
        kept::Head h;
        h.order = static_cast<std::uint64_t>(ms);
        h.unix_ms = ms;
        h.play_s = play;
        const int n = kept::Store(folder, owner, {line, base}, h, "a world");
        CHECK(n >= 0);
        return n;
    };
    State s;
    s.saves = find();
    CHECK(s.saves.all.empty() && s.saves.trouble.empty());
    SAME(StartValue(s), "menu");
    s.begin = "session:0";                                      // chosen, but it is gone
    SAME(StartValue(s), "menu");
    t.Put(fs::path(L"docs") / L"DEATH STRANDING 2 - ON THE BEACH" / std::to_wstring(id) / L"autosave3.dat", "x");
    const int older = put(1, 0, now - 7200000, 148800);
    s.saves = find();
    CHECK(s.saves.all.size() == 2 && !s.saves.session_first() && s.saves.all[1].start == "session:" + std::to_string(older) && std::abs(s.saves.all[0].ms - now) < 60000);
    SAME(StartValue(s), "session:0");
    const int newer = put(2, 0, now + 60000, 700);              // a short try, later than everything
    CHECK(newer != older);
    s.saves = find();
    CHECK(s.saves.session_first() && s.saves.all.size() == 3 && s.saves.all[1].game());
    CHECK(s.saves.longer == 2 && s.saves.all[2].play_s == 148800);
    SAME(Describe(s.saves.all[2], now).substr(0, 13), "41 h 20 min, ");
    SAME(Describe(s.saves.all[0], now).substr(0, 8), "11 min, ");
    CHECK(find(id + 1).all.empty());                            // another account sees neither
    // What the mod noted about the game's save counts more than the clock.
    kept::Journal j;
    j.Add({kept::Id{1}, 2, 0, static_cast<std::uint64_t>(now + 70000), 800, s.saves.all[1].ms});
    CHECK(kept::WriteJournal(folder, owner, j));
    s.saves = find();
    CHECK(s.saves.all[0].game() && s.saves.all[0].play_s == 800);
    // Damaged, of another version, held by somebody: said, never offered, and still there.
    const fs::path first = kept::PathOf(folder, owner, older, false);
    std::string bytes = ReadFile(first).value();
    bytes.back() ^= 1;
    CHECK(WriteFile(first, bytes));
    const Saves seen = s.saves;
    s.saves = FindSaves(t.dir / L"docs", t.dir / L"st2", id, &seen);
    CHECK(s.saves.all.size() == 2 && s.saves.trouble.find("damaged") != std::string::npos && fs::exists(first));
    bytes[4] = 9;
    CHECK(WriteFile(first, bytes));
    CHECK(find().trouble.find("another version") != std::string::npos);
    fs::remove(first);
    {
        const kept::Handle held(CreateFileW(kept::PathOf(folder, owner, newer, false).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(find().trouble.find("cannot be opened") != std::string::npos);
    }
    CHECK(find().trouble.empty());
    // A file of 0.1.0 is offered, whoever's it is: it does not say.
    kept::Head old;
    old.version = 1;
    old.order = 4;
    old.unix_ms = now - 9 * 86400000ll;
    old.bytes = 5;
    t.Put(fs::path(L"st2") / kept::kFolder / L"session1.st2", std::string(reinterpret_cast<const char*>(&old), kept::kOldHead) + "world");
    s.saves = find();
    CHECK(s.saves.all.size() == 3);
    SAME(s.saves.all[2].start, "session:old1");
    CHECK(Describe(s.saves.all[2], now).starts_with("20"));     // no play time in it
    CHECK(When(now, now).starts_with("today at ") && When(now - 86400000, now).starts_with("yesterday at ") && When(now - 9 * 86400000ll, now).starts_with("20"));
}

void TestSession() {
    Temp t;
    // Settings: written, read, and what somebody added stays.
    t.Put(L"launcher.ini", "; note\n[launcher]\nextra=1\nport=99\nmax_players=300\nhost_secret=bad\n");
    Settings s = LoadSettings(t.dir / L"launcher.ini");
    CHECK(s.port == kDefaultPort && s.max_players == kUsualPlayers && s.host_secret.empty() && s.character.empty() && !s.lan && s.update_check && !s.debug && s.test.fps == 60);
    s = {Role::guest, kSecret, "code", "Sam; the \n porter", "fragile", true, 30000, "10.0.0.2", 12, false, true, {L"C:\\Spiele\\\u00d6", "sam", "porter", 0, true}};
    CHECK(SaveSettings(t.dir / L"launcher.ini", s));
    CHECK(t.Get(L"launcher.ini").find("; note\n[launcher]\nextra=1\n") == 0);
    s.name = CleanName(s.name);
    s.suit = "blue";
    s.test.host_suit = "red";
    CHECK(SaveSettings(t.dir / L"launcher.ini", s));
    const Settings r = LoadSettings(t.dir / L"launcher.ini");
    CHECK(r.role == Role::guest && r.host_secret == kSecret && r.lan && r.port == 30000 && r.max_players == 12 && r.lan_address == "10.0.0.2" && r.debug && r.character == "fragile");
    CHECK(!r.update_check);
    CHECK(r.suit == "blue" && r.test.host_suit == "red" && r.test.guest_suit.empty());
    SAME(SuitFor("tomorrow", "blue"), "blue");
    CHECK(SuitFor("sam", "blue").empty() && SuitFor("tomorrow", "").empty());
    CHECK(r.test.save_folder == s.test.save_folder && r.test.host == "sam" && r.test.guest == "porter" && r.test.fps == 0 && r.test.load);
    SAME(r.name, "Sam the  porter");
    SAME(CleanName(std::string(100, 'a')), std::string(32, 'a'));
    // 0.1.0 wrote "sam" for everybody who had not picked, and wanted the newest save loaded: neither is somebody's choice.
    t.Put(L"old.ini", "[launcher]\nmodel=sam\ncontinue=1\n");
    SAME(LoadSettings(t.dir / L"old.ini").character, "");
    t.Put(L"old.ini", "[launcher]\nmodel=tomorrow\n");
    SAME(LoadSettings(t.dir / L"old.ini").character, "tomorrow");
    SAME(CharacterFor("", Role::host), "sam");
    SAME(CharacterFor("", Role::guest), "tomorrow");
    SAME(CharacterFor("porter", Role::guest), "porter");
    for (const Character& c : kCharacters) CHECK(*c.key && *c.name && std::ranges::count(kCharacters, std::string_view(c.key), &Character::key) == 1);
    for (const char* need : {kHostCharacter, kRecommendedCharacter}) CHECK(std::ranges::count(kCharacters, std::string_view(need), &Character::key) == 1);

    // A host plays on the real saves.
    Ini ini = Ini::Parse("[session]\ntoken=77\n[test]\npipe=x ; keep\n");
    Session h;
    h.code.secret = kSecret;
    h.name = "Sam";
    h.version = "0.1.0";
    WriteSession(ini, h);
    SAME(ini.Text(), std::string("[session]\ntoken=77\nrole=host\ntransport=steam\nsecret=") + kSecret +
                         "\nhost=\nport=27020\nloopback=0\nname=Sam\nmax_players=8\nmodel=sam\nsuit=\nversion=0.1.0\n[test]\npipe=x ; keep\n\n[game]\nredirect=0\nstart=menu\noffline=1\n");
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

    // A sandbox somewhere else is written down, and taken back when the usual place will do again.
    g.sandbox = L"D:\\short";
    WriteSession(ini, g);
    SAME(ini.Get("game", "sandbox"), "D:\\short");
    WriteSession(ini, h);
    SAME(ini.Get("game", "sandbox"), "");
    CHECK(SandboxFor(L"C:\\Games\\DS2\\stranded_together_2", L"D:\\x") == L"C:\\Games\\DS2\\stranded_together_2\\sandbox");
    const fs::path deep = L"C:\\" + std::wstring(180, L'g') + L"\\stranded_together_2";
    CHECK(SandboxFor(deep, L"D:\\x") == L"D:\\x");

    // The code: nothing before the login (the account is only the last one used here), and never another LAN address than the chosen one.
    State st;
    st.version = "0.1.0";
    st.set.host_secret = kSecret;
    st.steam = {{}, true, false, {76561197960265738ull, "Porter"}};
    CHECK(HostAddress(st).empty() && HostCode(st).empty());
    st.steam.logged_in = true;
    SAME(HostAddress(st), "76561197960265738");
    st.set.lan = true;
    CHECK(HostAddress(st).empty() && MissingAddress(st).empty());
    st.lan = {{"192.168.1.5", "Ethernet"}, {"26.1.2.3", "Radmin VPN"}};
    SAME(HostAddress(st), "192.168.1.5:27020");
    st.set.lan_address = "26.1.2.3";
    SAME(HostAddress(st), "26.1.2.3:27020");
    CHECK(MissingAddress(st).empty());
    st.lan.pop_back();                          // the VPN is not up
    CHECK(HostAddress(st).empty() && HostCode(st).empty());
    SAME(MissingAddress(st), "26.1.2.3");
    st.set.lan = false;
    CHECK(MissingAddress(st).empty() && !HostAddress(st).empty());

    // The guest's options go into the sandbox, saves do not, and his own folder stays as it is.
    const fs::path game = kGameFolder;
    t.Put(L"docs" / game / L"game_settings.cfg", "mine");
    t.Put(L"docs" / game / L"checkpointsave0.dat", "save");
    const auto copy = [&] { CopyGuestOptions(t.dir / L"docs", t.dir / L"st2" / L"sandbox", 76561197960265738ull); };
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

// Whose winhttp.dll it is: only ever looked at. `ours` has the version information of the real one, and the tests' version.
void TestFiles(const fs::path& ours) {
    Temp t;
    const fs::path dll = t.dir / L"winhttp.dll";
    CHECK(ReadModDll(dll, ST2_LAUNCHER_VERSION).what == ModFile::missing);
    t.Put(L"winhttp.dll", "MZ other mod");
    CHECK(ReadModDll(dll, ST2_LAUNCHER_VERSION).what == ModFile::foreign);
    t.Put(L"winhttp.dll", kFirst);
    CHECK(ReadModDll(dll, ST2_LAUNCHER_VERSION).what == ModFile::other_version);
    SAME(ReadModDll(dll, ST2_LAUNCHER_VERSION).version, "0.1.0");
    fs::copy_file(ours, dll, fs::copy_options::overwrite_existing);
    CHECK(ReadModDll(dll, ST2_LAUNCHER_VERSION).what == ModFile::ours);
    const ModDll other = ReadModDll(dll, "9.0.0");
    CHECK(other.what == ModFile::other_version);
    SAME(other.version, ST2_LAUNCHER_VERSION);
    wchar_t windows[MAX_PATH];
    GetSystemDirectoryW(windows, MAX_PATH);
    CHECK(ReadModDll(fs::path(windows) / L"winhttp.dll", ST2_LAUNCHER_VERSION).what == ModFile::foreign);      // with somebody else's version information
    const HANDLE locked = CreateFileW(dll.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(ReadModDll(dll, ST2_LAUNCHER_VERSION).what == ModFile::unreadable);
    CloseHandle(locked);

    // Every kind that is not ours is in the way, with something to do about it.
    State s;
    s.steam = {{}, true, true, {76561197960265738ull, "Porter"}};
    CHECK(Notices(s).empty());
    for (const ModFile what : {ModFile::missing, ModFile::other_version, ModFile::foreign, ModFile::unreadable}) {
        s.mod.what = what;
        CHECK(Notices(s).size() == 1 && Notices(s)[0].blocks && Notices(s)[0].fix == Fix::open_folder);
    }
    s.mod.what = ModFile::ours;
    s.writable = false;
    CHECK(Notices(s).size() == 1 && Notices(s)[0].blocks);
    s.placed = false;
    CHECK(Notices(s).size() == 1 && Notices(s)[0].blocks);
}

void TestBackup() {
    Temp t;
    const fs::path saves = t.dir / L"docs" / L"DEATH STRANDING 2 - ON THE BEACH", backups = t.dir / L"st2" / L"backups", mine = L"docs" / kGameFolder;
    std::string why;
    const auto copies = [&] { return FilesIn(backups).size(); };
    CHECK(BackUp(saves, backups, why) && copies() == 0 && NewestBackup(backups).made_ms == 0);       // nothing to copy yet
    t.Put(mine / L"checkpointsave0.dat", "one");
    t.Put(mine / L"Download" / L"x.bin", "below");
    t.Put(fs::path(L"docs") / L"DEATH STRANDING 2 - ON THE BEACH" / L"game.log", "log");
    CHECK(BackUp(saves, backups, why) && copies() == 1);
    Backup b = NewestBackup(backups);
    CHECK(std::abs(b.made_ms - UnixMs()) < 60000);
    SAME(ReadFile(b.dir / L"76561197960265738" / L"checkpointsave0.dat").value_or(""), "one");
    SAME(ReadFile(b.dir / L"76561197960265738" / L"Download" / L"x.bin").value_or(""), "below");
    CHECK(!fs::exists(b.dir / L"game.log") && ReadFile(b.dir / L"backup.txt").value_or("").find(PathText(saves)) != std::string::npos);
    CHECK(BackUp(saves, backups, why) && copies() == 1);                                            // nothing changed: no second copy
    t.Put(L"docs/DEATH STRANDING 2 - ON THE BEACH/game.log", "a longer log");
    CHECK(BackUp(saves, backups, why) && copies() == 1);

    t.Put(mine / L"profile.dat", "written in every run");
    t.Put(mine / L"game_settings.cfg", "too");
    t.Put(mine / L"steam_autocloud.vdf", "Steam's");
    CHECK(BackUp(saves, backups, why) && copies() == 1);

    // Ten starts on one day leave the days before alone; the oldest copy of all stays as well.
    {
        std::vector<std::wstring> names = {L"2025-01-01 10.00.00", L"2025-01-01 12.00.00"};
        for (int d = 1; d <= 9; ++d) for (const wchar_t* h : {L" 10.00.00", L" 20.00.00"}) names.push_back(L"2026-01-0" + std::to_wstring(d) + h);
        for (int i = 0; i < 10; ++i) names.push_back(L"2026-01-10 10.00.0" + std::to_wstring(i));
        const auto drop = BackupsToDrop(names);
        std::string left;
        for (std::size_t i = 0; i < names.size(); ++i) if (!drop[i]) left += Utf8(names[i].substr(2, 8)) + (names[i].ends_with(L"20.00.00") ? "b " : " ");
        SAME(left, "25-01-01 26-01-04b 26-01-05b 26-01-06b 26-01-07b 26-01-08b 26-01-09b 26-01-10 26-01-10 26-01-10 26-01-10 26-01-10 ");
        CHECK(BackupsToDrop({}).empty() && BackupsToDrop({L"2026-01-01 10.00.00"}) == std::vector<bool>{false});
    }
    // Folders that are not ours are never deleted, whatever they are called.
    fs::rename(b.dir, backups / L"2020-01-01 00.00.00");
    for (int i = 1; i <= 6; ++i) fs::copy(backups / L"2020-01-01 00.00.00", backups / (L"2020-01-01 00.00.0" + std::to_wstring(i)), fs::copy_options::recursive);
    t.Put(L"st2/backups/2019-01-01 00.00.00/mine.txt", "the player's");
    t.Put(L"st2/backups/keep/backup.txt", "the player's");
    t.Put(L"st2/backups/2021-01-01 00.00.00.unfinished/half.dat", "half");
    t.Put(mine / L"checkpointsave0.dat", "changed");
    CHECK(BackUp(saves, backups, why));
    CHECK(t.Has(L"st2/backups/2020-01-01 00.00.00") && !t.Has(L"st2/backups/2020-01-01 00.00.01") && !t.Has(L"st2/backups/2020-01-01 00.00.02") && t.Has(L"st2/backups/2020-01-01 00.00.03") && t.Has(L"st2/backups/2020-01-01 00.00.06"));
    CHECK(t.Has(L"st2/backups/2019-01-01 00.00.00/mine.txt") && t.Has(L"st2/backups/keep/backup.txt") && !t.Has(L"st2/backups/2021-01-01 00.00.00.unfinished"));
    b = NewestBackup(backups);
    SAME(ReadFile(b.dir / L"76561197960265738" / L"checkpointsave0.dat").value_or(""), "changed");

    // A file that cannot be read: a sentence, no half copy, and the old ones stay.
    t.Put(mine / L"checkpointsave0.dat", "changed again");
    const std::size_t before = copies();
    const HANDLE locked = CreateFileW((t.dir / mine / L"checkpointsave0.dat").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(!BackUp(saves, backups, why) && why.find("checkpointsave0.dat") != why.npos && why.find("Windows says") != why.npos && copies() == before);
    CloseHandle(locked);
    SAME(t.Get(mine / L"checkpointsave0.dat"), "changed again");

    // Progress is counted, and a stop takes the unfinished copy away and leaves the others.
    BackupWatch watch;
    t.Put(mine / L"checkpointsave0.dat", "once more");
    const std::size_t had = copies();
    watch.stop = true;
    why = "old";
    CHECK(!BackUp(saves, backups, why, &watch) && why.empty() && watch.total > 0 && watch.done == 0 && copies() == had);
    watch.stop = false;
    CHECK(BackUp(saves, t.dir / L"watched", why, &watch) && watch.done == watch.total && watch.total == 5 && NewestBackup(t.dir / L"watched").made_ms != 0);

    // Paths longer than Windows' old limit.
    const fs::path deep = t.dir / std::wstring(120, L'a') / std::wstring(120, L'b');
    CHECK(BackUp(saves, deep, why) && NewestBackup(deep).made_ms != 0);
    std::error_code ec;
    fs::remove_all(LongPath(t.dir / std::wstring(120, L'a')), ec);
    CHECK(!ec);
}

// A place like a player's: the game's folder with the launcher's files in it. The game that starts is the fake one, under its own name.
struct Place {
    Temp t;
    fs::path game = t.dir / L"ga me", instance = game / L"stranded_together_2", old = t.dir / L"old";
    explicit Place(const fs::path& fake) {
        t.Put(L"ga me/DS2.exe", "not a program");
        fs::copy_file(fake, game / L"launcher_fake_game.exe");
    }
    Folders Dirs() const { return {game, instance, t.dir / L"docs", old}; }
    void Ready(Launcher& l) const {
        l.s.game = {game, game / L"launcher_fake_game.exe", "1", false};
        l.s.steam = {{}, true, true, {76561197960265738ull, "Porter"}};
    }
};

// A session of 0.1.0 that cannot be copied: nothing of ours is written, the player is told, and it is tried again.
void TestTakeOver(const fs::path& fake) {
    Place at(fake);
    const Temp& t = at.t;
    const fs::path session = fs::path(L"old") / kept::kFolder / L"session0.st2";
    t.Put(L"old/launcher.ini", std::string("[launcher]\nhost_secret=") + kOther + "\n");
    t.Put(session, "kept");
    const HANDLE locked = CreateFileW((t.dir / session).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Launcher l(at.Dirs(), "0.2.0");
    CHECK(l.s.placed && l.s.takeover.find("session0.st2") != std::string::npos && l.s.takeover.find("Windows says") != std::string::npos);
    CHECK(!t.Has(at.instance / L"launcher.ini"));
    l.NewCode();
    l.Save();
    CHECK(!t.Has(at.instance / L"launcher.ini"));
    at.Ready(l);
    const auto notices = Notices(l.s);
    CHECK(!notices.empty() && notices[0].blocks && notices[0].title == "Your sessions from version 0.1.0 could not be taken over");
    std::string why;
    CHECK(!l.Start(Role::host, {}, why) && why.find("0.1.0") != why.npos);
    CloseHandle(locked);
    Launcher again(at.Dirs(), "0.2.0");
    CHECK(again.s.takeover.empty() && again.s.writable);
    SAME(again.s.set.host_secret, kOther);
    SAME(t.Get(at.instance / kept::kFolder / L"session0.st2"), "kept");
    CHECK(t.Has(at.instance / L"launcher.ini"));
}

// A whole start with a fake game: st2.ini, environment, status, end.
void TestStart(const fs::path& fake) {
    Place at(fake);
    const Temp& t = at.t;
    const fs::path& instance = at.instance;
    // Outside the game's folder nothing is written and nothing starts.
    {
        fs::create_directories(t.dir / L"downloads");
        Launcher lost({t.dir / L"downloads", t.dir / L"downloads/stranded_together_2", t.dir / L"docs", at.old}, "0.2.0");
        lost.Save();
        lost.NewCode();
        std::string why;
        CHECK(!lost.s.placed && !lost.Start(Role::host, {}, why) && !why.empty() && fs::is_empty(t.dir / L"downloads"));
    }
    // The files of 0.1.0 are copied once; the old ones stay.
    t.Put(L"old/launcher.ini", std::string("[launcher]\nhost_secret=") + kOther + "\nmodel=tomorrow\n");
    t.Put(L"old/st2.ini", "[session]\ntoken=77\n");
    t.Put(fs::path(L"old") / kept::kFolder / L"session0.st2", "kept");
    Launcher l(at.Dirs(), "0.2.0");
    CHECK(l.s.placed && l.s.writable);
    SAME(l.s.set.host_secret, kOther);
    SAME(l.s.set.character, "tomorrow");
    SAME(t.Get(instance / kept::kFolder / L"session0.st2"), "kept");
    SAME(Ini::Parse(t.Get(instance / L"st2.ini")).Get("session", "token"), "77");
    CHECK(t.Has(L"old/launcher.ini") && t.Has(fs::path(L"old") / kept::kFolder / L"session0.st2"));
    const std::string before = l.s.set.host_secret;
    l.NewCode();
    CHECK(ValidSecret(l.s.set.host_secret) && l.s.set.host_secret != before);
    SAME(Launcher(at.Dirs(), "0.2.0").s.set.host_secret, l.s.set.host_secret);                // the code stays, and the old one does not come back

    JoinCode code;
    CHECK(ParseCode(HostCode(kOther, kHostId, "0.2.0"), code) == CodeStatus::ok);
    std::string why;
    l.s.mod.what = ModFile::missing;
    CHECK(!l.Start(Role::guest, code, why) && !why.empty() && l.s.play == Play::idle);
    l.s.mod.what = ModFile::ours;
    at.Ready(l);
    CHECK(Notices(l.s).size() == 1 && !Notices(l.s)[0].blocks);                               // an unknown build is a warning
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"1500");
    SetEnvironmentVariableW(L"ST2_DIR", L"must be replaced");
    l.s.set.suit = "blue";                                                                    // a guest is Tomorrow until he picks
    CHECK(l.Start(Role::guest, code, why));
    SAME(why, "");
    SAME(Ini::Parse(t.Get(instance / L"st2.ini")).Get("session", "suit"), "blue");
    CHECK(l.s.play == Play::starting);
    for (int i = 0; i < 40 && l.s.play == Play::starting; ++i) { Sleep(50); l.ReadLive(); }
    CHECK(l.s.play == Play::running && l.s.live.state == "joining" && l.s.role == Role::guest);
    SAME(t.Get(instance / L"started.txt"), "\"" + PathText(l.s.game.exe) + "\" -nolauncher\n" + PathText(instance) + "\n3280350\n3280350\n" + PathText(at.game) + "\n");
    for (int i = 0; i < 60 && l.s.play == Play::running; ++i) { Sleep(50); l.ReadLive(); }
    CHECK(l.s.play == Play::closed && l.s.after.empty());
    Ini ini = Ini::Parse(t.Get(instance / L"st2.ini"));
    SAME(ini.Get("session", "role"), "guest");
    SAME(ini.Get("session", "token"), "77");
    SAME(ini.Get("game", "redirect"), "1");
    SAME(ini.Get("game", "start"), "join");
    SAME(LoadSettings(instance / L"launcher.ini").join_code, FormatCode(code));

    // As host; the status of the last game must not count for this one. It ends before it reports: that is worth a word.
    t.Put(L"docs" / kGameFolder / L"checkpointsave0.dat", "one");
    l.StartBackup();
    CHECK(l.s.copying);
    for (int i = 0; i < 100 && !l.BackupDone(why); ++i) Sleep(20);
    CHECK(why.empty() && !l.s.copying && l.s.backup.made_ms != 0 && l.s.backup.dir.parent_path() == l.BackupFolder());
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"0");
    l.s.begin = "continue";
    l.s.saves.all = {{"continue", 1}};
    CHECK(l.Start(Role::host, {}, why));
    SAME(Ini::Parse(t.Get(instance / L"st2.ini")).Get("session", "suit"), "blue");           // he had picked Tomorrow, as host too
    CHECK(l.s.begin.empty());                                                               // the choice was for this start only
    SAME(l.s.live_code, HostCode(l.s));
    l.ReadLive();
    CHECK(l.s.play == Play::starting);
    ini = Ini::Parse(t.Get(instance / L"st2.ini"));
    SAME(ini.Get("game", "redirect"), "0");
    SAME(ini.Get("game", "start"), "continue");
    Sleep(1000);
    // A launcher that is opened while the game runs finds it, with the code the game was started with.
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"2500");
    l.s.set.lan = true;
    l.s.lan = {{"192.168.1.5", "Ethernet"}};
    l.s.play = Play::closed;
    CHECK(l.Start(Role::host, {}, why));
    SAME(Ini::Parse(t.Get(instance / L"st2.ini")).Get("game", "start"), "menu");
    const std::string lan_code = HostCode(l.s);
    Launcher second(at.Dirs(), "0.2.0");
    at.Ready(second);
    second.s.lan = l.s.lan;
    second.s.set.lan = false;
    for (int i = 0; i < 40 && second.s.play != Play::running; ++i) { Sleep(50); second.ReadLive(); }
    CHECK(second.s.play == Play::running && second.s.live.valid);
    SAME(second.s.live_code, second.s.role == Role::host ? lan_code : "");
    t.Put(instance / L"crash/a.txt", "x");
    for (int i = 0; i < 80 && second.s.play == Play::running; ++i) { Sleep(50); second.ReadLive(); }
    CHECK(second.s.play == Play::closed && second.s.after.size() == 1 && second.s.after[0].title == "The game crashed");

    {
        second.s.set.lan = true;
        second.s.set.lan_address = "26.1.2.3";
        CHECK(!second.Start(Role::host, {}, why));
        CHECK(why.find("26.1.2.3") != why.npos && why.find("Settings") != why.npos);
        second.s.set.lan_address.clear();
    }

    // Without friends: the local line only, and no code that somebody could be given.
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"0");
    second.s.set.lan = false;
    CHECK(second.Start(Role::host, {}, why, true));
    ini = Ini::Parse(t.Get(instance / L"st2.ini"));
    CHECK(second.s.live_code.empty() && ini.Get("session", "transport") == "udp" && ini.Get("session", "loopback") == "1" && ini.Get("game", "redirect") == "0");
    Sleep(700);
}

// The test with two windows: both on copies, and only the two processes that were started here are ended.
void TestLocal(const fs::path& fake) {
    Place at(fake);
    const Temp& t = at.t;
    const fs::path mine = L"docs" / kGameFolder, box = at.instance / L"local/host/sandbox/Documents" / kGameFolder;
    Launcher l(at.Dirs(), "0.2.0");
    at.Ready(l);
    std::string why;
    CHECK(!l.StartTest(why) && !why.empty() && !l.test.Running());                            // no save to copy
    t.Put(mine / L"checkpointsave0.dat", "older");
    fs::last_write_time(t.dir / mine / L"checkpointsave0.dat", fs::file_time_type::clock::now() - std::chrono::hours(1));
    t.Put(mine / L"autosave1.dat", "newest");
    t.Put(mine / L"profile.dat", "the player's");
    l.s.set.test.guest = "fragile";
    l.s.set.test.guest_suit = "red";            // she is not Tomorrow: nothing of it is written
    l.s.set.test.host = "tomorrow";
    l.s.set.test.host_suit = "blue";
    l.s.set.test.fps = 30;
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"60000");
    CHECK(l.StartTest(why) && l.test.Running() && l.s.test_runs);
    SAME(why, "");
    CHECK(!l.Start(Role::host, {}, why) && why.find("local test") != why.npos);
    SAME(t.Get(box / L"autosave1.dat"), "newest");
    CHECK(!t.Has(box / L"checkpointsave0.dat"));
    const Ini host = Ini::Parse(t.Get(at.instance / L"local/host/st2.ini")), guest = Ini::Parse(t.Get(at.instance / L"local/guest/st2.ini"));
    for (const Ini* i : {&host, &guest}) {
        SAME(i->Get("game", "redirect"), "1");
        SAME(i->Get("session", "transport"), "udp");
        SAME(i->Get("session", "loopback"), "1");
        SAME(i->Get("test", "fps"), "30");
        SAME(local::Problem(i->Get("local", "window"), i->Get("local", "input"), i->Get("game", "redirect") == "1"), "");      // what the game refuses
    }
    CHECK(host.Get("session", "secret") == guest.Get("session", "secret") && host.Get("session", "port") == guest.Get("session", "port") && host.Get("session", "secret") != l.s.set.host_secret);
    SAME(host.Get("game", "start"), "menu");
    SAME(guest.Get("game", "start"), "join");
    SAME(host.Get("session", "model"), "tomorrow");
    SAME(guest.Get("session", "model"), "fragile");
    SAME(host.Get("session", "suit"), "blue");
    SAME(guest.Get("session", "suit"), "");
    SAME(host.Get("local", "window") + host.Get("local", "input"), "lefthost");
    SAME(guest.Get("local", "window") + guest.Get("local", "input"), "rightguest");
    SAME(guest.Get("session", "host"), "127.0.0.1:" + host.Get("session", "port"));
    for (int i = 0; i < 240 && l.test.games[1].play != Play::running; ++i) { Sleep(50); l.ReadLive(); }
    CHECK(l.test.games[0].play == Play::running && l.test.games[1].play == Play::running && l.test.games[1].live.role == Role::guest);
    CHECK(l.s.play == Play::idle);                                                            // the test is not the player's own game
    const std::uint32_t pids[] = {l.test.games[0].live.pid, l.test.games[1].live.pid};
    CHECK(pids[0] && pids[1] && pids[0] != pids[1] && ProcessRuns(pids[0], l.s.game.exe) && ProcessRuns(pids[1], l.s.game.exe));
    CHECK(!l.test.Reset(why) && !why.empty());
    l.CloseTest();
    CHECK(!l.test.Running() && !ProcessRuns(pids[0], l.s.game.exe) && !ProcessRuns(pids[1], l.s.game.exe));

    // Closing the launcher closes both, also the guest's that has not started yet.
    {
        std::uint32_t both[2]{};
        {
            Launcher closed(at.Dirs(), "0.2.0");
            at.Ready(closed);
            CHECK(closed.StartTest(why));
            for (int i = 0; i < 240 && closed.test.games[1].play != Play::running; ++i) { Sleep(50); closed.ReadLive(); }
            both[0] = closed.test.games[0].live.pid;
            both[1] = closed.test.games[1].live.pid;
            CHECK(both[0] && both[1] && ProcessRuns(both[0], closed.s.game.exe) && ProcessRuns(both[1], closed.s.game.exe));
        }
        CHECK(!ProcessRuns(both[0], l.s.game.exe) && !ProcessRuns(both[1], l.s.game.exe));
    }

    // The copies go on from the last test until they are reset. The player's own files never change.
    t.Put(box / L"autosave1.dat", "played on");
    SetEnvironmentVariableW(L"ST2_FAKE_MS", L"0");
    CHECK(l.StartTest(why));
    SAME(t.Get(box / L"autosave1.dat"), "played on");
    l.CloseTest();
    CHECK(l.test.Reset(why) && !t.Has(at.instance / L"local/host/sandbox"));
    // A folder that was picked: with all its saves, from the folder below it.
    t.Put(L"saves/a/slotsave1.dat", "s1");
    t.Put(L"saves/a/slotsave2.dat", "s2");
    l.s.set.test.save_folder = t.dir / L"saves";
    CHECK(FindSaveFolder(t.dir / L"saves") == t.dir / L"saves" / L"a" && FindSaveFolder(t.dir / L"old").empty());
    CHECK(l.StartTest(why));
    l.CloseTest();
    CHECK(t.Has(box / L"slotsave1.dat") && t.Has(box / L"slotsave2.dat") && !t.Has(box / L"autosave1.dat"));
    CHECK(t.Get(mine / L"autosave1.dat") == "newest" && t.Get(mine / L"checkpointsave0.dat") == "older" && FilesIn(t.dir / mine).size() == 3);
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

    // Full: the game goes on asking, so nobody is told to quit.
    v = ReadStatus(R"({"state":"rejected","role":"guest","reason":"the session is full"})", "", now);
    CHECK(v.tone == Tone::busy && v.title == "Waiting for a free place" && v.text.find("Quit") == v.text.npos && v.text.find("by itself") != v.text.npos);
    CHECK(v.problems.size() == 1 && v.problems[0].title == "The session is full" && v.problems[0].advice.find("next start") != std::string::npos);
    // Another version of the game, with and without the host's build.
    v = ReadStatus(R"({"state":"rejected","role":"guest","reason":"game_version","host_game":"1.5.80.0"})", "", now);
    CHECK(v.problems.size() == 1 && v.problems[0].title == "You and the host have different versions of the game" && v.problems[0].advice.find("version 1.5.80.0 of the game") != std::string::npos &&
          v.problems[0].advice.find("Steam update") != std::string::npos && v.host_version.empty());
    for (const char* more : {"", R"(,"host_game":"<b>")"}) {
        v = ReadStatus(std::string(R"({"state":"rejected","role":"guest","reason":"game_version")") + more + "}", "", now);
        CHECK(v.problems.size() == 1 && v.problems[0].advice.find("same version of DEATH STRANDING 2") != std::string::npos && v.problems[0].advice.find("The host has") == std::string::npos);
    }
    for (const char* reason : {"wrong join code", "different mod version", "the session is full", "removed by the host", "something else"}) {
        v = ReadStatus(std::string(R"({"state":"rejected","role":"guest","reason":")") + reason + "\"}", "", now);
        CHECK(v.tone == (std::string(reason) == "the session is full" ? Tone::busy : Tone::bad) && v.problems.size() == 1 && !v.problems[0].advice.empty());
        CHECK((v.problems[0].title == "The host did not let you in") == (std::string(reason) == "something else"));
    }
    // The host says his version with the refusal.
    v = ReadStatus(R"({"state":"rejected","role":"guest","reason":"different mod version","host_version":"0.4.1"})", "", now);
    CHECK(v.host_version == "0.4.1" && v.problems.size() == 1 && v.problems[0].advice.find("0.4.1") != std::string::npos);
    CHECK(ReadStatus(R"({"state":"rejected","role":"guest","reason":"different mod version","host_version":"0.4 <x>"})", "", now).host_version.empty());
    CHECK(ReadStatus(R"({"state":"up","role":"guest","host_version":"0.4.1"})", "", now).host_version.empty());
    for (const char* reason : {"UDP port 27020 is in use", "no session secret in st2.ini", "the host's address is not ip:port", "the host's Steam ID is missing", "strange"}) {
        v = ReadStatus(std::string(R"({"state":"failed","role":"host","reason":")") + reason + "\"}", "", now);
        CHECK(v.problems.size() == 1 && (v.problems[0].title == "Strange") == (std::string(reason) == "strange"));
    }
    CHECK(ReadStatus(R"({"state":"joining","role":"guest","uptime":20})", "", now).problems.empty());
    CHECK(ReadStatus(R"({"state":"joining","role":"guest","uptime":400})", "", now).problems.size() == 1);
    // In the menu: the host chooses, the guest waits.
    const auto title = [&](const char* role, const char* phase, const char* players) {
        return ReadStatus(std::string(R"({"state":"up","role":")") + role + R"(","game_state":{"phase":")" + phase + R"("},"players":[)" + players + "]}", "", now).title;
    };
    SAME(title("host", "title", ""), "Choose a save in the game");
    SAME(title("guest", "title", R"({"id":0,"state":"here","phase":"title"})"), "Waiting for the host");
    SAME(title("guest", "title", R"({"id":0,"state":"here","phase":"world"})"), "Waiting for the host");
    SAME(title("guest", "title", ""), "Waiting for the host");
    SAME(title("guest", "loading", R"({"id":0,"state":"here","phase":"world"})"), "Loading");
    SAME(title("host", "loading", R"({"id":1,"state":"here","phase":"world"})"), "Playing together");      // he travels, the others play on
    // A guest who went back to the menu himself has to choose the line there; without the key all is as before.
    const auto left = [&](const char* role, const char* phase, const char* more) {
        return ReadStatus(std::string(R"({"state":"up","role":")") + role + R"(","game_state":{"phase":")" + phase + R"("},"players":[],"title":)" + more + "}", "", now);
    };
    v = left("guest", "title", R"({"ready":true,"line":"Join Bridget again","again":true})");
    CHECK(v.title == "You left the host's world" && v.text == "Choose \"Join Bridget again\" in the game's menu to go back in." && v.tone == Tone::warn);
    CHECK(left("guest", "title", R"({"again":true})").text == "Choose \"Join again\" in the game's menu to go back in.");
    for (const char* other : {R"({"ready":true,"line":"x"})", R"({"again":false})", "null"}) CHECK(left("guest", "title", other).title == "Waiting for the host");
    CHECK(left("host", "title", R"({"again":true})").title == "Choose a save in the game" && left("guest", "world", R"({"again":true})").title == "You are in");
    CHECK(title("host", "world", "") != "Choose a save in the game" && title("guest", "world", R"({"id":0,"state":"here","phase":"world"})") != "Waiting for the host");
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
    t.Put(L"update.log", "look: nothing newer\n");
    t.Put(L"status.json", R"({"path":"C:\\Users\\Jane Doe\\a","name":"B"})");
    t.Put(L"crash/a.txt", "crashed in c:/users/Jane Doe/b");
    t.Put(L"crash/a.dmp", "MEMORY");
    t.Put(L"sandbox/Documents/checkpointsave0.dat", "SAVEGAME");
    t.Put(L"backups/2026-01-01 00.00.00/76561197960265738/autosave1.dat", "SAVEGAME");
    t.Put(L"local/host/st2.ini", "[session]\nrole=host\nsecret=ABCDEFGHJKMNPQRSTVWX\n");
    t.Put(L"local/host/st2.log", "both have ABCDEFGHJKMNPQRSTVWX\n");
    const fs::path zip = MakeReport({{"", t.dir}, {"test-host/", t.dir / L"local/host"}}, "about C:\\Users\\Jane Doe\\Games", {kSecret}, "x");
    CHECK(!zip.empty());
    const std::string all = ReadFile(zip).value_or("");
    for (const char* never : {kSecret, kOther, kHostId, "Jane", "1234567890123", "MEMORY", "SAVEGAME", "launcher.ini", ".dmp", "7QK2M-", "ABCDEFGHJKMNPQRSTVWX"}) {
        if (all.find(never) != all.npos) std::printf("the report contains %s\n", never);
        CHECK(all.find(never) == all.npos);
    }
    for (const char* there : {"about.txt", "st2.ini", "st2.log", "st2.prev.log", "update.log", "status.json", "crash/a.txt", "test-host/st2.log", "secret=(removed)", "token=(removed)", "role=guest", "name=Higgs", "steam:...1111",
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
        const std::string cut = ReadFile(MakeReport({{"", t.dir}}, "", {kSecret}, "cut")).value_or("");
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
    SAME(ini().Get("game", "start"), "menu");
    SAME(ini().Get("session", "model"), "sam");
    CHECK(run(L"--role guest --loopback --code " + Wide(code)) == 0);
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
    else if (group == "files") TestFiles(program);
    else if (group == "backup") TestBackup();
    else if (group == "localtest") TestLocal(program);
    else if (group == "start") { TestTakeOver(program); TestStart(program); }
    else if (group == "status") TestStatus();
    else if (group == "report") TestReport();
    else if (group == "write_ini") TestWriteIni(program);
    else { std::printf("no such group\n"); return 2; }
    std::printf("%s: %d checks, %d failed\n", group.c_str(), g_checks, g_bad);
    return g_bad ? 1 : 0;
}
