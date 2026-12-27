// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The others' shots: muzzle flash, sound, tracer and hit marks. Research: docs/re/shots.md.
//
// Every bullet of the game passes one queue. What this player and the enemies this game thinks for put into it is told to the others, and
// there each bullet is made once more by the game's own function, for nobody: a neutral one is its shooter. Such a bullet marks what it hits
// and does nothing else: its damage is dropped, for the shooter's own game has hit the enemy already and says so (enemies.cpp), and the noise
// of its hit is kept from the enemies' ears. Without the hooks for that nothing is replayed.
#include <array>
#include <deque>

#include "../hook.hpp"
#include "enemies.hpp"
#include "players.hpp"
#include "players_bodies.hpp"
#include "rate.hpp"
#include "shots_rules.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using namespace shared_world;
using shots::Bullet;
using shots::Burst;

bind::Fn<u32(void* unused, u8* request)> Queue{"shots", "Bullet_Queue"};
bind::Fn<void(const double* from, const double* to, i64 target, float speed, float life, u16 attack, u8 line, bool only_target, bool ignore_material, bool homing,
              bool show_line, bool no_collision, u16 weapon, u16 ammo)> Create{"shots", "Bullet_Create"};
bind::Fn<void(u8* bullet, u8* hit, void* info, float a)> Damage{"shots", "Bullet_Damage"};
bind::Fn<void(const void* hit, u8* attacker, u16 weapon, u32 serial, u16 attack)> DamageBt{"shots", "Attack_InvalidOnBT"};
bind::Fn<void(u8* behaviour)> MuzzleEffects{"shots", "Weapon_MuzzleEffects"};
bind::Fn<void(u8* behaviour)> ShotSound{"shots", "Weapon_ShotSound"};     // only compared
bind::Fn<void(u8* bullet)> Impact{"shots", "Bullet_Impact"};
bind::Fn<u8*(void* unused, u16 id)> WeaponById{"shots", "Weapon_ById"};
bind::Fn<u8*(void* unused, u16 id)> AmmoById{"shots", "Ammo_ById"};
bind::Fn<i32(u8* entity, const u32* effect, u8 a)> PlayEffect{"shots", "Entity_PlayEffect"};
bind::Fn<u8*(void* sound, const double* at)> SoundAt{"shots", "Sound_At"};
bind::Fn<u64(u8* system, u8** sound)> SoundSubmit{"shots", "Sound_Submit"};
bind::Var<u8*> SoundSystem{"shots", "SoundSystemPtr"};
bind::Var<u8*> Bullets{"shots", "BulletSystemPtr"};
bind::Var<u8*> Weapons{"shots", "WeaponSystemPtr"};
bind::Var<u8> TWeapon{"shots", "RTTI_DSWeaponEntity"};
bind::Var<SRWLOCK> TreeLock{"shots", "g_EntityTreeLock"};

// ---- the detours, on any thread
struct Seen {                              // a bullet as the game was asked for it
    u64 cid = 0;                           // of the shooter, 0: the player
    Guid weapon;
    Burst b;
    Bullet u;
};
std::atomic<bool> g_on{false};
std::atomic<u8*> g_sam{nullptr};
std::mutex g_mutex;
std::vector<Seen> g_seen, g_flashes;       // bullets; shots, of which some send none
std::atomic<i64> g_other{0}, g_harmless{0}, g_quiet{0};
struct Patch { const Burst* b; u32 serial; bool made; };
thread_local Patch* t_patch = nullptr;     // a bullet of ours is being made on this thread
decltype(Queue)::Ptr o_queue = nullptr;
decltype(Damage)::Ptr o_damage = nullptr;
decltype(DamageBt)::Ptr o_damage_bt = nullptr;
decltype(MuzzleEffects)::Ptr o_muzzle = nullptr;
decltype(Impact)::Ptr o_impact = nullptr;

