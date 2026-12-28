// The engine of a friend's vehicle: the controller it gets here, on vehicles made of plain memory. No way out may leave one locked or driven by nobody.
#include <windows.h>

#include <thread>

#include "check.hpp"
#include "mod/features/ride_engine.hpp"
#include "mod/hook.hpp"

using namespace st2;

static u64 g_now = 1000;
static u8 (*g_on_set_driver)(u8*, const u64*, u8, u8*, u8) = nullptr;
static u8 SetDriver(u8* v, const u64*, u8 on, u8*, u8) { return on && At<i32>(v, 0x4FC) == 0; }   // as the game: not into one that is driven
namespace st2 {
u64 NowMs() { return g_now += 2000; }
bool Readable(const void* p, std::size_t) { MEMORY_BASIC_INFORMATION m; return VirtualQuery(p, &m, sizeof m) && m.State == MEM_COMMIT; }
bind::Item::Item(const char* f, const char* n) : feature(f), name(n) {}
bool hook::Install(const bind::Item&, void* detour, void** original) {
    g_on_set_driver = reinterpret_cast<decltype(g_on_set_driver)>(detour);
    *original = reinterpret_cast<void*>(&SetDriver);
    return true;
}
}

struct Vehicle {
    alignas(16) u8 v[0x10E0]{}, body[0x500]{};
    Vehicle() { InitializeCriticalSection(Lock()); At<u8*>(v, 0x340) = body; At<u32>(v, 0x4E4) = 2; }
    CRITICAL_SECTION* Lock() { return reinterpret_cast<CRITICAL_SECTION*>(v + 0x2A8); }
    bool Free() {                                  // could another thread have it?
        bool is = false;
        std::thread([&] { if ((is = TryEnterCriticalSection(Lock()))) LeaveCriticalSection(Lock()); }).join();
        return is;
    }
    bool Driven() const { return At<i32>(v, 0x4FC) != 0 && At<const u8*>(v, 0x5C0); }
    bool Bare() const { return At<i32>(v, 0x4FC) == 0 && !At<const u8*>(v, 0x5C0); }
    bool AsBefore() const { return At<i32>(v, 0x4FC) == 0 && !At<const u8*>(v, 0x5C0) && !(At<u32>(v, 0x4F4) & 1); }
};
static bool Faults(void (*f)(u8*), u8* v) { __try { f(v); return false; } __except (EXCEPTION_EXECUTE_HANDLER) { return true; } }

