// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Where everything starts. DllMain changes imports only; the hooks go in when the game has set itself up; from then on one place per
// frame applies what others did (before the game's update) and publishes what happened here (after it).

#include "../net/join_code.hpp"
#include "../proxy/forwards.inc"
#include "crash.hpp"
#include "feature.hpp"
#include "hook.hpp"
#include "pipe.hpp"
#include "platform.hpp"
#include "shot.hpp"
#include "status.hpp"
#include "title.hpp"
#include "transfer.hpp"
#include "world.hpp"

namespace st2 {
namespace {

bind::Fn<bool(void* app)> GameInit{"boot", "GameInit"};
bind::Fn<void(void* app)> MainUpdate{"boot", "MainUpdate"};
bind::Fn<bool(void* game, u8 group)> Pause{"boot", "GameModule_Pause"};
bind::Fn<bool(void* game, u8 group)> Unpause{"boot", "GameModule_Unpause"};
decltype(GameInit)::Ptr o_init;
decltype(MainUpdate)::Ptr o_update;
decltype(Pause)::Ptr o_pause, o_unpause;

bool g_ready = false;       // the framework stands
u32 g_epoch = 0;
double g_before_ms = 0;

double Now() {
    static const double f = [] { LARGE_INTEGER x; QueryPerformanceFrequency(&x); return 1000.0 / static_cast<double>(x.QuadPart); }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * f;
}

// Any feature that faults is out at once; three faults in a short time and it stays out. The others go on.
template <class F> void Do(Feature& f, F&& what) {
    if (f.state == FeatureState::failed || f.state == FeatureState::off) return;
    if (Guarded(f.name, what)) return;
    const u64 now = NowMs();
    if (now - f.fault_ms > 600000) f.faults = 0;
    f.fault_ms = now;
    if (++f.faults < 3) { f.state = FeatureState::degraded; return; }
    f.state = FeatureState::failed;
    f.Note("stopped after three faults");
    Guarded(f.name, [&] { f.Stopped(); });
}

void SetupFeatures() {
    for (Feature* f : Features()) {
        if (!g_set.on((std::string("features.") + f->name).c_str(), true)) { f->state = FeatureState::off; continue; }
        if (const auto m = bind::Missing(f->name); !m.empty()) {
            std::string s;
            for (const auto& x : m) s += " " + x;
            f->state = FeatureState::failed;
            f->Note("not found in this game version:" + s);
            continue;
        }
        Do(*f, [&] { f->Types(); f->Setup(); if (f->state == FeatureState::waiting) f->state = FeatureState::ok; });
    }
}

// The groups the game pauses the world with. 1 belongs to loading and must stay; the others are menus, photo mode and scripts, which
// must not stop a world others are in. A load pauses with group 0 while the old world still counts as loaded: that one must stay too, or
// the player is updated on other threads while he is taken apart.
i32 g_skipped[256]{}, g_let[256]{};       // of each group: taken from the game, and let through because nobody else stood in the world yet
bool OnPause(void* game, u8 group) {
    if (group != 1 && Feature::Acting() && !game::LoadBusy()) { ++g_skipped[group]; return true; }
    if (group > 1) ++g_let[group];
    return o_pause(game, group);
}
bool OnUnpause(void* game, u8 group) {
    if (g_skipped[group] > 0) { --g_skipped[group]; return true; }
    if (g_let[group] > 0) --g_let[group];
    return o_unpause(game, group);
}
// A menu opened in the first moment after a load, or before the session was up: it must not hold the world either once others are in it.
void TakePausesBack() {
    if (!Feature::Acting() || game::LoadBusy()) return;
    for (int g = 2; g < 256; ++g) for (; g_let[g] > 0; --g_let[g]) {
        Log("a pause of group %d is taken back", g);
        o_unpause(*game::GameModule, static_cast<u8>(g));
        ++g_skipped[g];
    }
}

// The game waits at its end until all it loaded is let go, and that waits for the entities removed last, which only another frame deletes.
// So nothing may be taken out of the world in the last frame: from here on the mod leaves it as it is.
bool Ending() { return platform::Quitting(); }

void Before() {
    if (Ending()) return;
    platform::EveryFrame();   // waits here when the frame rate is capped
    const double t = Now();
    static bool first = true;
    if (first) { first = false; platform::FirstFrame(); }
    Guarded("observe", game::Observe);
    Guarded("pause", TakePausesBack);
    session::Pump();
    Guarded("title", title::Frame);
    Guarded("transfer", transfer::Frame);
    pipe::Frame();
    if (Ending()) return;
    static double last = t;
    const float dt = static_cast<float>((t - last) / 1000);
    last = t;
    if (session::Up() && g_epoch != session::Epoch()) {
        g_epoch = session::Epoch();
        Log("session %u: this is player %u of %zu", g_epoch, session::Self(), session::Players().size());
        for (Feature* f : Features()) { f->faults = 0; Do(*f, [&] { f->SessionStart(); }); }
    }
    for (Feature* f : Features()) Do(*f, [&] { f->Before(dt); });
    g_before_ms = Now() - t;
}
void After() {
    if (Ending()) return;
    const double t = Now();
    for (Feature* f : Features()) Do(*f, [&] { f->After(0); });
    Guarded("status", [&] { status::Frame(g_before_ms + Now() - t); });
}

void OnUpdate(void* app) {
    if (g_ready) Before();
    o_update(app);
    if (g_ready) After();
}
bool OnInit(void* app) {
    const bool r = o_init(app);
    crash::Install();
    Log("game set up: %d", r);
    return r;
}

// "+st2_join <code>": Steam started the game for an accepted invitation.
void CommandLine() {
    const char* c = std::strstr(GetCommandLineA(), kConnectVerb);
    JoinCode code;
    if (!c || !ParseConnectString(c, code)) return;
    Settings& s = g_set;
    s.role = "guest";
    s.secret = code.secret;
    s.host = code.address;
    s.transport = code.steam_id() ? "steam" : "udp";
    s.start = "join";
    s.redirect = true;
    Log("started for an invitation");
}

// The mod's folder, or nothing: then this is only Windows' winhttp.dll by another way, and the game is untouched. That is every start but
// one from the launcher (or a test run), which name the folder, and one by Steam for an accepted invitation. Other programs in the
// game's folder load this file too.
std::wstring Folder() {
    wchar_t exe[1024]{}, dir[1024]{};
    GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe) - 1);
    const std::wstring path = exe;
    const std::size_t name = path.find_last_of(L'\\') + 1;
    if (_wcsicmp(path.c_str() + name, L"DS2.exe") != 0) return {};
    const DWORD n = GetEnvironmentVariableW(L"ST2_DIR", dir, ARRAYSIZE(dir));
    if (n && n < ARRAYSIZE(dir)) return dir;
    if (!std::strstr(GetCommandLineA(), kConnectVerb)) return {};
    const std::wstring own = path.substr(0, name) + L"stranded_together_2";
    SetEnvironmentVariableW(L"ST2_DIR", own.c_str());
    return own;
}