bool IsWeapon(u8* e) {
    void* t = reinterpret_cast<void* (*)(void*)>((*reinterpret_cast<void***>(e))[0])(e);
    for (int i = 0; t && i < 32; ++i) {
        if (t == TWeapon.at) return true;
        if (At<u8>(t, 4) != 4 || !At<u8>(t, 6)) return false;
        t = *At<void**>(t, 0x58);
    }
    return false;
}
bool Empty(const void* f) { return *static_cast<const u8*>(f) == 0xC3 || *static_cast<const u8*>(f) == 0xC2; }   // it only returns
// What the weapon plays at its muzzle for this shot: the game's own choice, which only reads. Launchers go through a list of theirs.
void Muzzle(u8* w, Burst& b) {
    u8* loaded = At<u8*>(w, 0x5B0);
    if (!loaded || !At<u8*>(loaded, 8)) return;
    b.silenced = At<u8>(w, 0x318) != 0;
    void** vt = At<void**>(w, 0);
    if (!Empty(vt[0x260 / 8])) reinterpret_cast<u32* (*)(u8*, u32*)>(vt[0x258 / 8])(w, &b.flash);
}
// Something that shoots and shows it. The same place is passed by who builds, waters, burns or shines, all the time while he does.
bool Shoots(u8* w) {
    void** vt = At<void**>(w, 0);
    return !Empty(vt[0x260 / 8]) && vt[0x168 / 8] == reinterpret_cast<void*>(ShotSound.ptr());
}
u32 OnQueue(void* unused, u8* r) {
    if (Patch* p = t_patch) {
        At<u8>(r, 5) = p->b->line2;
        At<u8>(r, 6) = p->b->impact;
        At<float>(r, 0xB0) = p->b->straight;
        At<float>(r, 0xB4) = p->b->drop[0];
        At<float>(r, 0xB8) = p->b->drop[1];
        At<u32>(r, 0x114) = p->serial;
        p->made = true;
        return o_queue(unused, r);
    }
    u8* who = g_on && At<u8*>(r, 8) ? At<u8*>(r, 8) - 0x20 : nullptr;
    if (!who) return o_queue(unused, r);
    const bool own = who == g_sam;
    if (At<i32>(r, 0) != 0) { g_other += own; return o_queue(unused, r); }        // water, gas, fire: not a bullet
    Seen s;
    s.cid = own ? 0 : At<u64>(who, 0x320);
    s.b.weapon = At<u16>(r, 0x70); s.b.ammo = At<u16>(r, 0x72); s.b.attack = At<u16>(r, 0x76);
    s.b.line = At<u8>(r, 4); s.b.line2 = At<u8>(r, 5); s.b.impact = At<u8>(r, 6);
    s.b.life = At<float>(r, 0xAC); s.b.straight = At<float>(r, 0xB0); s.b.drop[0] = At<float>(r, 0xB4); s.b.drop[1] = At<float>(r, 0xB8);
    std::memcpy(s.b.from, &At<double>(who, 0xE8), sizeof s.b.from);
    for (int i = 0; i < 3; ++i) { s.u.at[i] = static_cast<float>(At<double>(r, 0x78 + i * 8u) - s.b.from[i]); s.u.v[i] = At<float>(r, 0x90 + i * 4u); }
    std::copy(s.u.at, s.u.at + 3, s.b.muzzle);
    if (u8* w = At<u8*>(r, 0x28); w && IsWeapon(w - 0x20)) { s.weapon = At<Guid>(w - 0x20, 0x10); if (u8* does = At<u8*>(w - 0x20, 0x21C0)) Muzzle(does, s.b); }
    if (own || s.cid >> 56) {
        std::lock_guard l(g_mutex);
        if (g_seen.size() < 256) g_seen.push_back(s);
    }
    return o_queue(unused, r);
}
// The shooter is who holds it.
void OnMuzzle(u8* w) {
    o_muzzle(w);
    u8* weapon = g_on && Shoots(w) ? At<u8*>(w, 0x50) : nullptr;
    u8* who = weapon && At<u8*>(weapon, 0x338) ? At<u8*>(weapon, 0x338) - 0x20 : nullptr;
    if (!who) return;
    Seen s;
    s.cid = who == g_sam ? 0 : At<u64>(who, 0x320);
    if (who != g_sam && !(s.cid >> 56)) return;
    s.weapon = At<Guid>(weapon, 0x10);
    s.b.weapon = At<u16>(weapon, 0x2188);
    Muzzle(w, s.b);
    if (u8* loaded = At<u8*>(w, 0x5B0)) s.b.ammo = At<u16>(loaded, 0);
    std::memcpy(s.b.from, &At<double>(who, 0xE8), sizeof s.b.from);
    for (int i = 0; i < 3; ++i) s.b.muzzle[i] = static_cast<float>(At<double>(weapon, 0xE8 + i * 8u) - s.b.from[i]);
    std::lock_guard l(g_mutex);
    if (g_flashes.size() < 64) g_flashes.push_back(s);
}
void OnDamageBt(const void* hit, u8* attacker, u16 weapon, u32 serial, u16 attack) {
    if (shots::Ours(serial)) { ++g_harmless; return; }
    o_damage_bt(hit, attacker, weapon, serial, attack);
}
void OnDamage(u8* bullet, u8* hit, void* info, float a) {
    if (shots::Ours(At<u32>(bullet, 0x114))) { ++g_harmless; return; }
    o_damage(bullet, hit, info, a);
}
void OnImpact(u8* bullet) {
    if (shots::Ours(At<u32>(bullet, 0x114)) && At<u8>(bullet, 0x4A0)) { At<u8>(bullet, 0x4A0) = 0; ++g_quiet; }
    o_impact(bullet);
}

