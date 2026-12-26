// Clicks through the pages without a window or a graphics card. The places are those of a 960x700 window at 100 %:
// look at them with  StrandedTogether2.exe --screenshot x.png --mock <state>.
#include <windows.h>

#include <cstdio>

#include "../ui/mock.hpp"

using namespace st2;

static int g_bad = 0, g_checks = 0;
#define CHECK(x) (++g_checks, (x) ? void() : (++g_bad, void(std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x))))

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
    void State(const char* name) { CHECK(ui::ApplyMock(name, l, app)); Frames(4); }
};

int main() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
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
    shell.pick_folder = [] { return fs::path(L"C:\\no such folder"); };
    Launcher launcher({}, "0.1.0");
    ui::App app(launcher, shell, {});
    Player p{launcher, app};
    const Settings& set = launcher.s.set;

    // Host: copy, new code, players, start, character.
    p.State("ready");
    p.Click(324, 191);
    CHECK(copied == HostCode(launcher.s));
    p.Click(454, 191);
    CHECK(HostCode(launcher.s) != copied && !copied.empty());
    p.Click(345, 286);
    CHECK(set.max_players == 4);
    p.Click(550, 286);
    CHECK(set.max_players == 9);
    p.Click(1348 - 970, 343);
    CHECK(set.max_players == 10);
    p.Click(842, 286);
    CHECK(!set.continue_save);
    // Saves of the mod: the newest of all is chosen by itself, and another one by hand counts for one start.
    p.State("session-older");
    CHECK(StartValue(launcher.s) == "continue" && !app.overflowed);
    p.State("session-saves");
    CHECK(StartValue(launcher.s) == "session:1" && !app.overflowed);
    p.Click(497, 358);
    CHECK(StartValue(launcher.s) == "session:0");
    p.Click(666, 358);
    CHECK(StartValue(launcher.s) == "continue");
    p.Click(850, 358);
    CHECK(StartValue(launcher.s) == "menu" && !set.continue_save);
    p.State("ready");
    p.Click(760, 405);
    CHECK(set.model == "tomorrow");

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
    clipboard = "come in: DST2-K4M8T-W2ZR6-XC0VJ-5DQ9P-6M@76561197960291111#0.1.0";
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
    p.State("no-game");
    p.Click(846, 134);
    CHECK(app.note.tone == Tone::bad);

    // Questions: cancel by button and by key.
    p.State("remove");
    p.Click(363, 397);
    CHECK(app.question == ui::Question::none && app.note.text.empty());
    p.State("foreign");
    io.AddKeyEvent(ImGuiKey_Escape, true);
    p.Frames(2);
    io.AddKeyEvent(ImGuiKey_Escape, false);
    p.Frames(2);
    CHECK(app.question == ui::Question::none && launcher.s.play == Play::idle);

    // After the game.
    p.State("closed");
    p.Click(300, 200);
    CHECK(app.page == ui::Page::host);
    p.State("playing-host");
    p.Click(345, 667);
    CHECK(app.page == ui::Page::live);

    ImGui::DestroyContext();
    std::printf("ui: %d checks, %d failed\n", g_checks, g_bad);
    return g_bad ? 1 : 0;
}
