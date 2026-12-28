// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "title.hpp"

#include "bind.hpp"
#include "hook.hpp"
#include "json.hpp"
#include "title_rules.hpp"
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

// ---- a guest's menu. The page is the game's own; what its entries say and whether they show comes out of its data source, as ever.
bind::Fn<void(void* data)> TitleMenuData_Update{"menu", "TitleMenuData_Update"};
bind::Fn<void(void* menu, float dt)> TitleMenu_Update{"menu", "TitleMenu_Update"};
bind::Fn<void(void* menu)> Title_OnNewGame{"menu", "Title_OnNewGame"};
bind::Fn<void(void* menu)> Title_OnContinueGame{"menu", "Title_OnContinueGame"};
bind::Fn<void(void* menu)> Title_OnSelectLoadSlot{"menu", "Title_OnSelectLoadSlot"};
bind::Fn<void(void* menu)> Title_OnStartSynopsis{"menu", "Title_OnStartSynopsis"};
bind::Fn<void(void* menu)> Title_OnOpenUpdateInfo{"menu", "Title_OnOpenUpdateInfo"};
bind::Fn<void(void* menu)> TitleMenu_NotNow{"menu", "TitleMenu_NotNow"};
bind::Fn<u8*(void* map, void* parent, const u32* key, i32 index)> DataSource_Entry{"menu", "DataSource_Entry"};
bind::Fn<u64(void* map, void* entry, const bool* v)> DataSource_SetBool{"menu", "DataSource_SetBool"};
bind::Fn<u64(void* map, void* entry, void* string)> DataSource_SetText{"menu", "DataSource_SetText"};
bind::Fn<void(void* tag, bool on)> Tag_SetVisible{"menu", "Tag_SetVisible"};
bind::Fn<void(void* unused, bool preload, bool unpause)> ReturnToTitle{"menu", "ReturnToTitle"};
bind::Fn<void(void* string, const char* text, i32 length)> String_AssignBuffer{"menu", "String_AssignBuffer"};
bind::Fn<void(void* string)> String_Release{"menu", "String_Release"};
bind::Var<char> EmptyString{"menu", "EmptyStringText"};
bind::Var<u8> Application{"menu", "g_Application"};
bind::Fn<i32(void* map, const u8* key)> UI_StateIndex{"menu", "UI_StateIndex"};
bind::Var<u8*> UIInput{"menu", "g_UIInput"};

constexpr u32 kHasSave = 0x7339FA72, kNewGame = 0x06F2B2AF;             // crc32c of the names the page binds to: "is there a save", the text of New Game
constexpr u32 kContinue = 0x3774B9F7, kLoadGame = 0x43F7DF2A, kRecap = 0x33647238, kUpdates = 0x72AF794D;     // the texts of the others
constexpr u64 kEntryNewGame = 0x0C70B11DC4FC, kEntryOptions = 0xCCE0A7D86DF6, kEntryQuit = 0x5C71EF57AE2B;     // first six bytes of the GUIDs of the entries in the page's data

decltype(TitleMenuData_Update)::Ptr o_data;
decltype(TitleMenu_Update)::Ptr o_menu;
decltype(Title_OnNewGame)::Ptr o_new, o_continue, o_slot, o_recap, o_updates;
bool g_ours = false;                    // the hooks are in, and this is a guest
bool g_host_ours = false;               // the same, a host
std::mutex g_line_mutex;                // the menu may be updated on another thread than the game
std::string g_line;
bool g_line_press = false;              // choosing the line does something
std::atomic<bool> g_pressed{false};
std::atomic<int> g_hidden{-1};          // entries taken away; -1: no menu yet, -2: not the menu we know

int Language() { return Application ? At<i32>(Application.at, 0x98) : 1; }
std::string LineNow() { std::lock_guard l(g_line_mutex); return g_line; }