// The tracer's particle is used unasked: null while it is not loaded.
bool HasLine(u8 line) {
    if (line == 0x45) return true;             // the game's "none"
    u8* s = *Weapons;
    u8* p = s ? At<u8*>(s, 0x70) : nullptr;
    p = p ? At<u8*>(p, 0x28) : nullptr;
    return p && line < shots::kLines && At<u8*>(p, line * 0x38u + 8);
}
bool HasAttack(u16 id) {
    u8* s = *Weapons;
    for (i32 i = 0; s && i < At<i32>(s, 0x20); ++i) if (u8* a = At<u8**>(s, 0x28)[i]; a && At<u16>(a, 0x20) == id) return true;
    return false;
}

class Shots : public Feature {
public:
    Shots() : Feature("shots", 31) {}
    void Types() override {
        session::OnEvent(kEvShot, false, [this](PlayerId from, Reader& r) {
            const std::size_t n = r.left();
            const u8* p = r.Take(n);
            if (p) Heard(from, p, n);
        });
    }
    void Setup() override {
        on_ = g_set.on("shots.on", true);
        if (!on_) { state = FeatureState::off; return; }
        const bool sees = hook::Install(Queue, &OnQueue, &o_queue);
        plays_ = sees && hook::Install(Damage, &OnDamage, &o_damage) && hook::Install(DamageBt, &OnDamageBt, &o_damage_bt) && hook::Install(Impact, &OnImpact, &o_impact);
        if (!plays_) { state = FeatureState::failed; Note("a hook is missing: the others' shots are neither seen nor heard"); }
        else if (!hook::Install(MuzzleEffects, &OnMuzzle, &o_muzzle)) { state = FeatureState::degraded; Note("launchers make no flash and no sound at the others"); }
    }
    void SessionStart() override { due_.clear(); launches_.clear(); }

    void Before(float) override {
        const bool acting = Acting() || echo_;
        g_sam = g_world.in ? g_world.entity : nullptr;
        g_on = on_ && acting && g_world.in;
        if (!g_world.in || !acting || world_ != g_world.serial) { world_ = g_world.serial; due_.clear(); return; }
        if (!plays_) return;
        int room = shots::kMostBullets;
        const double now = Clock();
        for (auto i = due_.begin(); i != due_.end() && room > 0;) {
            const auto when = shots::Due(i->b.ms, now, Late(*i));
            if (when == shots::When::wait) { ++i; continue; }
            const Shot s = std::move(*i);                  // taken out first: should it go wrong, it does so once
            i = due_.erase(i);
            if (when == shots::When::now) Play(s, room); else ++counters["too_late"];
        }
        counters["dropped_damage"] = g_harmless;
        counters["dropped_noise"] = g_quiet;
        counters["other_kinds"] = g_other;
    }

