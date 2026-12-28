// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// What a crash that Guarded catches leaves behind: no lock. Built with /EHa as the mod is; with /EHsc the destructors would not run.
#include <thread>

#include "check.hpp"
#include "mod/common.hpp"
#include "mod/features/vehicle_lock.hpp"

using namespace st2;

static const volatile int* const g_nowhere = reinterpret_cast<const volatile int*>(8);
static int g_sum = 0;
__declspec(noinline) static void Fault() { g_sum += *g_nowhere; }

// Asked from another thread, as the game's own would.
static bool Free(SRWLOCK& l) { bool r = false; std::thread([&] { if ((r = TryAcquireSRWLockExclusive(&l) != 0)) ReleaseSRWLockExclusive(&l); }).join(); return r; }
static bool Free(CRITICAL_SECTION& c) { bool r = false; std::thread([&] { if ((r = TryEnterCriticalSection(&c) != 0)) LeaveCriticalSection(&c); }).join(); return r; }

static void Objects() {
    SRWLOCK l = SRWLOCK_INIT;
    CHECK(!Guarded("here", [&] { const HoldSrw h(&l, HoldSrw::exclusive); g_sum += *g_nowhere; }) && Free(l));
    CHECK(!Guarded("further down", [&] { const HoldSrw h(&l, HoldSrw::exclusive); Fault(); }) && Free(l));
    CHECK(!Guarded("shared", [&] { const HoldSrw a(&l, HoldSrw::shared), b(&l, HoldSrw::try_shared); CHECK(static_cast<bool>(b)); Fault(); }) && Free(l));
    CHECK(Guarded("no fault", [&] {
        const HoldSrw h(&l, HoldSrw::exclusive);
        std::thread([&] { const HoldSrw b(&l, HoldSrw::try_shared); CHECK(!b); }).join();
    }) && Free(l));
    // Caught inside, and the outer one goes on: only what was taken inside is given back.
    const bool r = Guarded("outer", [&] { const HoldSrw h(&l, HoldSrw::exclusive); CHECK(!Guarded("inner", Fault)); CHECK(!Free(l)); });
    CHECK(r && Free(l));
}
static void Vehicle() {
    alignas(16) static u8 v[0x2A8 + sizeof(CRITICAL_SECTION)]{};
    auto& c = *reinterpret_cast<CRITICAL_SECTION*>(v + 0x2A8);
    InitializeCriticalSection(&c);
    CHECK(!Guarded("vehicle", [] { LockedVehicle(v, [] { Fault(); }); }) && Free(c));
}
// The game enters its lock and calls out; a fault out there never comes back to it.
static CRITICAL_SECTION g_facts;
static void InTheGame() {
    InitializeCriticalSection(&g_facts);
    const auto set = [](void (*listener)()) { EnterCriticalSection(&g_facts); listener(); LeaveCriticalSection(&g_facts); };
    CHECK(!Guarded("listener", [&] { set(Fault); }) && !Free(g_facts));      // this is what it is for
    LeaveCriticalSection(&g_facts);
    g_held_by_the_game = [] { return &g_facts; };
    CHECK(!Guarded("listener", [&] { set(Fault); }) && Free(g_facts));
    EnterCriticalSection(&g_facts);                                             // the game stands in it already: that one is not ours to leave
    CHECK(!Guarded("listener of a listener", [&] { EnterCriticalSection(&g_facts); set(Fault); }) && !Free(g_facts));
    CHECK(g_facts.RecursionCount == 1);
    LeaveCriticalSection(&g_facts);
    CHECK(Free(g_facts));
}

int main() {
    Objects();
    Vehicle();
    InTheGame();
    std::printf("ok %d\n", g_sum);
}
