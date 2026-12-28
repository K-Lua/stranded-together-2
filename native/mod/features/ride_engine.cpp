// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The engine of a copy. The game runs a vehicle's engine, its sound and its exhaust only while something drives it, and asks that something, the
// controller, what it does. So a copy gets a controller of ours that repeats what the friend does. No driver is named to the game: enemies, signs
// and prompts see the copy as before. SetDriver is not the way to that: what it calls reads the driver's entity unasked, and a fault in there
// leaves the vehicle locked for ever. So its few fields about the controller are written here, and nothing of the game's is called.
#include <algorithm>
#include <array>

#include "../hook.hpp"
#include "ride_engine.hpp"
#include "vehicle_lock.hpp"

namespace st2::ride {
namespace {
bind::Fn<u8(u8* v, const u64* rider, u8 on, u8* controller, u8 keep)> SetDriver{"vehicles", "Vehicle_SetDriver"};
u8 (*o_set_driver)(u8*, const u64*, u8, u8*, u8) = nullptr;

// Laid out as the game's: the block the vehicle reads is at +8 to +0x38, and some code writes a little behind it. Never freed: a vehicle on
// its way out may still ask it.
struct Controller {
    void** vt;
    u8 rest[0x178];
    u8* v;                                     // ours: the copy it belongs to, nullptr: free
    bool seen, open;
    u64 next_ms;
    SRWLOCK lock;
    Controls now;
};
std::array<Controller, 16> g_engines{};

void* Dtor(Controller* c, u32) { return c; }
void Update(u8* c, float) {
    auto* e = reinterpret_cast<Controller*>(c);
    AcquireSRWLockShared(&e->lock);
    const Controls f = e->now;
    ReleaseSRWLockShared(&e->lock);
    Write(c, f);
}
void Clear(u8* c) { Write(c, {}); }
u8 Reversing(const u8* c) { const u8* v = At<u8*>(c, 0x30); return At<float>(c, 0x08) < 0 && At<float>(c, 0x38) < 0.5f && v && At<float>(v, 0x518) < 0; }
float Brakes(const u8* c) {
    const u8* v = At<u8*>(c, 0x30);
    return !Reversing(c) && At<float>(c, 0x08) < 0 && At<float>(c, 0x38) < 0.5f && v && At<float>(v, 0x518) > 0 ? -At<float>(c, 0x08) : 0;
}
void Told() {}
void* g_vt[] = {reinterpret_cast<void*>(&Dtor), reinterpret_cast<void*>(&Update), reinterpret_cast<void*>(&Clear),
                reinterpret_cast<void*>(&Reversing), reinterpret_cast<void*>(&Brakes), reinterpret_cast<void*>(&Told)};

Controller* OursAt(const u8* v) {
    const auto e = std::find_if(g_engines.begin(), g_engines.end(), [v](const Controller& x) { return At<const u8*>(v, 0x5C0) == reinterpret_cast<const u8*>(&x); });
    return e == g_engines.end() ? nullptr : &*e;
}
// Takes off whichever controller of ours it has, also one of a world before. Only for a vehicle that is there.
// stop: and its engine with it, as when a player gets off.
void Take(u8* v, bool stop = true) {
    if (!OursAt(v)) return;
    u8* const body = At<u8*>(v, 0x340);
    const bool there = body && Readable(body + 0x438, 8);                  // asked before the lock: nothing in there should fault
    LockedVehicle(v, [v, body, there, stop] {
        Controller* e = OursAt(v);
        if (!e) return;
        At<u8*>(v, 0x5C0) = nullptr;
        At<i32>(v, 0x4FC) = 0;
        At<u8>(v, 0x505) = 0;
        At<u16>(v, 0x9E0) &= ~2;
        At<u32>(v, 0x4E8) &= ~0x100u;
        if (stop) At<u32>(v, 0x4F4) = (At<u32>(v, 0x4F4) & ~0x21u) | 2;
        if (e->v == v) e->v = nullptr;
        if (there && At<u8*>(v, 0x340) == body) At<u64>(body, 0x438) = 0;
    });
}
void Give(Controller& e, u8* v) {
    Take(v);
    LockedVehicle(v, [&e, v] {
        const u32 is = At<u32>(v, 0x4E4);
        if (At<u64>(v, 0x98) >> 9 & 1 || At<i32>(v, 0x4FC) != 0 || At<u8*>(v, 0x5C0) || is == 5 || is == 6) return;   // asleep, driven, broken or drowned
        u8* c = reinterpret_cast<u8*>(&e);
        Clear(c);
        At<u8*>(c, 0x30) = v;
        At<i32>(v, 0x4FC) = 1;
        At<u8>(v, 0x505) = 2;                  // not the player
        At<u8*>(v, 0x5C0) = c;
        At<u16>(v, 0x9E0) |= 2;
        At<u32>(v, 0x4F0) &= ~0x200u;
        At<u32>(v, 0x4F4) = (At<u32>(v, 0x4F4) & ~2u) | 1;                 // and starts, as when he gets on
        e.v = v;
        e.open = false;
    });
}
// The local player gets on, at the wheel or beside it: the game puts nobody into a vehicle that is driven.
u8 OnSetDriver(u8* v, const u64* rider, u8 on, u8* controller, u8 keep) {
    if (on && v) Take(v, false);
    return o_set_driver(v, rider, on, controller, keep);
}
}  // namespace

bool SetupEngines() {
    for (Controller& e : g_engines) e.vt = g_vt;
    return hook::Install(SetDriver, &OnSetDriver, &o_set_driver);
}
void Engine(u8* v, const Controls& c, bool open) {
    Controller* mine = nullptr;
    for (Controller& e : g_engines) if (e.v == v) mine = &e;
    const u64 now = NowMs();
    if (!mine) {
        for (Controller& e : g_engines) if (!e.v && now >= e.next_ms) { mine = &e; break; }
        if (!mine) return;
        mine->next_ms = now + 1000;
        Give(*mine, v);
        if (mine->v != v) return;
    }
    mine->seen = true;
    if (mine->open != open) LockedVehicle(v, [mine, v, open] { if (OursAt(v) == mine) { At<i32>(v, 0x4FC) = open ? 0 : 1; mine->open = open; } });
    AcquireSRWLockExclusive(&mine->lock);
    mine->now = c;
    ReleaseSRWLockExclusive(&mine->lock);
}
void EnginesDone(const std::unordered_map<u8*, u64>& here) {
    // Every vehicle is looked at, not only those we know of: none may keep a controller of ours that nobody feeds.
    for (const auto& [v, cid] : here) if (const Controller* e = OursAt(v); e && !(e->v == v && e->seen)) Take(v);
    for (Controller& e : g_engines) {
        e.seen = false;
        if (e.v && !here.contains(e.v)) e.v = nullptr;   // removed, or its world is gone: not to be touched
    }
}
void Unmanned(u8* carrier, const std::function<void()>& write) {
    std::array<std::pair<u8*, u8>, std::tuple_size_v<decltype(g_engines)> + 1> was{};
    std::size_t n = 0;
    const auto empty = [&](u8* v) { if (v) was[n++] = {v, std::exchange(At<u8>(v, 0x505), u8{0})}; };
    empty(carrier);
    for (Controller& e : g_engines) if (e.v != carrier) empty(e.v);
    write();
    while (n--) if (const auto& [v, by] = was[n]; v == carrier || OursAt(v)) At<u8>(v, 0x505) = by;
}
int Engines() { return static_cast<int>(std::count_if(g_engines.begin(), g_engines.end(), [](const Controller& e) { return e.v != nullptr; })); }

} // namespace st2::ride