    void After(float) override {
        std::vector<Seen> seen, flashes;
        { std::lock_guard l(g_mutex); seen.swap(g_seen); flashes.swap(g_flashes); }
        if (!g_on) return;
        // One packet for what one shooter fired with one weapon in this frame.
        std::map<std::tuple<u64, u16, u16>, std::pair<Burst, std::vector<Bullet>>> bursts;
        for (const Seen& s : seen) {
            auto& [b, v] = bursts[{s.cid, s.b.weapon, s.b.attack}];
            if (v.empty()) { b = s.b; if (!s.cid) b.piece = static_cast<u8>(players::PieceOf(s.weapon)); }
            v.push_back(s.u);
        }
        for (const Seen& f : flashes) {
            if (std::any_of(seen.begin(), seen.end(), [&](const Seen& s) { return s.weapon == f.weapon; })) continue;
            Burst& b = bursts[{f.cid, f.b.weapon, u16{0}}].first = f.b;
            if (!f.cid) b.piece = static_cast<u8>(players::PieceOf(f.weapon));
        }
        for (auto& [key, burst] : bursts) {
            auto& [b, v] = burst;
            if (const u64 cid = std::get<0>(key)) {
                b.enemy = enemies::Mine(cid);
                if (!b.enemy) { ++counters["not_ours"]; continue; }
            }
            if (v.empty() && (!(b.flash || SoundOf(b)) || !launches_[b.enemy].Take(Clock()))) continue;
            b.ms = Clock();
            b.area = g_world.area;
            Bytes data = shots::Write(b, v);
            counters["fired"] += static_cast<i64>(v.size());
            last_ = Show(b, v);
            if (echo_ && !b.enemy) Heard(players::kEcho, data.data(), data.size());
            if (!session::Up()) continue;
            std::vector<PlayerId> within;
            for (const PlayerId p : session::Players()) {
                PresenceWire w;
                if (p != session::Self() && Present(p) && PresenceOf(p, w) && w.area == b.area && Dist(w.pos, b.from) < shots::kEarshot) within.push_back(p);
            }
            if (within.size() > 1 && session::Guest()) within = {kEverybody};        // once to the host, who passes it on
            for (const PlayerId p : within) { session::Send(p, kEvShot, data); ++counters["sent"]; }
        }
    }

    // state | echo 0|1: the test body of `players echo` fires what this player fires
    std::string Command(const std::vector<std::string>& a) override {
        const std::string c = a.empty() ? "state" : a[0];
        if (c == "echo" && a.size() == 2) { echo_ = a[1] != "0"; return Ok(); }
        if (c != "state") return Fail("state | echo 0|1");
        if (!g_world.in) return Fail("no world");
        u8* s = *Weapons;
        return Ok(Json().Bool("plays", plays_).Int("waiting", static_cast<i64>(due_.size())).Bool("neutral", s && At<u8*>(s, 0x100)).Raw("last", last_.empty() ? "null" : last_)
            .Raw("played", played_.empty() ? "null" : played_).Fields());
    }

private:
    struct Shot { PlayerId from; Burst b; std::vector<Bullet> bullets; };
    static double Clock() { return session::Up() ? session::Ms() : static_cast<double>(NowMs()); }
    static std::string Show(const Burst& b, const std::vector<Bullet>& v) {
        return Json().Raw("enemy", Hex(b.enemy)).Int("weapon", b.weapon).Int("ammo", b.ammo).Int("attack", b.attack).Int("bullets", static_cast<i64>(v.size()))
            .Num("speed", v.empty() ? 0 : std::hypot(v[0].v[0], v[0].v[1], v[0].v[2]), 0).Raw("muzzle", Fmt("[%.2f,%.2f,%.2f]", b.muzzle[0], b.muzzle[1], b.muzzle[2])).Num("life", b.life, 2)
            .Num("straight", b.straight, 1).Num("drop", b.drop[0], 2).Int("piece", b.piece).Int("line", b.line).Int("line2", b.line2).Int("impact", b.impact).Bool("silenced", b.silenced)
            .Str("flash", Fmt("%08x", b.flash)).Object();
    }
    void Heard(PlayerId from, const u8* p, std::size_t n) {
        Shot s;
        s.from = from;
        if (!shots::Read(p, n, s.b, s.bullets)) { ++counters["bad"]; return; }
        ++counters["heard"];
        if (std::count_if(due_.begin(), due_.end(), [&](const Shot& x) { return x.from == from; }) < 64) due_.push_back(std::move(s)); else ++counters["too_many"];
    }
    static const players::Drawn* BodyOf(PlayerId id) {
        for (const players::Drawn& d : players::Bodies()) if (d.id == id) return &d;
        return nullptr;
    }
    static double Late(const Shot& s) {
        if (s.b.enemy) return enemies::kLate;
        const players::Drawn* d = BodyOf(s.from);
        return d ? d->late : 100;
    }
    static u8* WeaponUnder(u8* e, u16 id, int deep) {
        int n = 0;
        for (u8* c = At<u8*>(e, 0x88); c && n < 64; c = At<u8*>(c, 0x90), ++n) {
            if (IsWeapon(c)) { if (At<u16>(c, 0x2188) == id) return c; }
            else if (u8* w = deep ? WeaponUnder(c, id, deep - 1) : nullptr) return w;
        }
        return nullptr;
    }
    // In his hands, or on the vehicle he sits in.
    static u8* WeaponOf(u8* enemy, u16 id) {
        Srw l(&*TreeLock, false);
        if (u8* w = WeaponUnder(enemy, id, 0)) return w;
        u8* car = At<u8*>(enemy, 0x80);
        return car && At<u64>(car, 0x320) >> 56 == 14 ? WeaponUnder(car, id, 1) : nullptr;
    }

