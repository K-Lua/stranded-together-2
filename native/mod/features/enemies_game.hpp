// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The game's side of the enemies: where they are kept, and the few things done to them. Offsets: docs/re/enemies.md.
#include <cmath>

#include "../feature.hpp"
#include "../hook.hpp"
#include "../json.hpp"
#include "enemies_rules.hpp"

namespace st2::npc {

inline bind::Var<u8*> World{"enemies", "WorldPtr"};
inline bind::Var<u8*> Bandits{"enemies", "BanditManagerPtr"};
inline bind::Var<u8*> Mechs{"enemies", "GhostMechManagerPtr"};
inline bind::Var<u8*> Catchers{"enemies", "CatcherManagerPtr"};
inline bind::Var<u8> DamageRtti{"enemies", "DSNpcDamageComponent_rtti"};
inline bind::Var<u8> SneakRtti{"enemies", "DSSimpleSneakingNpcLowComponent_rtti"};
inline bind::Fn<void()> ReviveAll{"enemies", "Npc_ResetAndResurrectAllSneaking"};
inline bind::Var<u8> BanditRtti{"enemies", "DSBanditLowComponent_rtti"};
inline bind::Fn<u8*(void* service, const u64* cid)> GetInfo{"enemies", "GetContentInfo"};   // never looks at its first argument
inline bind::Fn<u8*(void* container, const void* rtti)> FindComponent{"enemies", "Entity_FindComponent"};
inline bind::Var<u8> MindRtti{"enemies", "DSAIIndividualComponent_rtti"};
inline bind::Var<u8> MindOff{"enemies", "MsgDSAISuspend_vtable"};
inline bind::Var<u8> MindOn{"enemies", "MsgDSAIActive_vtable"};
inline bind::Fn<void(void* mind)> MindClear{"enemies", "AIIndividual_ClearOff"};
inline bind::Fn<void(void* entity, void* msg, u8)> SendTo{"enemies", "Entity_SendMessage"};
inline bind::Fn<void(void* entity, const void* wt)> SetTransform{"enemies", "EntitySetWorldTransform"};
inline bind::Fn<void(void* entity)> Propagate{"enemies", "EntityPropagateTransform"};
inline bind::Fn<void(void* entity, const void* wt, u8 on_ground, u8)> Place{"enemies", "EntityPlace"};
inline bind::Fn<void(u8* body, const void* wt, const float* velocity, const float* spin)> SetBody{"vehicles", "PhysicsBody_SetTransform"};
inline bind::Fn<void(u8* vehicle, const void* wt, u32 flags, i16 area)> TeleportVehicle{"vehicles", "Vehicle_RequestTeleport"};
inline bind::Var<u8> OnFoot{"enemies", "DSNpcGroundMover_vtable"};
inline bind::Fn<void(void* mover)> QueueCollision{"enemies", "NpcMover_QueueCollision"};
inline bind::Fn<void*(void* result)> ResultInit{"enemies", "NpcDamageResult_ctor"};
inline bind::Fn<void(void* queue, const void* result)> QueueResult{"enemies", "NpcQueueDamageResult"};
inline bind::Fn<void(void* comp, const void* result)> OnDefeated{"enemies", "NpcOnDefeated"};
inline bind::Fn<void(const Guid* camp)> ForceAlert{"enemies", "CP_SetForceAlert"};
inline bind::Fn<void(const Guid* camp, u8)> ResetCamp{"enemies", "CP_Reset"};
inline bind::Fn<void(u64 cid, const u64* camp_cid)> ReviveCore{"enemies", "Npc_ResurrectCore"};
inline bind::Fn<void(u64 cid, const void* from, const void* to, u8 mode, u8, u8, const u64* camp_cid, u8)> ResetCore{"enemies", "Npc_ResetCore"};
inline bind::Fn<void(const Guid* territory)> StartArea{"enemies", "CatcherManager_ActivateByGuid"};

// The kinds that are shared. Whether one game leads an enemy and the others hold a driven copy, or every game thinks for itself and only
// damage and death are shared, is decided by what the entity has, not by this list.
inline constexpr u8 kTypes[] = {1, 5, 6, 29, 30, 33, 34, 35, 36, 37, 38, 43, 44, 49, 50, 51, 53};
inline const char* TypeName(u8 t) {
    switch (t) {
        case 1: return "bandit"; case 5: return "catcher"; case 6: return "gazer"; case 29: return "animal"; case 30: return "higgs"; case 33: return "mech_soldier";
        case 34: return "deng"; case 35: return "dron"; case 36: return "mech_dog"; case 37: return "mech_bike"; case 38: return "mech_octopus";
        case 43: return "hunter"; case 44: return "capsule_catcher"; case 49: return "neil"; case 50: return "support_hunter"; case 51: return "ewmine"; case 53: return "red_samurai";
        default: return "?";
    }
}
// Bosses there is only ever one of: the kind itself is the name. What they were spawned from may differ from game to game.
inline bool Unique(u8 t) { return t == 30 || t == 38 || t == 53; }

// Bosses, animals and helpers think with the same kind of brain as the sneaking ones: it can be switched off as well.
inline bool Boss(u8 t) { return t == 5 || Unique(t); }
inline bool Helper(u8 t) { return t == 50; }   // called by a player, fights for him
inline bool Led(u8 t) { return Boss(t) || Helper(t) || t == 29; }

inline u64 Flags(const u8* e) { return At<u64>(e, 0x98); }
inline bool Awake(const u8* e) { return (Flags(e) & (1ull << 28 | 1ull << 29 | 1ull << 31 | 1ull << 9)) == 1ull << 28; }
inline u64 Cid(const u8* e) { return At<u64>(e, 0x320); }
inline const double* Pos(const u8* e) { return &At<double>(e, 0xE8); }
inline const float* Forward(const u8* e) { return &At<float>(e, 0x10C); }
template <class T> T* Slot(void* obj, unsigned off) { return reinterpret_cast<T*>(At<void*>(At<void*>(obj, 0), off)); }

// The brain of a sneaking one. Not through its low component's own suspend: the game takes that back with its next update, and puts who is
// suspended to sleep, without any parts, dozens of times a second (seen live). The message alone is what that function ends in. Every
// behaviour that comes to its end switches the brain on again (MindClear, hooked).
inline u8* Mind(u8* e) { u8* c = FindComponent(e + 0xA0, MindRtti.at); return c ? At<u8*>(c, 0x50) : nullptr; }
inline u8& Off(u8* mind) { return At<u8>(mind, 0x4F40); }
inline bool WantsMind(void* low) { return Slot<bool(void*)>(low, 0x168)(low); }   // false: knocked out, or a scene has it
inline void Switch(u8* e, bool on) {
    struct { void* vtable; u64 rest; } msg{on ? MindOn.at : MindOff.at, 0};
    SendTo(e, &msg, 0);
}

// What moves one that goes on foot. It has a place of its own and goes on from there when the brain is off, and writes that over ours: while
// it is on, a copy is in two places by turns. nullptr: something else moves it. Off, it does nothing, and only its collision body is ours to move.
inline u8* Walker(const u8* e) { u8* m = At<u8*>(e, 0xC0); return m && At<void*>(m, 0) == OnFoot.at ? m : nullptr; }
inline u8& Walks(u8* mover) { return At<u8>(mover, 0x68); }

struct Table { u8** at = nullptr; int n = 0; };
inline Table LiveOf(u8 type) {   // the game's list of live entities of one content type, by slot, with holes
    u8* w = *World;
    if (!w || type >= At<i32>(w, 0x5570)) return {};
    u8* t = w + 0x20E0 + type * 0xE8ull;
    const int n = At<i32>(t, 0xD8);
    if (n <= 0 || n > 0x8000 || !At<u8**>(t, 0xE0)) return {};
    return {At<u8**>(t, 0xE0), n};
}
// The slot is asked first: the memory of a removed entity is never touched.
inline bool Lives(const u8* entity, u64 cid) {
    const Table t = LiveOf(static_cast<u8>(cid >> 56));
    const unsigned slot = static_cast<unsigned>(cid >> 41) & 0x7FFF;
    return slot < static_cast<unsigned>(t.n) && t.at[slot] == entity && Cid(entity) == cid;
}

// What it sits in. Being placed seems to throw it out of its seat, so who sits is left alone and the vehicle is moved: by the one who drives it.
inline u8* VehicleOf(const u8* e) { u8* p = At<u8*>(e, 0x80); return p && Cid(p) >> 56 == 14 ? p : nullptr; }
inline bool Drives(const u8* e, const u8* vehicle) { return At<u64>(vehicle, 0x4B0) == Cid(e); }
inline bool PlayerDrives(const u8* vehicle) { return At<u64>(vehicle, 0x4B0) >> 56 == 0; }
inline u8* BodyOf(const u8* vehicle) { u8* b = Awake(vehicle) && At<u8*>(vehicle, 0x340) ? At<u8*>(vehicle, 0x348) : nullptr; return b && At<u8*>(b, 0x58) ? b : nullptr; }

// Life, faint, sleep, restrain: enabled bit, what it was, what it is, its maximum.
struct Gauge { u32 on; u32 pad; float before, value, max; };
static_assert(sizeof(Gauge) == 0x14);
inline u8* Life(u8* comp) { return At<u8*>(comp, 0x168); }
inline Gauge& GaugeOf(u8* life, unsigned i) { return At<Gauge>(life, 0x28 + i * 0x28ull); }

// What an enemy is now. A bandit's low component says it, and keeps it over a load. For the others only an empty life gauge is sure: what an
// empty faint, sleep or restrain gauge means differs by kind, and the game's defeat function (hooked) tells those.
inline u8 DefeatOf(u8* comp, u8* bandit_low) {
    if (bandit_low) {
        const i32 s = At<i32>(bandit_low, 0x2D8);
        const u32 c = At<u32>(bandit_low, 0x2DC);
        if (s == 3 || s == 5) return kDead;
        if (c & 0x80000) return kRestrained;                   // first: who is tied up while knocked out keeps both marks
        if (c & 0x20000) return kFaint;
        if (c & 0x40000) return kSleep;
    }
    if (!comp) return kAlive;                                  // asleep: it has no parts
    const Gauge& g = GaugeOf(Life(comp), 0);
    return (g.on & 1) && g.max > 0 && g.value <= 0 ? kDead : kAlive;
}

// The plain numbers of a damage result; its weak pointers and the attacker mean nothing in another game.
#pragma pack(push, 1)
struct Hit {
    u8 a[0x38]{};    // +0x00: life, faint, stagger damage, part, place
    u8 b[0x38]{};    // +0x40: impulse, directions
    u8 c[4]{};       // +0x98
    u64 flags = 0;   // +0xA0
    u16 attack = 0;  // +0xA8
    float life() const { float v; std::memcpy(&v, a, 4); return v; }
    float faint() const { float v; std::memcpy(&v, a + 4, 4); return v; }
    void Amounts(float l, float f) { std::memcpy(a, &l, 4); std::memcpy(a + 4, &f, 4); }
};
#pragma pack(pop)
inline Hit Read(const u8* r) {
    Hit h;
    std::memcpy(h.a, r, sizeof h.a);
    std::memcpy(h.b, r + 0x40, sizeof h.b);
    std::memcpy(h.c, r + 0x98, sizeof h.c);
    h.flags = At<u64>(r, 0xA0);
    h.attack = At<u16>(r, 0xA8);
    return h;
}
inline Hit Blank(float life, float faint) {   // as the game's constructor leaves it
    alignas(32) u8 r[0x100]{};
    ResultInit(r);
    Hit h = Read(r);
    h.Amounts(life, faint);
    return h;
}
// Only what is known to be a number is judged: the amounts, the place and the three directions. The rest may be anything.
inline bool Sane(const Hit& h) {
    for (unsigned i = 0; i < 12; i += 4) { float v; std::memcpy(&v, h.a + i, 4); if (!std::isfinite(v)) return false; }
    for (unsigned i = 0; i < 24; i += 8) { double v; std::memcpy(&v, h.a + 0x20 + i, 8); if (!std::isfinite(v)) return false; }
    for (unsigned i = 0; i < 0x30; i += 4) { float v; std::memcpy(&v, h.b + i, 4); if (i % 16 != 12 && !std::isfinite(v)) return false; }
    return h.life() >= 0 && h.faint() >= 0;
}

inline thread_local bool t_applying = false;   // what the hooks see now is our own doing
struct Applying {
    bool was = t_applying;
    Applying() { t_applying = true; }
    ~Applying() { t_applying = was; }
};

// Gives a hit to an enemy: queued in its damage component, which works it off with its next update. Not through the component's own
// "queue this" (+0x80): that one converts the amounts by the attack's flags, which the shooter's game has done already.
// The attacker is nobody: player 0 would give the rewards, and the blame, to the player of this game. The component needs a life plugin.
inline void Give(u8* comp, const Hit& h) {
    alignas(32) u8 r[0x100]{};
    ResultInit(r);
    std::memcpy(r, h.a, sizeof h.a);
    std::memcpy(r + 0x40, h.b, sizeof h.b);
    std::memcpy(r + 0x98, h.c, sizeof h.c);
    At<u64>(r, 0xA0) = h.flags;
    At<u16>(r, 0xA8) = h.attack;
    At<u64>(r, 0xB0) = ~0ull;
    r[0xFA] = 1;   // counts
    r[0xFB] = 1;   // leaves no record of a player's deed
    Applying a;
    QueueResult(comp + 0x60, r);
}
// The local player's own blow, for tests: the damage call of the game's scripts, with the player as the attacker.
inline void Strike(u8* comp, float amount, bool faint) { Slot<void(void*, float, u8, u8, u8)>(comp, 0x98)(comp, amount, faint, 1, 0); }

inline u64 Mix(u64 x) {
    x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27; x *= 0x94D049BB133111EBull;
    return x ^ x >> 31;
}
// 55 bits: bit 55 marks the ids players make up.
inline u64 Name(u8 type, const Guid& g, u32 hash = 0) {
    const u64 h = Mix(Mix(Mix(g.a ^ 0x9E3779B97F4A7C15ull) ^ g.b) ^ (static_cast<u64>(type) << 32 | hash)) & (kMadeBit - 1);
    return h ? h : 1;
}

// A vehicle's name in all games, as in world_vehicles.cpp: its locator in the level, else its number. The number is only safe for what the
// level or the save brought. A game numbers what players build by itself, so such a one has a name but is never found by it.
inline bool Built(const u8* v) { return !At<Guid>(v, 0x720) && (At<i32>(v, 0x498) == 1 || At<i32>(v, 0x498) == 2); }
inline u64 VehicleName(const u8* v) {
    const Guid& g = At<Guid>(v, 0x720);
    return Name(14, g ? g : Guid{Cid(v), Built(v) ? 2u : 1u}, At<u32>(v, 0x490));
}
inline u8* VehicleBy(u64 name) {
    const Table t = LiveOf(14);
    for (int i = 0; i < t.n; ++i) if (u8* v = t.at[i]; v && Cid(v) >> 56 == 14 && !Built(v) && VehicleName(v) == name) return v;
    return nullptr;
}

// Camps: every record of both managers that is in use. f(info) returns true to stop.
template <class F> void EachCamp(F f) {
    for (u8* m : {*Bandits, *Mechs}) {
        if (!m) continue;
        const int n = At<i32>(m, 0x128);
        u8** v = At<u8**>(m, 0x130);
        for (int i = 0; v && i < n; ++i) if (v[i] && At<i64>(v[i], 8) != -1 && At<Guid>(v[i], 0xD0) && f(v[i])) return;
    }
}
inline u64 CampName(const u8* info) { return Name(2, At<Guid>(info, 0xD0)); }
inline u8* CampBody(const u8* info) { return At<u8*>(info, 0x100); }
inline i32& PhaseOf(u8* body) { return At<i32>(body, 0x110); }
inline double* SeenAt(u8* body) { return &At<double>(body, 0x1A8); }   // where the player was last known to be
inline constexpr i32 kAlert = 4;

// How sure one of a camp is that somebody is there: 0 calm .. 4 alarmed. In his low component, which the camp's list of members holds
// and where the game's own alarm writes it (0x141babda0).
struct Alert { i32 level; float sure, rises; };
inline Alert* AlertOf(u64 cid, u8* low) {
    const u8* info = GetInfo(nullptr, &cid);
    const u8* camp = info ? GetInfo(nullptr, &At<u64>(info, 0x120)) : nullptr;
    u8* body = camp && At<u64>(camp, 8) == At<u64>(info, 0x120) ? CampBody(camp) : nullptr;
    const int n = body ? At<i32>(body, 0xD0) : 0;
    u8** v = n > 0 && n < 256 ? At<u8**>(body, 0xD8) : nullptr;
    for (int i = 0; v && low && i < n; ++i) if (v[i] == low) return &At<Alert>(low, 0xF8);
    return nullptr;
}

// Areas of the BTs' bosses.
inline u8* ActiveArea() { return *Catchers ? At<u8*>(*Catchers, 0x20) : nullptr; }
template <class F> void EachArea(F f) {
    u8* m = *Catchers;
    if (!m) return;
    const int n = At<i32>(m, 0x10);
    u8** v = At<u8**>(m, 0x18);
    for (int i = 0; v && i < n; ++i) if (v[i] && f(v[i])) return;
}
inline const Guid& AreaGuid(const u8* a) { return At<Guid>(a, 0x10); }
inline const double* AreaPos(const u8* a) { return &At<double>(a, 0x20); }

} // namespace st2::npc
