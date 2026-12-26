#include "mock.hpp"

namespace st2::ui {
namespace {

constexpr char kSecret[] = "7QK2MX9RT4PB8WZ3HCNA", kFriend[] = "K4M8TW2ZR6XC0VJ5DQ9P";

std::string Player(int id, const char* name, const char* state, const char* phase, int ping, double loss, int behind, const char* types) {
    std::string s = "{\"id\":" + std::to_string(id) + ",\"name\":\"" + name + "\",\"state\":\"" + state + "\",\"phase\":\"" + phase + "\",\"ping\":" + std::to_string(ping);
    s += ",\"loss\":" + std::to_string(loss) + ",\"synced\":" + (behind ? "false" : "true") + ",\"behind\":" + std::to_string(behind) + ",\"types\":{" + types + "}}";
    return s;
}
// Through the real reader, so that the pictures show what a real status.json shows.
void Live(State& s, const std::string& role, const std::string& state, const std::string& players, const std::string& more = "", int uptime = 600) {
    const std::int64_t now = UnixMs();
    s.play = Play::running;
    s.role = role == "guest" ? Role::guest : Role::host;
    s.live = ReadStatus("{\"v\":1,\"pid\":1,\"t\":" + std::to_string(now) + ",\"uptime\":" + std::to_string(uptime) + ",\"role\":\"" + role + "\",\"state\":\"" + state +
                        "\",\"game_state\":{\"phase\":\"world\"},\"session\":{\"max\":8},\"players\":[" + players + "]" + more + "}", s.steam.account.name, now);
    s.live_code = s.role == Role::host ? HostCode(s) : "";
}
const std::string kThree = Player(1, "Bridget", "here", "world", 43, 0, 0, "\"cargo\":{\"objects\":812,\"behind\":0}") + "," +
                           Player(2, "Higgs the delivery man from far away", "here", "world", 96, 0.01, 131, "\"cargo\":{\"objects\":812,\"behind\":96},\"vehicles\":{\"objects\":40,\"behind\":3},\"structures\":{\"objects\":300,\"behind\":32}") + "," +
                           Player(3, "\xE5\xB0\x8F\xE5\xB3\xB6", "joining", "loading", 180, 0, 850, "");

}  // namespace

const std::vector<Mock>& Mocks() {
    static const std::vector<Mock> all = {
        {"ready", Page::host}, {"many", Page::host}, {"session-saves", Page::host}, {"session-older", Page::host}, {"lan-host", Page::host}, {"no-game", Page::host}, {"new-build", Page::host}, {"steam-off", Page::host},
        {"files-missing", Page::host}, {"start-failed", Page::host}, {"foreign", Page::host},
        {"join-empty", Page::join}, {"join-good", Page::join}, {"join-typo", Page::join}, {"join-version", Page::join}, {"join-own", Page::join}, {"join-lan", Page::join},
        {"starting", Page::live}, {"alone", Page::live}, {"playing", Page::live}, {"eight", Page::live}, {"problems", Page::live}, {"joining", Page::live},
        {"joined", Page::live}, {"long-names", Page::live}, {"rejected", Page::live}, {"closed", Page::live}, {"crashed", Page::live},
        {"settings", Page::settings}, {"settings-lan", Page::settings}, {"settings-long", Page::settings}, {"report", Page::settings}, {"remove", Page::settings}, {"playing-settings", Page::settings}, {"playing-host", Page::host},
    };
    return all;
}

bool ApplyMock(const std::string& name, Launcher& launcher, App& app) {
    const Mock* mock = nullptr;
    for (const Mock& m : Mocks()) if (name == m.name) mock = &m;
    if (!mock) return false;
    State& s = launcher.s;
    s = {};
    s.version = "0.1.0";
    s.set.host_secret = kSecret;
    s.game = {L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\DEATH STRANDING 2 - ON THE BEACH", L"", kKnownBuild, false};
    s.steam = {L"C:\\Steam", true, true, {76561197960287930ull, "Porter"}};
    s.lan = {{"192.168.178.24", "Ethernet"}, {"10.147.20.8", "ZeroTier One"}};
    app.page = mock->page;
    app.question = Question::none;
    app.error.clear();
    app.note = {};
    app.typed_code = FormatCode({kFriend, "76561197960291111", "0.1.0"});

    if (name == "many") s.set.max_players = 12;
    if (name.starts_with("session-")) {
        const std::int64_t now = UnixMs();
        s.saves = {1, 0, now - 40 * 60000, now - 3 * 86400000ll, name == "session-older" ? now - 60000 : now - 95 * 60000};
    }
    if (name == "lan-host" || name == "settings-lan") s.set.lan = true;
    if (name == "no-game") s.game = {};
    if (name == "new-build") s.game.build = "24100000";
    if (name == "steam-off") s.steam = {L"C:\\Steam", false, false, {}};
    if (name == "files-missing") s.files_ok = false;
    if (name == "start-failed") app.error = "The mod's winhttp.dll could not be copied into the game folder. Close the game if it is still running, then try again. Windows says: The process cannot access the file because it is being used by another process.";
    if (name == "foreign") app.question = Question::foreign_dll;
    if (name == "join-empty") app.typed_code.clear();
    if (name == "join-typo") app.typed_code[8] = 'Z';
    if (name == "join-version") app.typed_code = FormatCode({kFriend, "76561197960291111", "0.2.0"});
    if (name == "join-own") app.typed_code = HostCode(s);
    if (name == "join-lan") { app.typed_code = FormatCode({kFriend, "192.168.178.31:27020", "0.1.0"}); s.set.model = "tomorrow"; }
    if (name == "starting") s.play = Play::starting, s.live_code = HostCode(s);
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
    if (name == "joining") Live(s, "guest", "joining", "", "", 120);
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
    if (name == "closed") s.play = Play::closed;
    if (name == "crashed") { s.play = Play::closed; s.after = {{Tone::bad, "The game crashed", "Your last save is still there: the Host page offers the newest one. Please make a problem report, so that this can be fixed."}}; }
    if (name == "report") app.note = {Tone::good, "The report is st2-report-20260101-120000.zip. Send this file with a few words about what happened.", 1e9};
    if (name == "remove") app.question = Question::remove;
    return true;
}

} // namespace st2::ui