    void Play(const Shot& s, int& room) {
        const Burst& b = s.b;
        u8* system = *Weapons;
        if (b.area != g_world.area || !system || !At<u8*>(system, 0x100)) { ++counters["not_here"]; return; }
        const players::Drawn* body = b.enemy ? nullptr : BodyOf(s.from);
        u8* enemy = b.enemy ? enemies::Copy(b.enemy) : nullptr;
        double from[3];                                    // where the shooter is seen here
        std::copy(b.from, b.from + 3, from);
        if (body) std::copy(body->pos, body->pos + 3, from);
        if (enemy) std::memcpy(from, &At<double>(enemy, 0xE8), sizeof from);
        const double away = Dist(from, g_world.pos);
        if (away > shots::kEarshot) return;
        u8* weapon = b.weapon ? WeaponById(nullptr, b.weapon) : nullptr;
        if (!s.bullets.empty() && (!HasAttack(b.attack) || !HasLine(b.line) || !HasLine(b.line2))) { ++counters["unknown"]; return; }

        double muzzle[3];
        for (int i = 0; i < 3; ++i) muzzle[i] = from[i] + b.muzzle[i];
        const char* flash = !weapon || !b.flash ? "no_flash" : "flash_no_weapon";
        if (u8* held = !weapon || !b.flash ? nullptr : body ? players::Worn(s.from, b.piece) : enemy ? WeaponOf(enemy, b.weapon) : nullptr) {
            u8* parts = At<u8*>(held, 0xD8);               // made a moment ago, it has no list of effects yet, and the game does not ask
            flash = parts && At<u8*>(parts, 0xB0) && PlayEffect(held, &b.flash, 0) == 1 ? "flashes" : "flash_refused";
        }
        ++counters[flash];
        if (void* sound = SoundOf(b)) Sound(sound, muzzle);

        u8* air = *Bullets;                                // while the game stands still, nobody empties the list of what waits
        if (!air || At<i32>(air, 0xC) > 12 || At<i32>(air, 0x271420) > 300) { ++counters["full"]; return; }
        const std::size_t n = s.bullets.empty() ? 0 : away > shots::kFarPellets ? 1 : s.bullets.size();
        for (std::size_t i = 0; i < n; ++i, --room) {
            const Bullet& u = s.bullets[i];
            double at[3], to[3];
            for (int k = 0; k < 3; ++k) { at[k] = from[k] + u.at[k]; to[k] = at[k] + u.v[k]; }
            Patch p{&b, shots::kMark | (++serial_ & 0xFFFF), false};
            const struct Set { explicit Set(Patch* x) { t_patch = x; } ~Set() { t_patch = nullptr; } } set(&p);
            Create(at, to, -1, std::hypot(u.v[0], u.v[1], u.v[2]), b.life, b.attack, b.line, false, false, false, true, false, 0, 0);
            ++counters[p.made ? "played" : "refused"];
        }
        played_ = Json().Int("from", s.from).Num("away", away, 1).Bool("body", body != nullptr).Bool("flash", flash).Raw("shot", Show(b, s.bullets)).Object();
    }
    static void* SoundOf(const Burst& b) {
        u8* ammo = b.ammo ? AmmoById(nullptr, b.ammo) : nullptr;
        return ammo ? At<void*>(ammo, b.silenced ? 0x300 : 0x2F8) : nullptr;
    }
    static void Sound(void* sound, const double* at) {
        u8* s = SoundAt(sound, at);
        if (!s) return;
        reinterpret_cast<void (*)(u8*)>(At<void*>(At<void*>(s, 0), 0x90))(s);
        SoundSubmit(*SoundSystem, &s);
    }

    bool on_ = true, plays_ = false, echo_ = false;
    u32 world_ = 0, serial_ = 0;
    std::deque<Shot> due_;
    std::map<u64, Rate> launches_;          // shots without a bullet, by the shooter
    std::string last_, played_;
} g_shots;
}  // namespace
} // namespace st2
