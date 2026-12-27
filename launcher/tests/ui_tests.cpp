// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Clicks through the pages without a window or a graphics card. The places are those of a 960x700 window at 100 %:
// look at them with  launcher_tool.exe --screenshot x.png --mock <state>.
#include <windows.h>

#include <cstdio>
#include <utility>

#include "mock.hpp"

using namespace st2;

static int g_bad = 0, g_checks = 0;
#define CHECK(x) (++g_checks, (x) ? void() : (++g_bad, void(std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x))))

// Instead of the network: `list` once, then never an answer, until the launcher does not want one any more.
struct OneAnswer final : Http {
    std::string list;
    NetResult Get(const std::string&, std::uint64_t, std::string& body, Progress& p) override {
        body = std::exchange(list, "");
        if (!body.empty()) return {};
        while (!p.cancel) Sleep(5);
        return {NetError::cancelled};
    }
};

struct Player {
    Launcher& l;
    ui::App& app;
    double time = 0;

    void Frames(int n) {
        for (int i = 0; i < n; ++i) {
            ImGui::GetIO().DeltaTime = 0.05f;
            ImGui::NewFrame();
            app.Frame(time += 0.05);
            ImGui::Render();
            for (ImTextureData* t : ImGui::GetPlatformIO().Textures) t->SetStatus(t->Status == ImTextureStatus_WantDestroy ? ImTextureStatus_Destroyed : ImTextureStatus_OK);
        }
    }
    void Click(float x, float y) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(x, y);
        Frames(2);
        io.AddMouseButtonEvent(0, true);
        Frames(1);
        io.AddMouseButtonEvent(0, false);
        Frames(3);
    }
    void Key(ImGuiKey key) {
        ImGui::GetIO().AddKeyEvent(key, true);
        Frames(2);
        ImGui::GetIO().AddKeyEvent(key, false);
        Frames(2);
    }
    void Type(const char* text) { ImGui::GetIO().AddInputCharactersUTF8(text); Frames(2); }
    void State(const char* name) { CHECK(ui::ApplyMock(name, l, app)); Frames(4); }
};

