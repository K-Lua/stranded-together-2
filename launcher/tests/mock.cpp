// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "mock.hpp"

#include "../../native/mod/characters.hpp"

namespace st2::ui {
namespace {

constexpr char kSecret[] = "7QK2MX9RT4PB8WZ3HCNA", kFriend[] = "K4M8TW2ZR6XC0VJ5DQ9P";

// Made-up colours: only to see the choice with something in it.
constexpr SuitColour kColours[] = {{"red", "Red"}, {"blue", "Blue"}, {"black", "Black"}};

std::string Player(int id, const char* name, const char* state, const char* phase, int ping, double loss, int behind, const char* types) {
    std::string s = "{\"id\":" + std::to_string(id) + ",\"name\":\"" + name + "\",\"state\":\"" + state + "\",\"phase\":\"" + phase + "\",\"ping\":" + std::to_string(ping);
    s += ",\"loss\":" + std::to_string(loss) + ",\"synced\":" + (behind ? "false" : "true") + ",\"behind\":" + std::to_string(behind) + ",\"types\":{" + types + "}}";
    return s;
}
// Through the real reader, so that the pictures show what a real status.json shows.
void Live(State& s, const std::string& role, const std::string& state, const std::string& players, const std::string& more = "", int uptime = 600, const char* phase = "world") {
    const std::int64_t now = UnixMs();
    s.play = Play::running;
    s.role = role == "guest" ? Role::guest : Role::host;
    s.live = ReadStatus("{\"v\":1,\"pid\":1,\"t\":" + std::to_string(now) + ",\"uptime\":" + std::to_string(uptime) + ",\"role\":\"" + role + "\",\"state\":\"" + state +
                        "\",\"game_state\":{\"phase\":\"" + phase + "\"},\"session\":{\"max\":8},\"players\":[" + players + "]" + more + "}", s.steam.account.name, now);
    s.live_code = s.role == Role::host ? HostCode(s) : "";
}
const std::string kThree = Player(1, "Bridget", "here", "world", 43, 0, 0, "\"cargo\":{\"objects\":812,\"behind\":0}") + "," +
                           Player(2, "Higgs the delivery man from far away", "here", "world", 96, 0.01, 131, "\"cargo\":{\"objects\":812,\"behind\":96},\"vehicles\":{\"objects\":40,\"behind\":3},\"structures\":{\"objects\":300,\"behind\":32}") + "," +
                           Player(3, "\xE5\xB0\x8F\xE5\xB3\xB6", "joining", "loading", 180, 0, 850, "");

}  // namespace

const std::vector<Mock>& Mocks() {
    static const std::vector<Mock> all = {
        {"ready", Page::host}, {"many", Page::host}, {"session-saves", Page::host}, {"session-older", Page::host}, {"session-list", Page::host}, {"session-damaged", Page::host}, {"other-character", Page::host}, {"copying", Page::host}, {"copying-stop", Page::host}, {"backup-failed", Page::host},
        {"lan-host", Page::host}, {"lan-gone", Page::host}, {"takeover", Page::host}, {"in-zip", Page::host}, {"new-build", Page::host}, {"steam-off", Page::host}, {"not-placed", Page::host}, {"not-placed-unknown", Page::host},
        {"dll-missing", Page::host}, {"dll-old", Page::host}, {"dll-foreign", Page::host}, {"dll-unreadable", Page::host}, {"not-writable", Page::host}, {"start-failed", Page::host},
        {"characters", Page::host}, {"suit", Page::host}, {"suit-list", Page::host}, {"suit-join", Page::join},
        {"update", Page::host}, {"update-game-runs", Page::host}, {"update-loading", Page::host}, {"update-installing", Page::host}, {"update-failed", Page::host}, {"update-stuck", Page::host}, {"update-stuck-exe", Page::host}, {"update-interrupted", Page::host}, {"updated", Page::host},
        {"join-empty", Page::join}, {"characters-search", Page::join}, {"join-good", Page::join}, {"join-typo", Page::join}, {"join-version", Page::join}, {"join-own", Page::join}, {"join-lan", Page::join},
        {"join-older", Page::join}, {"join-hint", Page::join}, {"join-update", Page::join}, {"join-update-looking", Page::join}, {"join-update-unknown", Page::join}, {"join-update-failed", Page::join}, {"join-refused", Page::join},
        {"starting", Page::live}, {"host-menu", Page::live}, {"alone", Page::live}, {"playing", Page::live}, {"eight", Page::live}, {"problems", Page::live}, {"joining", Page::live}, {"guest-menu", Page::live},
        {"joined", Page::live}, {"long-names", Page::live}, {"rejected", Page::live}, {"full", Page::live}, {"game-version", Page::live}, {"guest-left", Page::live}, {"refused-newer", Page::live}, {"refused-older", Page::live}, {"closed", Page::live}, {"crashed", Page::live},
        {"settings", Page::settings}, {"settings-lan", Page::settings}, {"settings-lan-many", Page::settings}, {"settings-lan-gone", Page::settings}, {"settings-long", Page::settings}, {"report", Page::settings}, {"settings-update", Page::settings}, {"settings-update-off", Page::settings}, {"settings-latest", Page::settings}, {"settings-look-failed", Page::settings}, {"settings-unusable", Page::settings}, {"playing-settings", Page::settings}, {"playing-host", Page::host},
        {"debug", Page::debug}, {"debug-folder", Page::debug}, {"debug-suit", Page::debug}, {"debug-running", Page::debug}, {"debug-ended", Page::debug},
    };
    return all;
}

bool ApplyMock(const std::string& name, Launcher& launcher, App& app) {
    const Mock* mock = nullptr;
    for (const Mock& m : Mocks()) if (name == m.name) mock = &m;
    if (!mock) return false;
    State& s = launcher.s;
    s = {};
    s.version = ST2_LAUNCHER_VERSION;
    s.set.host_secret = kSecret;
    s.game = {L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\DEATH STRANDING 2 - ON THE BEACH", L"", kKnownBuild, false};
    s.steam = {L"C:\\Steam", true, true, {76561197960287930ull, "Porter"}};
    s.lan = {{"192.168.178.24", "Ethernet"}, {"10.147.20.8", "ZeroTier One"}};
    app.page = mock->page;
    app.popup = Popup::none;
    app.suits = {};
    app.error.clear();
    app.search.clear();
    launcher.test.games = {};
    app.note = {};
    app.typed_code = FormatCode({kFriend, "76561197960291111", ST2_LAUNCHER_VERSION});

    if (name == "many") s.set.max_players = 12;
    const std::int64_t now_ms = UnixMs();
    s.backup.made_ms = now_ms - 26 * 3600000ll;
    s.saves.all = {{"continue", now_ms - 95 * 60000}};
    if (name.starts_with("session-")) {
        // A short new game last, the long one before it.
        s.saves.all = {{"session:3", now_ms - 40 * 60000, 47 * 60}, {"continue", now_ms - 95 * 60000, 149100}, {"session:0", now_ms - 26 * 3600000ll, 148800}, {"session:old1", now_ms - 9 * 86400000ll}};
        s.saves.longer = 2;
        if (name == "session-older") s.begin = "session:0";
        if (name == "session-list") app.popup = Popup::saves;
        if (name == "session-damaged") s.saves.trouble = "A save of a session is damaged. It stays where it is.";
    }
    if (name == "other-character") s.set.character = "fragile";
    if (name.starts_with("suit") || name == "debug-suit") app.suits = kColours;
    if (name.starts_with("suit")) { s.set.character = kRecommendedCharacter; s.set.suit = "blue"; }
    if (name == "suit-list") app.PickSuit(App::Whose::player);
    if (name == "debug-suit") { s.set.test.host = kRecommendedCharacter; s.set.test.host_suit = "red"; }
    if (name == "backup-failed") {
        app.popup = Popup::backup_failed;
        app.backup_error = "\"checkpointsave0.dat\" could not be copied. Windows says: There is not enough space on the disk.";
    }
    if (name.starts_with("copying")) { s.copying = true; s.copy_done = 12; s.copy_total = 40; s.copy_stopping = name == "copying-stop"; }
    if (name == "characters" || name == "characters-search") app.PickCharacter(App::Whose::player, mock->page == Page::join ? Role::guest : Role::host);
    if (name == "characters-search") app.search = "sam";
    if (name == "lan-host" || name == "lan-gone" || name.starts_with("settings-lan")) s.set.lan = true;
    if (name.ends_with("lan-gone")) s.set.lan_address = "26.12.7.3";
    if (name == "settings-lan-many") {
        s.lan = {{"192.168.178.24", "Ethernet"}, {"172.29.64.1", "vEthernet (WSL)"}, {"192.168.56.1", "VirtualBox Host-Only"}, {"10.147.20.8", "ZeroTier One"}, {"26.114.203.117", "Radmin VPN"}};
        s.set.lan_address = "26.114.203.117";
    }
    if (name == "takeover") s.takeover = "\"session0.st2\" could not be copied. Windows says: There is not enough space on the disk.";
    if (name == "new-build") s.game.build = "24100000";
    if (name == "steam-off") s.steam = {L"C:\\Steam", false, false, {}};
    if (name.starts_with("not-placed")) {
        s.placed = false;
        if (name == "not-placed") s.elsewhere = s.game.dir;
        s.game = {};
    }
    if (name == "in-zip") { s.placed = false; s.alone_here = true; s.elsewhere = s.game.dir; s.game = {}; }
    if (name == "dll-missing") s.mod = {ModFile::missing, ""};
    if (name == "dll-old") s.mod = {ModFile::other_version, "0.1.0"};
    if (name == "dll-foreign") s.mod = {ModFile::foreign, ""};
    if (name == "dll-unreadable") s.mod = {ModFile::unreadable, ""};
    if (name == "not-writable") s.writable = false;
    if (name == "start-failed") app.error = "The settings for the game could not be written. Windows says: The process cannot access the file because it is being used by another process.";
    if (name == "join-empty") app.typed_code.clear();
    if (name == "join-typo") app.typed_code[8] = 'Z';
    if (name == "join-version") app.typed_code = FormatCode({kFriend, "76561197960291111", "9.0.0"});
    if (name == "join-own") app.typed_code = HostCode(s);
    if (name == "join-lan") { app.typed_code = FormatCode({kFriend, "192.168.178.31:27020", ST2_LAUNCHER_VERSION}); s.set.character = "sam"; }
    // Versions. 9.0.0 is the host's, 9.1.0 a still newer one.
    const std::string sha(64, 'a');
    if (name.starts_with("update") || name == "join-update" || name == "join-hint" || name == "settings-update" || name == "join-update-unknown" || name == "refused-newer") {
        s.update.looked = true;
        s.update.all = {{"9.1.0", sha, 1759674}};
        if (name != "join-update-unknown") s.update.all.push_back({"9.0.0", sha, 1759674});
    }
    if (name == "update-game-runs") s.game_runs_alone = true;
    if (name == "update-loading" || name == "update-installing" || name == "update-failed") s.update.version = "9.1.0";
    if (name == "update-loading") { s.update.step = UpdateStep::loading; s.update.part = 0.6f; }
    if (name == "update-installing") s.update.step = UpdateStep::installing;
    if (name == "update-failed") s.update.error = "winhttp.dll could not be replaced. Windows says: The process cannot access the file because it is being used by another process. Your version was put back.";
    if (name.starts_with("update-stuck")) { s.update.step = UpdateStep::stuck; s.update.version = "9.1.0"; }
    if (name == "update-stuck") s.update.error = "The new version did not answer. winhttp.dll could not be put back yet. Close other programs that may use it and leave this window open: it goes on trying.";
    if (name == "update-stuck-exe") s.update.error = "The new version ended at once. StrandedTogether2.exe could not be put back yet. Leave this window open: it goes on trying. If the file is missing or does not start later, take it from stranded_together_2\\update\\old.";
    if (name == "update-interrupted") s.update.error = "The last update was interrupted. Your version was put back.";
    if (name == "updated") { s.update.all.clear(); s.update.updated_to = s.version; }
    if (name.starts_with("join-update")) app.typed_code = FormatCode({kFriend, "76561197960291111", "9.0.0"});
    if (name == "join-older") app.typed_code = FormatCode({kFriend, "76561197960291111", "0.1.0"});
    if (name == "join-update-looking") { s.update.step = UpdateStep::looking; s.update.wanted = "9.0.0"; }
    if (name == "join-update-unknown") s.update.wanted = "9.0.0";
    if (name == "join-update-failed") { s.update.wanted = "9.0.0"; s.update.look_error = "GitHub does not answer any more right now. Try again in an hour, or open the page."; }
    if (name == "join-refused") { s.set.join_code = app.typed_code; s.live.host_version = "9.0.0"; }
    if (name == "settings-update-off") s.set.update_check = false;
    if (name == "settings-latest" || name == "settings-unusable") s.update.looked = true;
    if (name == "settings-unusable") s.update.usable = false;
    if (name == "settings-look-failed") s.update.look_error = "There is no safe connection to GitHub. Check the date and time of this PC.";
    if (name == "starting") s.play = Play::starting, s.live_code = HostCode(s);
    if (name == "host-menu") Live(s, "host", "up", Player(1, "Bridget", "here", "title", 43, 0, 0, ""), "", 60, "title");
    if (name == "guest-menu") Live(s, "guest", "up", Player(0, "Bridget", "here", "title", 43, 0, 0, ""), "", 60, "title");
    if (name == "alone") Live(s, "host", "up", "");
    if (name == "playing" || name == "playing-settings" || name == "playing-host") Live(s, "host", "up", kThree);
    if (name == "eight") {
        std::string all = kThree;
        for (int i = 4; i < 8; ++i) all += "," + Player(i, i % 2 ? "Fragile" : "Deadman", "here", i == 6 ? "cutscene" : "world", 20 * i, 0, 0, "");
        Live(s, "host", "up", all);
    }
    if (name == "problems")
        Live(s, "host", "up", Player(1, "Bridget", "here", "world", 310, 0.08, 0, "") + "," + Player(2, "Higgs", "away", "", 0, 0, 0, ""),
             ",\"features\":{\"cargo\":{\"state\":\"ok\"},\"vehicles\":{\"state\":\"failed\",\"note\":\"2 of 9 game functions were not found\"}},\"errors\":[{\"t\":" + std::to_string(UnixMs()) + ",\"text\":\"mission: fault c0000005 at DS2.exe+0x70c180 reading 18\"}]");
    if (name == "joining") Live(s, "guest", "joining", "", "", 400, "title");
    if (name == "joined") Live(s, "guest", "up", Player(0, "Bridget", "here", "world", 43, 0, 0, "") + ",{\"id\":2,\"name\":\"Higgs\"}");
    if (name == "long-names" || name == "settings-long") for (int i = 0; i < 32; ++i) s.steam.account.name += "W";
    if (name == "long-names") {
        std::string wide, far;
        for (int i = 0; i < 21; ++i) wide += "\xE5\xB3\xB6";
        for (int i = 0; i < 64; ++i) far += "M";
        Live(s, "host", "up", Player(1, wide.c_str(), "here", "world", 1234, 0, 41200, "\"delivery_orders\":{\"objects\":20000,\"behind\":12000},\"world_structures\":{\"objects\":20000,\"behind\":19000},\"lost_cargo\":{\"objects\":20000,\"behind\":10200}") + "," +
             Player(2, far.c_str(), "away", "", 0, 0, 0, ""));
    }
    if (name == "rejected") Live(s, "guest", "rejected", "", ",\"reason\":\"different mod version\"");
    if (name == "full") Live(s, "guest", "rejected", "", ",\"reason\":\"the session is full\"");
    if (name == "game-version") Live(s, "guest", "rejected", "", ",\"reason\":\"game_version\",\"host_game\":\"1.5.80.0\"");
    if (name == "guest-left") Live(s, "guest", "up", Player(0, "Bridget", "here", "world", 43, 0, 0, ""), ",\"title\":{\"ready\":true,\"line\":\"Join Bridget again\",\"again\":true}", 600, "title");
    if (name.starts_with("refused")) {
        Live(s, "guest", "rejected", "", std::string(",\"reason\":\"different mod version\",\"host_version\":\"") + (name == "refused-newer" ? "9.0.0" : "0.1.0") + "\"");
        s.play = Play::closed;
    }
    if (name == "closed") s.play = Play::closed;
    if (name == "crashed") { s.play = Play::closed; s.after = {{Tone::bad, "The game crashed", "Your saves are still there. Please make a problem report, so that this can be fixed."}}; }
    if (name == "report") app.note = {Tone::good, "The report is st2-report-20260101-120000.zip. Send this file with a few words about what happened.", 1e9};
    if (mock->page == Page::debug) {
        s.set.debug = true;
        app.log = "14:02:11.480 18244 Stranded Together 2 " ST2_LAUNCHER_VERSION ", pid 21044\n14:02:11.481 18244 role host over udp, start menu, sandboxed\n14:02:19.007 18244 title: the menu is there\n";
        if (name == "debug-folder") { s.set.test.save_folder = L"D:\\Saves\\Death Stranding 2\\complete"; s.set.test.guest = "fragile"; s.set.test.fps = 30; s.set.test.load = true; }
        if (name == "debug-running") {
            s.test_runs = true;
            const auto live = [&](const char* role, const char* phase, const std::string& other) { return ReadStatus(std::string("{\"role\":\"") + role + "\",\"state\":\"up\",\"game_state\":{\"phase\":\"" + phase + "\"},\"players\":[" + other + "]}", role, now_ms); };
            launcher.test.games = {{{Play::running, live("host", "world", Player(1, "Guest", "here", "title", 1, 0, 0, "")), ""}, {Play::running, live("guest", "title", Player(0, "Host", "here", "world", 1, 0, 0, "")), ""}}};
        }
        if (name == "debug-ended") launcher.test.games = {{{Play::closed, {}, "It ended with the code 3221225477."}, {Play::closed, {}, ""}}};
    }
    return true;
}

} // namespace st2::ui