u8* DataEntry(u8* data, u32 key) { return DataSource_Entry(data + 0x20, data + 0x28, &key, 0); }
std::string TextOf(const u8* entry) { return At<i32>(entry, 0x30) == 4 && At<const char*>(entry, 0x38) ? At<const char*>(entry, 0x38) : ""; }
void Say(u8* data, u8* entry, const std::string& text) {
    if (TextOf(entry) == text) return;
    void* s = EmptyString.at;
    String_AssignBuffer(&s, text.data(), static_cast<i32>(text.size()));
    DataSource_SetText(data + 0x20, entry, &s);
    String_Release(&s);
}
void OnData(u8* data) {
    o_data(data);
    const std::string line = LineNow();
    if (line.empty()) return;
    const bool none = false;
    DataSource_SetBool(data + 0x20, DataEntry(data, kHasSave), &none);
    Say(data, DataEntry(data, kNewGame), line);
}
void OnMenu(u8* menu, float dt) {
    o_menu(menu, dt);
    const u8* list = At<u8*>(menu, 0xF8);
    const i32 n = list ? At<i32>(list, 0x20) : 0;
    if (n <= 0 || n > 64) return;
    u8** entries = At<u8**>(list, 0x28);
    const auto id = [&](i32 i) { const u8* data = At<u8*>(entries[i], 0x58); return data ? At<u64>(data, 0x10) & 0xFFFFFFFFFFFF : 0; };
    int stay = 0, hidden = 0;
    const auto stays = [](u64 g) { return g == kEntryNewGame || g == kEntryOptions || g == kEntryQuit; };
    for (i32 i = 0; i < n; ++i) stay += stays(id(i));
    if (stay != 3) {
        if (g_hidden.exchange(-2) != -2) Log("title: the menu has other entries than expected (%d of 3 known): they stay", stay);
        return;
    }
    for (i32 i = 0; i < n; ++i) {
        if (stays(id(i))) continue;
        ++hidden;
        if (At<u8>(entries[i], 0xC0)) Tag_SetVisible(entries[i], false);      // the page shows some again when their value changes
    }
    if (g_hidden.exchange(hidden) != hidden) Log("title: the guest's menu, %d entries taken away", hidden);
}
void OnNewGame(void* menu) {
    { std::lock_guard l(g_line_mutex); if (g_line_press) { g_pressed = true; return; } }
    TitleMenu_NotNow(menu);
}
void OnOther(void* menu) { TitleMenu_NotNow(menu); }      // not in a guest's menu; if an entry shows all the same, it starts nothing

std::atomic<bool> g_tell{false};        // he accepted an invitation that this game cannot follow
void Declined() {
    static u32 s_seen = 0;
    static u64 s_wait = 0, s_until = 0;      // for half a minute once the menu is there, if that is soon
    const u64 now = NowMs();
    if (std::exchange(s_seen, session::Declined()) != session::Declined()) s_wait = now + 300000;
    if (now < s_wait && Ready()) { s_wait = 0; s_until = now + 30000; }
    g_tell = now < s_until;
}

// ---- the host's menu, when a session of his is ahead of the game's newest save. The first entry leads there, and the game's own Continue,
// New Game and Load Game move down by one, and the recap to the place behind the options: what the game tells about its updates makes room for
// it. Without a save of the game's there is nothing to move.
std::atomic<int> g_offer{0};            // 0 the game's menu, 1 moved, 2 only the first entry is ours
std::atomic<bool> g_play{false};
std::atomic<int> g_step{-1};            // Flow()'s step, for the tests
std::atomic<int> g_cursor{0};           // the same: Cursor
std::atomic<bool> g_new{false};         // he answers the questions of a new game, or it begins
std::atomic<bool> g_first{false};       // the first entry has appeared under a list that stood on the second one already