int main() {
    using Here = std::unordered_map<u8*, u64>;
    CHECK(ride::SetupEngines());
    static Vehicle a, b, asleep, broken, his;
    Here here{{a.v, 1}, {b.v, 2}, {asleep.v, 3}, {broken.v, 4}, {his.v, 5}};
    const auto frame = [&](std::initializer_list<Vehicle*> driven) { for (Vehicle* x : driven) ride::Engine(x->v, {0.5f, 0, -1, 1, 0.8f, 0x100}, false); ride::EnginesDone(here); };

    // A friend drives: the copy hears what he does. He gets off: it is as before.
    for (int i = 0; i < 40; ++i) {
        frame({&a, &b});
        CHECK(a.Driven() && b.Driven() && At<u8*>(a.v, 0x5C0) != At<u8*>(b.v, 0x5C0) && (At<u32>(a.v, 0x4F4) & 3) == 1 && ride::Engines() == 2);
        u8* c = At<u8*>(a.v, 0x5C0);
        (At<void (**)(u8*, float)>(c, 0)[1])(c, 0.016f);
        CHECK(At<float>(c, 8) == 0.5f && At<float>(c, 0x10) == -1 && At<u16>(c, 0x24) == 0x100 && At<u8*>(c, 0x30) == a.v);
        frame({&b});
        CHECK(a.AsBefore() && b.Driven() && a.Free());
        frame({});
        CHECK(b.AsBefore() && b.Free() && ride::Engines() == 0);
    }
    // Asleep, broken, or with a driver of the game's own: left alone.
    At<u64>(asleep.v, 0x98) = 1 << 9;
    At<u32>(broken.v, 0x4E4) = 5;
    u8 other[0x100]{};
    At<u8*>(his.v, 0x5C0) = other; At<i32>(his.v, 0x4FC) = 1;
    frame({&asleep, &broken, &his});
    CHECK(!asleep.Driven() && !broken.Driven() && At<u8*>(his.v, 0x5C0) == other && ride::Engines() == 0 && asleep.Free() && broken.Free() && his.Free());
    // The local player gets on it: ours makes room, and comes back only when he is gone.
    frame({&a});
    const u64 me = 5;
    CHECK(g_on_set_driver(a.v, &me, 1, other, 0) == 1 && a.Bare() && (At<u32>(a.v, 0x4F4) & 3) == 1 && ride::Engines() == 0 && a.Free());
    // The seat beside the friend is free: the game must not take it for driven, or nobody could get on. The engine runs on.
    const auto open = [&](bool is) { ride::Engine(a.v, {}, is); ride::EnginesDone(here); };
    open(true);
    CHECK(At<i32>(a.v, 0x4FC) == 0 && At<u8*>(a.v, 0x5C0) && (At<u32>(a.v, 0x4F4) & 3) == 1 && a.Free());
    open(false);
    CHECK(a.Driven());
    open(true);
    CHECK(g_on_set_driver(a.v, &me, 1, other, 0) == 1 && a.Bare() && ride::Engines() == 0);
    open(true);
    frame({});
    CHECK(a.AsBefore() && a.Free());
    // A save is written: nobody at the wheel of a friend's vehicle, nor where this player sits beside. Afterwards as before.
    At<u8>(b.v, 0x505) = 1;
    At<u8>(his.v, 0x505) = 1;
    frame({&a});
    int wrote = 0;
    ride::Unmanned(b.v, [&] { wrote += At<u8>(a.v, 0x505) == 0 && At<u8>(b.v, 0x505) == 0 && At<u8>(his.v, 0x505) == 1; });
    CHECK(wrote == 1 && At<u8>(a.v, 0x505) == 2 && At<u8>(b.v, 0x505) == 1);
    ride::Unmanned(nullptr, [&] { wrote += At<u8>(a.v, 0x505) == 0 && At<u8>(b.v, 0x505) == 1; frame({}); });
    CHECK(wrote == 2 && At<u8>(a.v, 0x505) == 0);
    At<u8>(b.v, 0x505) = At<u8>(his.v, 0x505) = 0;
    // Removed: nothing of it is touched any more.
    frame({&a});
    here.erase(a.v);
    u8 before[0x10E0];
    std::memcpy(before, a.v, sizeof before);
    frame({});
    CHECK(!std::memcmp(before, a.v, sizeof before) && ride::Engines() == 0);
    // The list was away for a moment and the vehicle is still there, with ours on it: found again, whoever has it now.
    here[a.v] = 1;
    frame({});
    CHECK(a.AsBefore());
    frame({&a});
    ride::EnginesDone({});
    CHECK(a.Driven());
    CHECK(g_on_set_driver(a.v, &me, 1, other, 0) == 1);       // a player can still get on
    frame({&a});
    ride::EnginesDone({});
    frame({&b, &a});
    CHECK(a.Driven() && b.Driven() && At<u8*>(a.v, 0x5C0) != At<u8*>(b.v, 0x5C0));
    frame({});
    CHECK(a.AsBefore() && b.AsBefore());
    // Its body is gone: ours comes off without a fault.
    frame({&a});
    At<u8*>(a.v, 0x340) = reinterpret_cast<u8*>(0x10);
    CHECK(!Faults([](u8* v) { g_on_set_driver(v, nullptr, 1, nullptr, 0); }, a.v));
    CHECK(a.Free() && a.Bare());
    At<u8*>(a.v, 0x340) = a.body;
    frame({&a});
    CHECK(a.Driven() && a.Free());
    frame({});
    // A fault with the lock held, caught far up: the lock is free all the same. The vehicle lies over the end of a page, what follows +0x800 cannot be written.
    u8* pages = static_cast<u8*>(VirtualAlloc(nullptr, 0x3000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    Vehicle& split = *new (pages + 0x800) Vehicle;
    DWORD old;
    here[split.v] = 6;
    CHECK(VirtualProtect(pages + 0x1000, 0x1000, PAGE_READONLY, &old));
    CHECK(Faults([](u8* v) { ride::Engine(v, {}, false); }, split.v) && split.Free());
    CHECK(Faults([](u8* v) { g_on_set_driver(v, nullptr, 1, nullptr, 0); }, split.v) && split.Free());
    CHECK(VirtualProtect(pages + 0x1000, 0x1000, PAGE_READWRITE, &old));
    frame({});
    CHECK(split.AsBefore() && split.Free() && ride::Engines() == 0);
    frame({&split});
    CHECK(split.Driven() && split.Free());
    std::puts("ok");
}
