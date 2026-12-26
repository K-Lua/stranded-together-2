#include "title.hpp"

#include "bind.hpp"
#include "hook.hpp"
#include "transfer.hpp"
#include "world.hpp"

namespace st2::title {
namespace {
constexpr u32 kWaitOnTitle = 67, kPage = 0x63ED7512;
constexpr std::size_t kLoadLeft = 0x4CC, kHeld = 0xB88, kLoadFromTitle = 0xB89;

bind::Fn<void(void* menu)> TitleShowSelectList{"title", "TitleShowSelectList"};
bind::Fn<void(void* menu)> TitleContinue{"title", "TitleContinue"};
bind::Fn<void(void* ui, u32 page)> UIClosePage{"title", "UIClosePage"};
bind::Fn<void(u8* state, u32 bit)> GameStateClear{"title", "GameStateClear"};
bind::Var<void**> UIManager{"title", "g_UIManager"};
bind::Var<u8*> RenderSystem{"title", "g_RenderSystem"};
bind::Var<long> RenderHeld{"title", "g_RenderHeld"};
bind::Fn<void(u8* render, i32 mode)> RenderSetMode{"title", "RenderSetMode"};

bind::Fn<void(void* splash, u8 step)> SplashStep{"title", "SplashStep"};
bind::Fn<void(void* splash)> SplashSkip{"title", "SplashSkip"};

decltype(TitleShowSelectList)::Ptr o_show;
decltype(SplashStep)::Ptr o_step;
void* g_splash = nullptr;
bool g_started = false;
void* g_menu = nullptr;
u64 g_shown = 0;

void OnShow(void* menu) {
    if (!g_menu) Log("title: the menu is there");
    g_menu = menu;
    g_shown = NowMs();
    o_show(menu);
}
void OnStep(void* splash, u8 step) {
    o_step(splash, step);
    g_splash = step >= 4 && step < 9 ? splash : nullptr;
}
bool Loaded() { u8* gm = *game::GameModule; return At<i32>(gm, kLoadLeft) == 0 && At<u8>(gm, kHeld); }
}  // namespace

bool Setup() {
    return bind::Missing("title").empty() && hook::Install(TitleShowSelectList, &OnShow, &o_show) && hook::Install(SplashStep, &OnStep, &o_step);
}
// How this run begins: "menu", "continue", "slot:<type>:<n>", "session:<n>" (the mod's own save); "join" waits for the host's world.
void StartFlow() {
    if (g_started || !Ready()) return;
    const std::string& s = g_set.start;
    g_started = true;
    if (s == "continue") g_started = Continue();
    else if (s.starts_with("session:")) g_started = transfer::StartKept(std::atoi(s.c_str() + 8));
    else if (s.starts_with("slot:")) {
        const std::size_t c = s.find(':', 5);
        g_started = transfer::QueueLoad(static_cast<u8>(std::atoi(s.c_str() + 5)), static_cast<u8>(c == s.npos ? 0 : std::atoi(s.c_str() + c + 1)), 1);
    }
}
void Start(const std::string& how) { g_set.start = how; g_started = false; }

void Frame() {
    StartFlow();
    // The logos hide the loading of the last save. When that is done they only cost time: skip them the way a button does.
    if (!g_splash || g_world.phase != Phase::title || !Loaded()) return;
    void* splash = g_splash;
    g_splash = nullptr;
    Log("title: the logos are skipped");
    At<u8>(splash, 0x128) = 1;
    SplashSkip(splash);
}

bool Ready() {
    if (g_world.phase != Phase::title) { g_menu = nullptr; return false; }
    return g_menu && NowMs() - g_shown > 500 && Loaded();
}
bool Continue() {
    if (!Ready()) return false;
    Log("title: continue");
    TitleContinue(g_menu);
    return true;
}
bool Leave() {
    if (!Ready() || !UIManager || !*UIManager || !**UIManager) return false;
    // The title holds the drawing of the world back. Without this the world runs and the screen keeps the loading picture.
    const u8* pipelines = At<u8*>(*RenderSystem, 0x868BB0);
    if (pipelines && At<i32>(pipelines, 0x48) > 0) {
        InterlockedExchange(reinterpret_cast<volatile long*>(RenderHeld.at), 0);
        At<u8>(*game::RenderConfig, 0xAAA) = 1;
    } else {
        At<u8>(*game::RenderConfig, 0xAA9) = 0;
        RenderSetMode(*RenderSystem, 1);
    }
    UIClosePage(**UIManager, kPage);
    GameStateClear(*game::GameState, kWaitOnTitle);
    At<u8>(*game::GameModule, kLoadFromTitle) = 1;
    return true;
}
} // namespace st2::title