// The menu's own state: at +0x38 the step it is in.
const u8* Flow() {
    if (!UIManager || !*UIManager || !**UIManager) return nullptr;
    u8* map = static_cast<u8*>(**UIManager) + 0x19C0;
    const u8 key = 0x25;
    const i32 i = UI_StateIndex(map, &key);
    return i < 0 ? nullptr : At<const u8*>(At<u8*>(map, 0), static_cast<std::size_t>(i) * 0x18);
}
// The list that has the cursor. The game keeps the entry under it and all that is around it, 0x20 bytes each, every one named by its place + 0x40;
// in a list of its own while a note is open.
Cursor CursorAt(const u8* menu) {
    const u8* focus = UIInput && *UIInput ? At<const u8*>(*UIInput, 0xA0) : nullptr;
    if (!focus) return Cursor::elsewhere;
    const std::size_t which = At<i32>(focus, 0x20) ? 0x20 : 0x10;
    const i32 n = At<i32>(focus, which);
    const u8* chain = At<const u8*>(focus, which + 8);
    const u8 *list = At<const u8*>(menu, 0xF8), *difficulty = At<const u8*>(menu, 0x100);
    for (i32 i = 0; chain && i < n && i < 64; ++i) {
        const u8* tag = At<const u8*>(chain, static_cast<std::size_t>(i) * 0x20);
        if (list && tag == list + 0x40) return Cursor::main_list;
        if (difficulty && tag == difficulty + 0x40) return Cursor::difficulty;
    }
    return Cursor::elsewhere;
}
void OnHostMenu(u8* menu, float dt) {
    o_menu(menu, dt);
    const u8* flow = Flow();
    if (!flow) return;
    const u8 step = At<u8>(flow, 0x38);
    g_step = step;
    g_cursor = static_cast<int>(CursorAt(menu));
    g_new = AsksForNew(step, At<i32>(flow, 0x30), static_cast<Cursor>(g_cursor.load()));
    if (step != kMainList) return;
    if (void* list = At<void*>(menu, 0xF8); list && g_first.exchange(false)) {
        const auto call = *static_cast<u8***>(list);
        if (reinterpret_cast<i32 (*)(void*)>(call[0xC8 / 8])(list) == 1) reinterpret_cast<void (*)(void*, i32, i32, i32, i32)>(call[0xC0 / 8])(list, 0, 0, 0, 1);
    }
}
void OnHostData(u8* data) {
    o_data(data);
    static const u32 keys[] = {kContinue, kNewGame, kLoadGame, kRecap, kUpdates};
    constexpr int kAll = std::size(keys);
    static std::string s_own[kAll], s_ours[kAll];          // what the game wrote there, in the player's language, and what we did
    const int offer = g_offer;
    u8* entries[kAll];
    for (int i = 0; i < kAll; ++i) {
        entries[i] = DataEntry(data, keys[i]);
        if (const std::string now = TextOf(entries[i]); now != s_ours[i]) s_own[i] = now;
    }
    if (offer == 2) { const bool yes = true; DataSource_SetBool(data + 0x20, DataEntry(data, kHasSave), &yes); }
    for (int i = 0; i < kAll; ++i) {
        const std::string text = i == kAll - 1 && g_tell ? Text(Language(), Said::invitation) : offer && !i ? Text(Language(), Said::session) : offer == 1 ? s_own[i - 1] : s_own[i];
        if (text.empty()) continue;
        Say(data, entries[i], text);
        s_ours[i] = text == s_own[i] ? "" : text;
    }
}
void HostPress(void* menu, int place) {
    const Press p = PressOf(place, g_offer, transfer::Searching() && NowMs() - g_shown < 10000);
    if (p == Press::session) g_play = true;          // the game thread does it
    else if (p == Press::wait) TitleMenu_NotNow(menu);
    else (p == Press::resume ? o_continue : p == Press::new_game ? o_new : p == Press::load ? o_slot : p == Press::recap ? o_recap : o_updates)(menu);
}
void HostFirst(void* menu) { HostPress(menu, 0); }
void HostSecond(void* menu) { HostPress(menu, 1); }
void HostThird(void* menu) { HostPress(menu, 2); }
void HostFourth(void* menu) { HostPress(menu, 3); }
void HostFifth(void* menu) { HostPress(menu, 4); }
void Host() {
    Declined();
    const int offer = !transfer::SessionAhead() ? 0 : transfer::HasGameSave() ? 1 : 2;
    if (g_offer.exchange(offer) != offer) {
        Log("title: the menu %s", offer ? "offers the session first" : "is the game's own");
        g_first = offer == 2;
    }
    if (g_world.phase == Phase::world || g_world.phase == Phase::room) g_new = false;
    if (g_play && transfer::PlaySession()) { g_play = false; Log("title: the session goes on"); }
}
void SetupHost() {
    if (const auto m = bind::Missing("menu"); !m.empty()) { Log("title: the menu does not offer sessions: %s not found", m[0].c_str()); return; }
    g_host_ours = hook::Install(TitleMenuData_Update, reinterpret_cast<decltype(o_data)>(&OnHostData), &o_data) &&
                  hook::Install(TitleMenu_Update, reinterpret_cast<decltype(o_menu)>(&OnHostMenu), &o_menu) &&
                  hook::Install(Title_OnContinueGame, &HostFirst, &o_continue) && hook::Install(Title_OnNewGame, &HostSecond, &o_new) &&
                  hook::Install(Title_OnSelectLoadSlot, &HostThird, &o_slot) && hook::Install(Title_OnStartSynopsis, &HostFourth, &o_recap) &&
                  hook::Install(Title_OnOpenUpdateInfo, &HostFifth, &o_updates);
}