int main() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.DisplaySize = {960, 700};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ui::LoadFonts();
    ui::SetScale(1);

    std::string clipboard, copied;
    fs::path opened;
    ui::Shell shell;
    shell.clipboard = [&] { return clipboard; };
    shell.copy = [&](const std::string& t) { copied = t; };
    shell.open = [&](const fs::path& p) { opened = p; };
    // A folder without DS2.exe: whatever is pressed here, no game can start.
    const fs::path dir = fs::temp_directory_path() / (L"st2-launcher-ui-test-" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(dir);
    fs::create_directories(dir / L"saves");
    fs::path picked = dir / L"saves";
    shell.pick_folder = [&] { return picked; };
    const auto http = std::make_shared<OneAnswer>();
    Launcher launcher({dir / L"game", dir / L"game" / L"stranded_together_2", dir / L"docs", dir / L"old"}, ST2_LAUNCHER_VERSION, http, {"feed", "zips/"});
    ui::App app(launcher, shell, {});
    Player p{launcher, app};
    const Settings& set = launcher.s.set;

    // Host: copy, new code, players, start, character.
    p.State("ready");
    p.Click(324, 191);
    CHECK(copied == HostCode(launcher.s));
    p.Click(454, 191);
    CHECK(HostCode(launcher.s) != copied && !copied.empty());
    p.Click(455, 276);
    CHECK(set.max_players == 4);
    p.Click(882, 276);
    CHECK(set.max_players == 9);
    p.Click(378, 323);
    CHECK(set.max_players == 10);
    // The main menu is chosen by itself, always; anything else is for one start.
    p.State("ready");
    CHECK(StartValue(launcher.s) == "menu" && !app.overflowed);
    p.Click(754, 348);
    CHECK(StartValue(launcher.s) == "continue");
    p.State("session-saves");
    CHECK(StartValue(launcher.s) == "menu" && !app.overflowed);
    p.Click(584, 348);
    CHECK(StartValue(launcher.s) == "session:3");
    p.Click(816, 348);                                  // the others: nothing changes until one is picked
    CHECK(app.popup == ui::Popup::saves && StartValue(launcher.s) == "session:3");
    p.Click(480, 356);
    CHECK(app.popup == ui::Popup::none && StartValue(launcher.s) == "session:0" && !app.overflowed);
    p.Click(328, 348);
    CHECK(StartValue(launcher.s) == "menu");
    p.Click(856, 545);
    CHECK(opened == launcher.BackupFolder());

    // Characters: the two at hand, the list by mouse and by keyboard.
    p.State("ready");
    CHECK(set.character.empty());
    p.Click(584, 468);
    CHECK(set.character == "tomorrow");
    p.Click(350, 468);
    CHECK(set.character == "sam");
    p.Click(817, 468);
    CHECK(app.popup == ui::Popup::characters);
    p.Click(700, 168);
    CHECK(app.popup == ui::Popup::none && set.character == "fragile");
    p.Click(817, 468);
    p.Type("porter");                                   // the search has the keyboard at once
    CHECK(app.search == "porter");
    p.Key(ImGuiKey_Escape);
    p.Key(ImGuiKey_Escape);                             // the first one empties the field
    CHECK(app.popup == ui::Popup::none && set.character == "fragile");
    p.Click(817, 468);
    CHECK(app.search.empty());
    p.Type("everyday");                                 // the line under the name counts too
    p.Key(ImGuiKey_Enter);
    CHECK(app.popup == ui::Popup::none && set.character == "sam_casual");
    p.Click(817, 468);
    p.Key(ImGuiKey_Tab);
    p.Key(ImGuiKey_Tab);
    p.Key(ImGuiKey_Space);                              // Cancel is after the field, then the cards
    CHECK(app.popup == ui::Popup::none && set.character == "sam");
    p.Click(817, 468);
    p.Click(800, 99);
    CHECK(app.popup == ui::Popup::none && set.character == "sam");

    // The colour of Tomorrow's suit: only with colours to offer, and only while she is picked.
    p.State("suit");
    CHECK(set.suit == "blue");
    p.Click(455, 530);
    CHECK(app.popup == ui::Popup::suits);
    p.Key(ImGuiKey_Escape);
    CHECK(app.popup == ui::Popup::none && set.suit == "blue");
    p.State("suit-list");
    p.Click(480, 282);                                  // the first: like your own suit
    CHECK(app.popup == ui::Popup::none && set.suit.empty());
    p.State("suit");
    p.Click(350, 468);                                  // Sam: the choice is gone
    p.Click(455, 530);
    CHECK(set.character == "sam" && app.popup == ui::Popup::none);
    p.State("ready");
    p.Click(584, 468);
    p.Click(455, 530);
    CHECK(set.character == "tomorrow" && app.popup == ui::Popup::none);       // no colours, no choice

    // The side bar; a page without a session cannot be opened.
    p.Click(100, 293);
    CHECK(app.page == ui::Page::host);
    p.Click(100, 249);
    CHECK(app.page == ui::Page::join);
    p.Click(100, 337);
    CHECK(app.page == ui::Page::settings);
    p.Click(842, 140);
    CHECK(set.lan);
    p.Click(100, 205);
    CHECK(app.page == ui::Page::host);

    // Join: paste, and a good code from the clipboard is taken without a click, once.
    p.State("join-empty");
    p.Click(345, 667);                                  // the big button does nothing without a code
    CHECK(app.page == ui::Page::join && app.error.empty());
    clipboard = "hello";
    p.Click(886, 144);
    CHECK(app.typed_code == "hello");
    app.OnFocus();
    CHECK(app.typed_code == "hello");
    p.State("ready");
    clipboard = "come in: DST2-K4M8T-W2ZR6-XC0VJ-5DQ9P-6M@76561197960291111#" ST2_LAUNCHER_VERSION;
    app.typed_code.clear();
    app.OnFocus();
    CHECK(app.page == ui::Page::join && app.typed_code == clipboard.substr(9));
    app.page = ui::Page::host;
    app.OnFocus();
    CHECK(app.page == ui::Page::host);
    clipboard = HostCode(launcher.s);                   // the player's own code is not for joining
    app.OnFocus();
    CHECK(app.page == ui::Page::host);

    // Notices: their buttons, and no start while something is in the way.
    p.State("steam-off");
    p.Click(846 + 20, 134);
    CHECK(opened == fs::path(L"steam://open/main"));
    p.Click(345, 667);
    CHECK(app.page == ui::Page::host && launcher.s.play == Play::idle);
    p.State("dll-foreign");
    p.Click(840, 134);
    CHECK(opened == launcher.folders().own);
    p.Click(345, 667);
    CHECK(app.page == ui::Page::host && launcher.s.play == Play::idle && !launcher.s.copying);
    p.State("not-placed");
    p.Click(317, 321);
    CHECK(opened == launcher.s.elsewhere);
    p.Click(297, 455);
    CHECK(opened == launcher.folders().own);
    p.Click(100, 249);
    CHECK(app.page == ui::Page::host);                  // there is nothing else to do here

    // The copy of the saves before a start: the game starts after it; when it fails, the player decides.
    const auto start = [&] {
        p.State("ready");
        launcher.s.game.exe = dir / L"no such program.exe";
        launcher.StartBackup();
        for (int i = 0; i < 200 && launcher.s.copying; ++i) { Sleep(10); p.Frames(1); }
        p.Frames(4);
    };
    start();
    CHECK(app.popup == ui::Popup::none && app.error.starts_with("The game did not start.") && launcher.s.play == Play::idle);
    const fs::path mine = dir / L"docs" / L"DEATH STRANDING 2 - ON THE BEACH" / L"76561197960265738" / L"checkpointsave0.dat";
    fs::create_directories(mine.parent_path());
    CHECK(WriteFile(mine, "x"));
    const HANDLE locked = CreateFileW(mine.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    start();
    CHECK(app.popup == ui::Popup::backup_failed && app.error.empty() && app.backup_error.find("checkpointsave0.dat") != std::string::npos);
    p.Key(ImGuiKey_Escape);
    CHECK(app.popup == ui::Popup::none && app.error.empty());
    p.State("backup-failed");                           // the same question with a text of known length
    launcher.s.game.exe = dir / L"no such program.exe";
    p.Click(429, 411);
    CHECK(app.popup == ui::Popup::none && app.error.empty());
    p.State("backup-failed");
    launcher.s.game.exe = dir / L"no such program.exe";
    p.Click(316, 411);
    CHECK(app.popup == ui::Popup::none && app.error.starts_with("The game did not start."));
    CloseHandle(locked);

    // While the saves are copied: start without the copy, or not at all; and it starts while the window is not drawn.
    const auto copy = [&] {
        p.State("ready");
        launcher.s.game.exe = dir / L"no such program.exe";
        for (int i = 0; i < 40; ++i) CHECK(WriteFile(mine.parent_path() / (L"autosave" + std::to_wstring(i) + L".dat"), std::string(200000, static_cast<char>('a' + i % 20 + g_checks % 5))));
        launcher.StartBackup();
    };
    const auto wait = [&] { for (int i = 0; i < 500 && launcher.s.copying; ++i) { Sleep(10); app.Work(); } };
    copy();
    wait();                                             // no frame is drawn
    CHECK(!launcher.s.copying && app.error.starts_with("The game did not start.") && launcher.s.copy_done == launcher.s.copy_total && launcher.s.copy_total == 41);
    copy();
    p.Frames(1);
    if (launcher.s.copying) p.Click(285, 661);          // Start without a copy
    wait();
    p.Frames(2);
    CHECK(!launcher.s.copying && app.popup == ui::Popup::none && app.error.starts_with("The game did not start."));
    p.State("copying");
    p.Click(445, 661);                                  // Cancel
    launcher.s.game.exe = dir / L"no such program.exe";
    launcher.s.copying = false;
    p.Frames(2);
    CHECK(app.error.empty() && launcher.s.play == Play::idle);
    // Every address can be chosen, also the fourth and fifth; the chosen one that is gone is not replaced.
    p.State("settings-lan-many");
    CHECK(set.lan_address == "26.114.203.117" && !HostAddress(launcher.s).empty());
    p.State("settings-lan-gone");
    CHECK(HostAddress(launcher.s).empty());
    // The launcher inside the zip offers no button to a folder that has only itself.
    p.State("in-zip");
    opened.clear();
    p.Click(297, 455);
    CHECK(opened.empty());

    // New versions: every button of the cards.
    const auto page = [](const char* version) { return fs::path(Wide(PageAddress(version))); };
    const auto asks = [&](const char* version) {
        const UpdateView& u = launcher.s.update;
        const bool yes = u.step == UpdateStep::loading && u.version == version && launcher.s.Updating();
        launcher.CancelUpdate();
        return yes && launcher.s.update.step == UpdateStep::idle;
    };
    for (const char* v : {"9.1.0", "9.0.0"})
        http->list += std::string(http->list.empty() ? "[" : ",") + R"({"tag_name":"v)" + v + R"(","draft":false,"prerelease":false,"assets":[{"name":"StrandedTogether2-)" + v + R"(.zip","size":5,"state":"uploaded","digest":"sha256:)" +
                      std::string(64, 'a') + R"(","browser_download_url":")" + ZipAddress({"feed", "zips/"}, v) + R"("}]})";
    http->list += "]";
    p.State("ready");
    launcher.LookForUpdate();
    for (int i = 0; i < 400 && launcher.s.update.step != UpdateStep::idle; ++i) { Sleep(5); launcher.ReadUpdate(true); }
    CHECK(launcher.s.update.all.size() == 2);
    p.State("update");
    p.Click(851, 133);
    CHECK(opened == page("9.1.0") && launcher.s.update.step == UpdateStep::idle);
    p.Click(760, 133);
    CHECK(app.page == ui::Page::host && asks("9.1.0"));
    p.State("update-game-runs");
    p.Click(760, 133);
    CHECK(launcher.s.update.step == UpdateStep::idle);
    p.State("update-failed");
    p.Click(740, 133);
    CHECK(asks("9.1.0"));
    p.State("update-failed");
    p.Click(848, 133);
    CHECK(opened == page("9.1.0"));
    p.State("update-interrupted");
    p.Click(740, 133);
    CHECK(asks("9.1.0"));
    p.State("updated");
    p.Click(873, 133);
    CHECK(launcher.s.update.updated_to.empty());
    p.State("update");                                  // loading: no start, and Cancel
    p.Click(760, 133);
    p.Click(345, 667);
    CHECK(launcher.s.play == Play::idle && !launcher.s.copying && launcher.s.update.step == UpdateStep::loading);
    p.Click(866, 133);
    CHECK(launcher.s.update.step == UpdateStep::idle);
    p.State("update-stuck-exe");                        // no start, and nothing to press but to leave it open
    p.Click(345, 667);
    CHECK(launcher.s.play == Play::idle && !launcher.s.copying && launcher.s.update.step == UpdateStep::stuck);
    p.State("update-installing");                       // nothing can be pressed
    p.Click(100, 249);
    p.Click(455, 367);
    CHECK(app.page == ui::Page::host && set.max_players == 8);
    p.State("join-update");
    p.Click(861, 212);
    CHECK(opened == page("9.0.0"));
    p.Click(748, 212);                                  // the host's version, not the newest. The new launcher opens here again
    CHECK(asks("9.0.0"));
    CHECK(set.role == Role::guest && set.join_code == app.typed_code);
    p.State("join-update-failed");
    p.Click(836, 212);
    CHECK(launcher.s.update.step == UpdateStep::looking && launcher.s.update.wanted == "9.0.0");
    launcher.CancelUpdate();
    p.State("join-update-unknown");
    p.Click(854, 212);
    CHECK(opened == page(""));
    p.State("refused-newer");
    p.Click(748, 217);
    CHECK(asks("9.0.0"));
    p.State("settings");
    p.Click(604, 369);
    CHECK(opened == page(""));
    p.Click(285, 369);
    CHECK(!set.update_check);
    p.Click(485, 369);                                  // by hand it looks all the same
    CHECK(launcher.s.update.step == UpdateStep::looking);
    launcher.CancelUpdate();

    // Debug: its page is there only while the switch is on.
    p.State("ready");
    p.Click(100, 381);
    CHECK(app.page == ui::Page::host);
    p.State("settings");
    CHECK(!set.debug);
    p.Click(373, 623);
    CHECK(set.debug);
    p.Click(100, 381);
    CHECK(app.page == ui::Page::debug);
    p.State("debug");
    p.Click(489, 206);                                  // a folder without saves
    CHECK(set.test.save_folder.empty() && !app.error.empty());
    CHECK(WriteFile(picked / L"slotsave0.dat", "x"));
    p.State("debug");
    p.Click(489, 206);
    CHECK(set.test.save_folder == picked && app.error.empty());
    p.State("debug");
    p.Click(820, 206);
    CHECK(set.test.load);
    p.Click(339, 371);
    CHECK(set.test.fps == 30);
    p.Click(740, 287);
    p.Click(700, 168);
    CHECK(set.test.guest == "fragile" && set.test.host.empty() && set.character.empty());
    p.Click(330, 428);                                  // this folder has no game: it says so
    CHECK(!launcher.test.Running() && launcher.s.play == Play::idle);
    p.State("debug-running");
    p.Click(333, 241);
    CHECK(!launcher.s.test_runs && launcher.test.games[0].play == Play::closed);
    launcher.s.set.debug = false;
    p.Frames(2);
    CHECK(app.page == ui::Page::settings);

    // After the game.
    p.State("closed");
    p.Click(300, 200);
    CHECK(app.page == ui::Page::host);
    p.State("playing-host");
    p.Click(345, 667);
    CHECK(app.page == ui::Page::live);

    ImGui::DestroyContext();
    std::error_code ec;
    fs::remove_all(dir, ec);
    std::printf("ui: %d checks, %d failed\n", g_checks, g_bad);
    return g_bad ? 1 : 0;
}