void Attach() {
    const std::wstring dir = Folder();
    if (dir.empty()) return;
    LogOpen(dir.c_str());
    Log("Stranded Together 2 %s, pid %lu", ST2_VERSION, GetCurrentProcessId());
    LoadSettings();
    CommandLine();
    Log("role %s over %s, start %s%s%s", g_set.role.c_str(), g_set.transport.c_str(), g_set.start.c_str(), g_set.redirect ? ", sandboxed" : "", g_set.hidden ? ", hidden" : "");
    platform::Early();
    bool known = false;
    bind::Resolve(known);
    if (!bind::Missing("boot").empty() || !bind::Missing("platform").empty()) {
        LogError("this version of the game is not known: the mod stays out");
        return;
    }
    platform::Hooks();
    if (!hook::Install(GameInit, &OnInit, &o_init) || !hook::Install(MainUpdate, &OnUpdate, &o_update)) return;
    hook::Install(Pause, &OnPause, &o_pause);
    hook::Install(Unpause, &OnUnpause, &o_unpause);
    shot::Setup();
    if (title::Setup() && transfer::Setup()) { SetupFeatures(); session::Start(); }
    pipe::Start();
    g_ready = true;
}
}  // namespace

} // namespace st2

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        st2::g_self = self;
        st2::Attach();
    }
    return TRUE;
}