void Guest() {
    static u64 s_up = NowMs();
    static std::string s_host;
    const u64 now = NowMs();
    if (g_hidden == -1) s_up = now;              // nobody reads it yet
    if (session::Up()) {
        s_up = now;
        if (std::string n = session::Name(kHost); !n.empty()) s_host = std::move(n);
    }
    if (g_pressed.exchange(false) | session::TakeAccepted()) transfer::Rejoin();
    Declined();
    Situation s;
    s.language = Language();
    s.invitation = g_tell;
    s.why = session::Failure();
    s.failed = !s.why.empty();
    s.steam = !std::strcmp(session::StateName(), "waiting");
    s.refused = session::Refused();
    s.up = session::Up();
    s.down_ms = now - s_up;
    s.closed = session::HostClosed();
    s.host = s_host;
    s.phase = transfer::HostPhase();
    s.new_game = transfer::HostBegins();
    s.coming = transfer::Arrival();
    s.percent = session::Arriving();
    s.left = transfer::Left();
    bool press = false;
    std::string line = FirstLine(s, press);
    std::lock_guard l(g_line_mutex);
    if (line != g_line && line.find('%') == line.npos) Log("title: the menu says: %s", line.c_str());
    g_line = std::move(line);
    g_line_press = press;
}
void SetupGuest() {
    if (const auto m = bind::Missing("menu"); !m.empty()) { Log("title: the guest's menu stays the game's own: %s not found", m[0].c_str()); return; }
    g_ours = hook::Install(TitleMenuData_Update, reinterpret_cast<decltype(o_data)>(&OnData), &o_data) &&
             hook::Install(TitleMenu_Update, reinterpret_cast<decltype(o_menu)>(&OnMenu), &o_menu) &&
             hook::Install(Title_OnNewGame, &OnNewGame, &o_new) && hook::Install(Title_OnContinueGame, &OnOther, &o_continue) &&
             hook::Install(Title_OnSelectLoadSlot, &OnOther, &o_slot);
}
bool Loaded() { u8* gm = *game::GameModule; return At<i32>(gm, kLoadLeft) == 0 && At<u8>(gm, kHeld); }
}  // namespace

bool Setup() {
    if (session::GuestRole()) SetupGuest();
    else if (session::HostRole()) SetupHost();
    return bind::Missing("title").empty() && hook::Install(TitleShowSelectList, &OnShow, &o_show) && hook::Install(SplashStep, &OnStep, &o_step);
}
// How this run begins: "menu", "continue", "slot:<type>:<n>", "session:<n>" (the mod's own save, "old<n>" one of 0.1.0); "join" waits for the host's world.
void StartFlow() {
    if (g_started || !Ready()) return;
    const std::string& s = g_set.start;
    g_started = true;
    if (s == "continue") g_started = Continue();
    else if (s.starts_with("session:")) g_started = transfer::StartKept(s.substr(8));
    else if (s.starts_with("slot:")) {
        const std::size_t c = s.find(':', 5);
        g_started = transfer::QueueLoad(static_cast<u8>(std::atoi(s.c_str() + 5)), static_cast<u8>(c == s.npos ? 0 : std::atoi(s.c_str() + c + 1)), 1);
    }
}
void Start(const std::string& how) { g_set.start = how; g_started = false; }

void Frame() {
    if (g_world.phase != Phase::title) { g_menu = nullptr; g_play = false; }      // the next one is another
    StartFlow();
    if (g_ours) Guest();
    if (g_host_ours) Host();
    // The logos hide the loading of the last save. When that is done they only cost time: skip them the way a button does.
    if (!g_splash || g_world.phase != Phase::title || !Loaded()) return;
    void* splash = g_splash;
    g_splash = nullptr;
    Log("title: the logos are skipped");
    At<u8>(splash, 0x128) = 1;
    SplashSkip(splash);
}

bool Ready() {
    return g_world.phase == Phase::title && g_menu && NowMs() - g_shown > 500 && Loaded();
}
bool Continue() {
    if (!Ready()) return false;
    Log("title: continue");
    (o_continue ? o_continue : TitleContinue.ptr())(g_menu);      // the game's own, whatever the menu offers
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
bool NewGame() { return g_new; }
bool Return() {
    if (!ReturnToTitle) return false;
    ReturnToTitle(nullptr, true, false);
    return true;
}
std::string Describe() {
    const bool again = [] { std::lock_guard l(g_line_mutex); return g_line_press; }();
    return Json().Bool("ready", Ready()).Str("line", g_ours ? LineNow() : "").Bool("again", again).Int("hidden", g_hidden).Int("offer", g_offer).Int("step", g_step).Int("cursor", g_cursor).Bool("new", g_new).Fields();
}
} // namespace st2::title
