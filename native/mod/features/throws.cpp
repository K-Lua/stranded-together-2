// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The others' grenades and rockets. Research: docs/re/throws.md.
//
// Everything that is thrown or launched as an object is made by one function of the game. What this player and the enemies this game thinks for
// launch is told to the others; there the same function makes it once more, with that player's body or that enemy's copy as its thrower. It
// flies, smokes and bangs by itself. As two games let it bounce a little differently, the thrower also tells where it ended, and there the copy
// is made to end too.
//
// A copy does no harm: the thrower's own game hits the enemies, and enemies.cpp passes that on. Its blast is left out, its clouds do nothing to
// what is in them, and what damage is left is dropped. Only an enemy's copy may hurt, and only the own Sam: so everybody is hurt once, by his
// own game. If one of the hooks for that is missing, nothing is replayed.
#include <array>
#include <deque>

#include "../hook.hpp"
#include "../transfer.hpp"
#include "enemies.hpp"
#include "players.hpp"
#include "players_bodies.hpp"
#include "prop_rules.hpp"
#include "props.hpp"
#include "throw_rules.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using namespace shared_world;
using throws::Course;
using throws::End;
using throws::Launch;
using throws::Shared;

bind::Fn<u8*(u8* params)> Create{"throws", "Throwable_Create"};
bind::Fn<u8*(u8* params)> CreateMissile{"throws", "Missile_Create"};
bind::Fn<u8*(u8* params)> InitParams{"throws", "ThrowableParams_ctor"};
bind::Fn<void(u8* params, u8* thrower, u16 weapon, u64 unused, u16 ammo)> FillParams{"throws", "ThrowableParams_FromIds"};
bind::Fn<u8*(void* unused, u16 id)> WeaponById{"throws", "Weapon_ById"};
bind::Fn<u8*(void* unused, u16 id)> AmmoById{"throws", "Ammo_ById"};
bind::Fn<u8*(void* unused, u16 id)> ProjectileById{"throws", "Projectile_ById"};
bind::Fn<u8*(u8* projectile)> ResourceOf{"throws", "Projectile_Resource"};
bind::Fn<void(u8* throwable)> Explode{"throws", "Throwable_Explode"};
bind::Fn<void(u8* manager, u8* throwable)> Place{"throws", "Placed_Add"};
bind::Fn<void(u8* throwable)> Reset{"throws", "Throwable_Reset"};
bind::Fn<void(u8* behaviour)> AreaAttack{"throws", "Explosive_AreaAttack"};
bind::Fn<i32(u8* context, u8* params)> RangeArea{"throws", "RangeArea_Add"};
bind::Fn<i32(u8* context, u8* params)> SmokeArea{"throws", "SmokeArea_Add"};
bind::Fn<u8*(void* a)> AreaAttacker{"throws", "Area_MakeAttacker"};
bind::Fn<void(u8* world, u8* victim, const u8* params)> Damage{"throws", "World_Damage"};
bind::Fn<u8*(void* unused, const Guid* id)> FindEntity{"throws", "FindEntityByGuid"};
bind::Fn<void(u8* e, const bodies::Transform* t)> SetTransform{"throws", "EntitySetWorldTransform"};
bind::Fn<void(u8* e)> Propagate{"throws", "EntityPropagateTransform"};
bind::Var<u8*> GameWorld{"throws", "WorldPtr"};
bind::Var<u8> TMissileMover{"throws", "RTTI_DSMissileMover"};
bind::Var<u8> TThrowable{"throws", "RTTI_DSThrowableResource"};

// Of a throwable: +0x558 0 flying, 1 exploded, 2 taken away; +0x580 where.
constexpr unsigned kState = 0x558, kPlace = 0x580;
constexpr std::size_t kParams = 0x414;

// ---- the detours, on any thread
enum class Kind : u8 { none, player, enemy };
struct Made { u8* e; Guid id; Kind kind; };                    // a copy, or the helper that its cloud attacks as
SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<Made> g_made;                                      // under g_lock
std::array<std::atomic<u8*>, 32> g_bodies{};                   // the other players', of this frame
std::atomic<u8*> g_sam{nullptr};
std::atomic<bool> g_on{false};
struct Seen { Guid id; u64 cid; bool own, game_thread; Launch l; };
struct Ended { Guid id; End e; };
std::mutex g_mutex;
std::vector<Seen> g_seen;
std::vector<Ended> g_ended;
std::atomic<i64> g_harmless{0}, g_blasts{0}, g_clouds{0}, g_children{0}, g_strays{0};
std::atomic<DWORD> g_thread{0};
std::atomic<u64> g_beat{0};                                    // of Before: if it was stopped, nobody keeps the pointers here true
thread_local Kind t_making = Kind::none, t_bang = Kind::none;  // a copy is being made, one goes off, on this thread
decltype(Create)::Ptr o_create = nullptr;
decltype(Explode)::Ptr o_explode = nullptr;
decltype(AreaAttack)::Ptr o_attack = nullptr;
decltype(RangeArea)::Ptr o_range = nullptr;
decltype(SmokeArea)::Ptr o_smoke = nullptr;
decltype(AreaAttacker)::Ptr o_attacker = nullptr;
decltype(Damage)::Ptr o_damage = nullptr;
decltype(Place)::Ptr o_place = nullptr;

bool IsA(u8* object, const bind::Var<u8>& type) {
    void* t = object ? reinterpret_cast<void* (*)(void*)>((*reinterpret_cast<void***>(object))[0])(object) : nullptr;
    for (int i = 0; t && i < 32; ++i) {
        if (t == type.at) return true;
        if (At<u8>(t, 4) != 4 || !At<u8>(t, 6)) return false;
        t = *At<void**>(t, 0x58);
    }
    return false;
}
template <class T> struct Now {
    Now(T& what, T v) : what_(what), was_(what) { what = v; }
    ~Now() { what_ = was_; }
    Now(const Now&) = delete;
private:
    T& what_;
    T was_;
};
Kind KindOf(const u8* e) {
    if (!e) return Kind::none;
    Srw l(&g_lock, false);
    for (const Made& m : g_made) if (m.e == e && At<Guid>(e, 0x10) == m.id) return m.kind;
    return Kind::none;
}
void Remember(u8* e, Kind kind) {
    Srw l(&g_lock, true);
    g_made.push_back({e, At<Guid>(e, 0x10), kind});
}
bool Beating() { return NowMs() - g_beat < 3000; }
bool IsBody(const u8* e) { return e && Beating() && std::any_of(g_bodies.begin(), g_bodies.end(), [e](const std::atomic<u8*>& b) { return b == e; }); }

u8* OnCreate(u8* p) {
    if (t_making != Kind::none) {
        u8* e = o_create(p);
        if (e) Remember(e, t_making);
        return e;
    }
    u8* who = At<u8*>(p, 0x20);
    if (!who) return nullptr;                                  // a rocket splits whose thrower is gone: the game would read through him
    if (!g_on || !Beating()) return o_create(p);
    const u64 cid = At<u64>(who, 0x320);
    // What a copy scatters: its own game tells of each. Who splits something takes a null, but who throws a rod does not, and he may come on any thread.
    const u8* what = At<u8*>(p, 0x18);
    const bool main = GetCurrentThreadId() == g_thread && !(what && throws::Rod(At<u16>(what, 0x20)));
    if (IsBody(who) || (main && who != g_sam && enemies::Theirs(who))) { ++g_children; return nullptr; }
    if (!main && enemies::Theirs(who)) {
        u8* e = o_create(p);
        if (e) Remember(e, Kind::player);                      // hurts nobody
        ++g_strays;
        return e;
    }
    Seen s{{}, cid, who == g_sam, GetCurrentThreadId() == g_thread, {}};
    Launch& l = s.l;
    const auto id = [p](unsigned at) { const u8* x = At<u8*>(p, at); return x ? At<u16>(x, 0x20) : u16{0}; };
    l.weapon = id(0); l.ammo = id(0x10); l.projectile = id(0x18);
    std::memcpy(l.from, &At<double>(who, 0xE8), sizeof l.from);
    for (int i = 0; i < 3; ++i) l.at[i] = static_cast<float>(At<double>(p, 0x30 + i * 8u) - l.from[i]);
    std::memcpy(l.rot, &At<float>(p, 0x48), sizeof l.rot);
    std::memcpy(l.v, &At<float>(p, 0x70), sizeof l.v);
    std::memcpy(l.factors, &At<float>(p, 0x84), sizeof l.factors);
    l.level = static_cast<u8>(At<u32>(p, 0x90));
    l.a = At<float>(p, 0x94); l.b = At<float>(p, 0x98); l.c = At<float>(p, 0xA0);
    u8* e = o_create(p);
    if (e) {
        s.id = At<Guid>(e, 0x10);
        std::lock_guard lock(g_mutex);
        if (g_seen.size() < 64) g_seen.push_back(s);
    }
    return e;
}
void OnExplode(u8* e) {
    const Kind kind = KindOf(e);
    Ended d{At<Guid>(e, 0x10), {}};
    {
        const Now bang(t_bang, kind);
        o_explode(e);
    }
    if (kind != Kind::none || !g_on || At<u32>(e, kState) != 1) return;
    d.e.bang = 1;
    std::memcpy(d.e.pos, &At<double>(e, kPlace), sizeof d.e.pos);
    std::memcpy(d.e.rot, &At<float>(e, 0x100), sizeof d.e.rot);
    std::lock_guard l(g_mutex);
    if (g_ended.size() < 256) g_ended.push_back(d);
}
// The list of what lies and waits for this player's signal. Were a copy in it, it would push out one of his own, and his signal would set it off.
void OnPlace(u8* manager, u8* e) { if (t_making == Kind::none) o_place(manager, e); }
// Also called later, from the update, so it does not go by t_bang.
void OnAreaAttack(u8* behaviour) {
    if (KindOf(At<u8*>(behaviour, 0x50)) == Kind::player) { At<u8>(behaviour, 0xD0) = 1; ++g_blasts; return; }
    o_attack(behaviour);
}
// +0x4e: the cloud does something to what is in it.
i32 OnRangeArea(u8* c, u8* p) {
    if (t_bang == Kind::player) { At<u8>(p, 0x4E) = 0; ++g_clouds; }
    return o_range(c, p);
}
i32 OnSmokeArea(u8* c, u8* p) {
    if (t_bang == Kind::player) { At<u8>(p, 0x4E) = 0; ++g_clouds; }
    return o_smoke(c, p);
}
u8* OnAreaAttacker(void* a) {
    u8* e = o_attacker(a);
    if (e && t_bang != Kind::none) Remember(e, t_bang);
    return e;
}
void OnDamage(u8* world, u8* victim, const u8* params) {
    const u8* p = params ? At<u8*>(params, 0x20) : nullptr;
    const u8* event = p ? At<u8*>(p, 0x18) : nullptr;
    if (event) {
        const u8* source = At<u8*>(event, 0x50) ? At<u8*>(event, 0x50) - 0x20 : nullptr;
        const u8* from = At<u8*>(event, 0x70);
        const u8* who = At<u8*>(event, 0x90) ? At<u8*>(event, 0x90) - 0x20 : from ? At<u8*>(from, 0x28) : nullptr;
        const Kind kind = KindOf(source);
        if (kind == Kind::player || IsBody(source) || IsBody(who) || (kind == Kind::enemy && victim != g_sam)) { ++g_harmless; return; }
    }
    o_damage(world, victim, params);
}

class Throws : public Feature {
public:
    Throws() : Feature("throws", 32) {}
    void Types() override {
        session::OnEvent(kEvThrow, false, [this](PlayerId from, Reader& r) {
            const std::size_t n = r.left();
            const u8* p = r.Take(n);
            if (p) Heard(from, p, n);
        });
        TypeInfo t;
        t.players_create = t.dies_with_owner = true;
        t.interval_ms = 200;
        session::Define(kPlaced, "placed grenades", t);
    }
    void Setup() override {
        on_ = g_set.on("throws.on", true);
        if (!on_) { state = FeatureState::off; return; }
        const bool sees = hook::Install(Explode, &OnExplode, &o_explode) && hook::Install(Create, &OnCreate, &o_create);
        plays_ = sees && hook::Install(AreaAttack, &OnAreaAttack, &o_attack) && hook::Install(RangeArea, &OnRangeArea, &o_range) &&
                 hook::Install(SmokeArea, &OnSmokeArea, &o_smoke) && hook::Install(AreaAttacker, &OnAreaAttacker, &o_attacker) && hook::Install(Damage, &OnDamage, &o_damage);
        if (!plays_) { state = FeatureState::failed; Note("a hook is missing: the others' grenades and rockets are not seen"); return; }
        if (!hook::Install(Place, &OnPlace, &o_place)) { state = FeatureState::degraded; Note("the others' grenades that wait for a signal are not seen"); }
    }
    void Before(float) override {
        g_beat = NowMs();
        g_thread = GetCurrentThreadId();
        const bool acting = (Acting() || echo_) && g_world.in;
        g_sam = g_world.in ? g_world.entity : nullptr;
        for (auto& b : g_bodies) b = nullptr;
        if (g_world.in) { std::size_t n = 0; for (const players::Drawn& d : players::Bodies()) if (n < g_bodies.size()) g_bodies[n++] = d.entity; }
        g_on = on_ && plays_ && g_world.in;                // alone too: who comes later is to see what lies there
        // Only another world is a reason to forget. In a moment of darkness and while the line is down everything flies on and lies on.
        if (const u64 w = transfer::World(); w && w != of_world_) { if (of_world_) Forget(); of_world_ = w; }
        // What is gone goes off the list of the harmless ones. What still flies or smokes stays on it, also when the session ends.
        if (g_world.in) {
            Srw l(&g_lock, true);
            std::erase_if(g_made, [](const Made& m) { return FindEntity(nullptr, &m.id) != m.e; });
        }
        if (!session::Up() && !echo_) due_.clear();
        if (!plays_ || !g_world.in) return;
        const double now = Clock();
        Tidy(now);
        if (!acting) return;
        int room = 4;
        for (auto i = due_.begin(); i != due_.end();) {
            const double since = now - i->ms - Late(*i);
            const bool first = std::none_of(due_.begin(), i, [&](const Due& d) { return d.from == i->from && d.seq == i->seq; });
            if (since < 0 && since > -throws::kEarly) { ++i; continue; }
            if (!first || (!i->end && room == 0)) { ++i; continue; }
            const Due d = *i;                              // taken out first: should it go wrong, it does so once
            i = due_.erase(i);
            if (d.end) Finish(d);
            else if (since > throws::kStale || since < 0) ++counters["too_late"];
            else { --room; Play(d); }
        }
        Lie();
        counters["dropped_damage"] = g_harmless;
        counters["dropped_blasts"] = g_blasts;
        counters["emptied_clouds"] = g_clouds;
        counters["dropped_children"] = g_children;
        counters["strays"] = g_strays;
    }

    void After(float) override {
        std::vector<Seen> seen;
        std::vector<Ended> ended;
        { std::lock_guard l(g_mutex); seen.swap(g_seen); ended.swap(g_ended); }
        if (!g_on) return;
        const double now = Clock();
        const bool acting = Acting() || echo_;
        for (Seen& s : seen) {
            Launch& l = s.l;
            if (!s.own && !acting) continue;
            last_ = Show(l);
            if (s.own && props::Flies(l.projectile)) { props::Thrown(s.id); continue; }
            if (!s.own && !(l.enemy = enemies::Mine(s.cid)) && !(l.enemy = enemies::Lately(s.cid))) { ++counters["not_ours"]; other_ = Json().Raw("cid", Hex(s.cid)).Str("known", enemies::Why(s.cid)).Bool("game_thread", s.game_thread).Raw("launch", last_).Object(); continue; }
            l.ms = now;
            l.area = g_world.area;
            l.seq = ++seq_;
            if (!Sane(l)) { ++counters["not_shared"]; other_ = Json().Str("known", "not shared").Raw("launch", last_).Object(); continue; }
            if (sent_.size() >= 64 || !rate_.Take(now)) { ++counters["too_many"]; continue; }
            sent_.push_back({s.id, l.seq, !l.enemy, throws::Steers(l.projectile), !l.enemy && Waits(l), l, {}, false});
            Tell(throws::Write(l), !l.enemy);
            ++counters["launched"];
        }
        for (const Ended& e : ended) {
            const auto i = std::find_if(sent_.begin(), sent_.end(), [&](const Sent& s) { return s.id == e.id; });
            if (i != sent_.end()) { Ends(*i, e.e, now); sent_.erase(i); }
        }
        std::erase_if(sent_, [&](const Sent& s) {
            u8* e = FindEntity(nullptr, &s.id);
            if (e && At<u32>(e, kState) == 0) return false;
            Ends(s, End{}, now);
            return true;
        });
        for (Sent& s : sent_) {
            if (!s.waits) continue;
            const u8* e = FindEntity(nullptr, &s.id);
            if (e && s.rest.Step(static_cast<double>(NowMs()), &At<double>(e, 0xE8))) { s.rest.Into(s.l); s.told = false; ++counters["rests"]; }
            if (!s.l.rests || !Acting()) continue;
            const ObjKey key = PlacedKey(s.seq);
            const bool there = session::Mine(key);         // it goes when the line was down for long
            if (s.told && there) continue;
            if (!there) session::Create(key);
            s.l.area = g_world.area;
            s.told = session::Set(key, 0, throws::Write(s.l));
        }
        if (now - told_ < 100 && now >= told_) return;
        told_ = now;
        for (const bool own : {true, false}) {
            std::vector<Course> v;
            for (const Sent& s : sent_) if (s.steers && s.own == own && v.size() < throws::kMostCourses) if (u8* e = FindEntity(nullptr, &s.id)) {
                Course c;
                c.seq = s.seq;
                c.ms = now;
                std::memcpy(c.pos, &At<double>(e, 0xE8), sizeof c.pos);
                if (u8* mover = At<u8*>(e, 0xC0)) {
                    alignas(16) float speed[4]{};
                    reinterpret_cast<float* (*)(u8*, float*)>(At<void**>(mover, 0)[0xD0 / 8])(mover, speed);
                    std::copy(speed, speed + 3, c.v);
                }
                if (Sane(c)) v.push_back(c);
            }
            if (!v.empty()) Tell(throws::Write(v), own);
        }
    }

    // state | echo 0|1: the test body of `players echo` throws what this player throws | make <weapon> <ammo> [<m/s>]: it throws that | own ...: this player does | bang: the signal for his that lie and wait
    std::string Command(const std::vector<std::string>& a) override {
        const std::string c = a.empty() ? "state" : a[0];
        if (c == "echo" && a.size() == 2) { echo_ = a[1] != "0"; return Ok(); }
        if (!g_world.in) return Fail("no world");
        if (c == "bang") {
            i64 n = 0;
            for (const Sent& s : std::vector<Sent>(sent_)) if (u8* e = s.waits ? FindEntity(nullptr, &s.id) : nullptr) { Explode(e); ++n; }
            return Ok(Json().Int("banged", n).Fields());
        }
        if ((c == "make" || c == "own") && a.size() >= 3) {
            Launch l;
            l.weapon = static_cast<u16>(std::atoi(a[1].c_str()));
            l.ammo = static_cast<u16>(std::atoi(a[2].c_str()));
            u8* ammo = AmmoById(nullptr, l.ammo);
            if (!ammo) return Fail("no such ammo");
            l.projectile = At<u16>(ammo, 0x22);
            l.seq = ++seq_;
            l.ms = Clock();
            l.area = g_world.area;
            std::memcpy(l.from, g_world.pos, sizeof l.from);
            const float* m = &At<float>(g_world.entity, 0x100);
            std::memcpy(l.rot, m, sizeof l.rot);
            const float v = a.size() > 3 ? static_cast<float>(std::atof(a[3].c_str())) : 12.f;
            for (int i = 0; i < 3; ++i) { l.at[i] = m[3 + i] + (i == 2 ? 1.6f : 0.f); l.v[i] = m[3 + i] * v + (i == 2 ? 3.f : 0.f); }
            if (c == "own") {
                const u8* what = ProjectileById(nullptr, l.projectile) ? ResourceOf(ProjectileById(nullptr, l.projectile)) : nullptr;
                alignas(16) u8 p[kParams + 12];
                if ((!Shared(l.projectile) && !props::Flies(l.projectile)) || !WeaponById(nullptr, l.weapon) || !IsA(const_cast<u8*>(what), TThrowable) || !Describe(p, l, g_world.entity)) return Fail("not here");
                return CreateMissile(p) ? Ok(Json().Raw("launch", Show(l)).Fields()) : Fail("not made");
            }
            const Bytes b = throws::Write(l);
            Heard(players::kEcho, b.data(), b.size());
            return Ok(Json().Raw("launch", Show(l)).Fields());
        }
        if (c != "state") return Fail("state | echo 0|1 | make <weapon> <ammo> [<m/s>] | own <weapon> <ammo> [<m/s>] | bang");
        Json j;
        j.Bool("plays", plays_).Int("placed", std::count_if(sent_.begin(), sent_.end(), [](const Sent& s) { return s.l.rests != 0; })).Int("placed_known", static_cast<i64>(session::Count(kPlaced)))
            .Int("lying", std::count_if(copies_.begin(), copies_.end(), [](const Copy& k) { return k.waits; })).Int("waiting", static_cast<i64>(due_.size())).Int("sent", static_cast<i64>(sent_.size())).Int("copies", static_cast<i64>(copies_.size()));
        { Srw l(&g_lock, false); j.Int("made", static_cast<i64>(g_made.size())); }
        return Ok(j.Raw("last", last_.empty() ? "null" : last_).Raw("played", played_.empty() ? "null" : played_).Raw("ended", ended_.empty() ? "null" : ended_).Raw("not_ours", other_.empty() ? "null" : other_).Fields());
    }

private:
    struct Due { PlayerId from; bool end; u16 seq; double ms; Launch l; End e; std::deque<Course> course; };
    struct Sent { Guid id; u16 seq; bool own, steers, waits; Launch l; throws::Resting rest; bool told; };
    struct Copy { PlayerId from; u16 seq; Guid id; u64 made; bool enemy, waits; std::deque<Course> course; u64 missing; };      // missing: since when it is not among what lies there

    static ObjKey PlacedKey(u16 seq) { return MakeKey(kPlaced, MadeId(session::Self(), seq)); }
    // It lies there until its thrower gives the signal.
    static bool Waits(const Launch& l) {
        u8* weapon = WeaponById(nullptr, l.weapon);
        u8* sets = weapon ? At<u8*>(weapon, 0x48) : nullptr;
        u8* set = sets ? At<u8*>(sets, 0) : nullptr;
        u8* ammo = AmmoById(nullptr, l.ammo);
        return set && ammo && (At<u8>(set, 0x3B) || At<u8>(ammo, 0x162));
    }

    static double Clock() { return session::Up() ? session::Ms() : static_cast<double>(NowMs()); }
    static std::string Show(const Launch& l) {
        return Json().Raw("enemy", Hex(l.enemy)).Int("weapon", l.weapon).Int("ammo", l.ammo).Int("projectile", l.projectile).Int("level", l.level)
            .Raw("at", Fmt("[%.2f,%.2f,%.2f]", l.at[0], l.at[1], l.at[2])).Raw("v", Fmt("[%.1f,%.1f,%.1f]", l.v[0], l.v[1], l.v[2]))
            .Raw("factors", Fmt("[%.2f,%.2f,%.2f]", l.factors[0], l.factors[1], l.factors[2])).Raw("abc", Fmt("[%.2f,%.2f,%.2f]", l.a, l.b, l.c)).Object();
    }
    void Forget() {
        due_.clear();
        for (const Sent& s : sent_) if (s.waits && session::Up()) session::Remove(PlacedKey(s.seq));
        done_.clear();
        sent_.clear();
        copies_.clear();
        rates_.clear();
    }
    void Tell(const Bytes& b, bool own) {
        if (echo_ && own) Heard(players::kEcho, b.data(), b.size());
        if (Acting()) session::Send(kEverybody, kEvThrow, b);
    }
    void Ends(const Sent& s, End e, double now) {
        e.ms = now;
        e.seq = s.seq;
        Tell(throws::Write(e), s.own);
        if (s.waits && session::Up()) session::Remove(PlacedKey(s.seq));
        ++counters[e.bang ? "banged" : "gone"];
    }
    void Heard(PlayerId from, const u8* p, std::size_t n) {
        Due d{from, false, 0, 0, {}, {}, {}};
        if (throws::Read(p, n, d.l)) { d.seq = d.l.seq; d.ms = d.l.ms; if (!rates_[from].Take(Clock())) { ++counters["too_many"]; return; } }
        else if (throws::Read(p, n, d.e)) { d.end = true; d.seq = d.e.seq; d.ms = d.e.ms; }
        else if (std::vector<Course> v; throws::Read(p, n, v)) {
            for (const Course& c : v) {
                const auto add = [&](auto& list) { for (auto& k : list) if (k.from == from && k.seq == c.seq && k.course.size() < 32) { k.course.push_back(c); return true; } return false; };
                if (!add(copies_)) add(due_);                      // its launch is still held back
            }
            return;
        }
        else { ++counters["bad"]; return; }
        ++counters["heard"];
        if (std::count_if(due_.begin(), due_.end(), [&](const Due& x) { return x.from == from; }) >= static_cast<std::ptrdiff_t>(throws::kMostWaiting)) { ++counters["too_many"]; return; }
        due_.push_back(d);
    }
    static const players::Drawn* BodyOf(PlayerId id) {
        for (const players::Drawn& d : players::Bodies()) if (d.id == id) return &d;
        return nullptr;
    }
    // The end comes as late as the launch did, whoever threw it.
    double Late(const Due& d) const {
        const auto c = std::find_if(copies_.begin(), copies_.end(), [&](const Copy& k) { return k.from == d.from && k.seq == d.seq; });
        if (d.end ? c != copies_.end() && c->enemy : d.l.enemy != 0) return enemies::kLate;
        const players::Drawn* b = BodyOf(d.from);
        return b ? b->late : 100;
    }

    // What came to its end, and what never will: its thrower left, or fell silent.
    void Tidy(double now) {
        const std::vector<PlayerId> here = session::Up() ? session::Players() : std::vector<PlayerId>{};
        std::vector<u8*> stop;
        std::erase_if(copies_, [&](const Copy& c) {
            u8* e = FindEntity(nullptr, &c.id);
            if (!e || At<u32>(e, kState) != 0) return true;
            if ((c.waits || NowMs() - c.made < 20000) && (c.from == players::kEcho || std::find(here.begin(), here.end(), c.from) != here.end())) return false;
            stop.push_back(e);
            return true;
        });
        for (Copy& c : copies_) {
            if (c.course.empty()) continue;
            const players::Drawn* b = BodyOf(c.from);
            const double then = now - (c.enemy ? enemies::kLate : b ? b->late : 100);
            while (c.course.size() > 1 && c.course[1].ms <= then) c.course.pop_front();
            u8* e = FindEntity(nullptr, &c.id);
            u8* mover = e ? At<u8*>(e, 0xC0) : nullptr;
            const double late = then - c.course[0].ms;
            if (late < 0 || late > 500 || !IsA(mover, TMissileMover)) continue;
            alignas(16) float v[4]{};
            throws::Steer(c.course[0], &At<double>(e, 0xE8), late, v);
            reinterpret_cast<void (*)(u8*, const float*)>(At<void**>(mover, 0)[0xC8 / 8])(mover, v);
            std::memcpy(&At<float>(mover, 0x480), v, sizeof v);
        }
        for (u8* e : stop) { Reset(e); ++counters["silent"]; }
    }
    const char* Refuse(const Due& d, u8*& thrower, bool& waits) const {
        const Launch& l = d.l;
        if (l.area != g_world.area) return "not_here";
        const double at[3] = {l.from[0] + l.at[0], l.from[1] + l.at[1], l.from[2] + l.at[2]};
        if (Dist(at, g_world.pos) > throws::kSight) return "far";
        if (l.enemy && !enemies::Of(l.enemy, d.from)) return "not_his";
        const players::Drawn* body = l.enemy ? nullptr : BodyOf(d.from);
        thrower = l.enemy ? enemies::Whoever(l.enemy) : body ? body->entity : nullptr;
        if (!thrower || (!l.rests && Dist(&At<double>(thrower, 0xE8), l.from) > 60)) return "no_thrower";
        const u8* ammo = AmmoById(nullptr, l.ammo);
        if (!WeaponById(nullptr, l.weapon) || !ammo || At<u16>(ammo, 0x22) != l.projectile) return "unknown";
        waits = Waits(l);
        if (waits && !o_place) return "placed";
        u8* projectile = ProjectileById(nullptr, l.projectile);
        u8* resource = projectile ? ResourceOf(projectile) : nullptr;
        if (!IsA(resource, TThrowable)) return "not_loaded";
        u8* world = *GameWorld;
        if (!world || std::abs(static_cast<i64>(At<u32>(world, 0x4AB0)) - static_cast<i64>(At<u32>(world, 0x4B68))) < 200) return "full";
        const auto count = [&](bool all) { return static_cast<unsigned>(std::count_if(copies_.begin(), copies_.end(), [&](const Copy& c) { return c.waits == waits && (all || c.from == d.from); })); };
        if (count(true) >= throws::kMostCopies || count(false) >= throws::kMostEach) return "full";
        return nullptr;
    }
    // What lies there and is not seen here: thrown before this player came, too far away for him, or while his screen was dark.
    void Lie() {
        const u64 now = NowMs();
        if (now < lie_) return;
        lie_ = now + 500;
        std::vector<std::pair<PlayerId, u16>> there;
        for (const auto& u : session::All(kPlaced)) {
            const PlayerId who = MadeBy(u.key);
            Launch l;
            if (who == session::Self() || u.data.empty() || !throws::Read(u.data[0].data(), u.data[0].size(), l) || l.enemy || !l.rests) continue;
            const std::pair<PlayerId, u16> known{who, l.seq};
            there.push_back(known);
            const auto same = [&](const auto& x) { return x.from == who && x.seq == l.seq; };
            if (std::find(done_.begin(), done_.end(), known) != done_.end() || std::any_of(due_.begin(), due_.end(), same)) continue;
            if (const auto c = std::find_if(copies_.begin(), copies_.end(), same); c != copies_.end()) {
                u8* e = FindEntity(nullptr, &c->id);
                if (!e || now - c->made < 3000 || Dist(&At<double>(e, 0xE8), l.from) < 0.5) continue;
                Reset(e);                                  // it came to rest elsewhere here
                copies_.erase(c);
                ++counters["laid_right"];
            }
            Due d{who, false, l.seq, l.ms, l, {}, {}};
            u8* thrower = nullptr;
            bool waits = false;
            if (!Refuse(d, thrower, waits) && waits) { Play(d); ++counters["laid_down"]; }
        }
        // Gone without a word of its end. That word may still be on its way.
        std::erase_if(copies_, [&](Copy& c) {
            if (!c.waits || c.from == players::kEcho || now - c.made < 5000 || std::find(there.begin(), there.end(), std::pair{c.from, c.seq}) != there.end()) { c.missing = 0; return false; }
            if (!c.missing) c.missing = now;
            if (now - c.missing < 1500) return false;
            if (u8* e = FindEntity(nullptr, &c.id)) Reset(e);
            ++counters["silent"];
            return true;
        });
    }
    static bool Describe(u8* p, const Launch& l, u8* thrower) {
        std::memset(p, 0, kParams);
        InitParams(p);
        std::memset(p + 0x130, 0xFF, 8);                   // no target: it is told its course
        At<u32>(p, 0x150) = ~0u;
        At<float>(p, 0x178) = 1;
        FillParams(p, thrower, l.weapon, 0, l.ammo);
        if (!At<u8*>(p, 0) || !At<u8*>(p, 0x10) || !At<u8*>(p, 0x18)) return false;
        bodies::Transform& t = At<bodies::Transform>(p, 0x30);
        for (int i = 0; i < 3; ++i) { t.pos[i] = l.from[i] + l.at[i]; At<float>(p, 0x70 + i * 4u) = l.v[i]; }
        std::memcpy(t.rot, l.rot, sizeof l.rot);
        std::memcpy(&At<float>(p, 0x84), l.factors, sizeof l.factors);
        At<u32>(p, 0x90) = l.level;
        At<float>(p, 0x94) = l.a; At<float>(p, 0x98) = l.b; At<float>(p, 0xA0) = l.c;
        At<u8>(p, 0xA4) = !l.enemy;                        // 0: the game marks it as one to run from
        At<u8>(p, 0xA8) = At<u8>(p, 0xA9) = 0;
        return true;
    }
    void Play(const Due& d) {
        const Launch& l = d.l;
        u8* thrower = nullptr;
        bool waits = false;
        if (const char* why = Refuse(d, thrower, waits)) { ++counters[why]; return; }
        alignas(16) u8 p[kParams + 12];
        if (!Describe(p, l, thrower)) { ++counters["unknown"]; return; }
        u8* e;
        {
            const Now making(t_making, l.enemy ? Kind::enemy : Kind::player);
            e = CreateMissile(p);
        }
        if (!e) { ++counters["full"]; return; }
        copies_.push_back({d.from, d.seq, At<Guid>(e, 0x10), NowMs(), l.enemy != 0, waits, d.course, 0});
        ++counters["played"];
        played_ = Json().Int("from", d.from).Num("away", Dist(&At<double>(p, 0x30), g_world.pos), 1).Raw("launch", Show(l)).Object();
    }
    void Finish(const Due& d) {
        done_.push_back({d.from, d.seq});                  // its state may go a moment later
        if (done_.size() > 64) done_.pop_front();
        const auto i = std::find_if(copies_.begin(), copies_.end(), [&](const Copy& c) { return c.from == d.from && c.seq == d.seq; });
        if (i == copies_.end()) { ++counters["ended_before"]; return; }
        u8* e = FindEntity(nullptr, &i->id);
        copies_.erase(i);
        if (!e || At<u32>(e, kState) != 0) { ++counters["ended_before"]; return; }
        ended_ = Json().Bool("bang", d.e.bang != 0).Num("off", Dist(&At<double>(e, 0xE8), d.e.pos), 2).Object();
        if (!d.e.bang) { Reset(e); ++counters["taken_away"]; return; }
        bodies::Transform t;                               // it goes off where it is
        std::memcpy(&t, &At<bodies::Transform>(e, 0xE8), sizeof t);
        std::memcpy(t.pos, d.e.pos, sizeof t.pos);
        std::memcpy(t.rot, d.e.rot, sizeof t.rot);
        SetTransform(e, &t);
        Propagate(e);
        Explode(e);
        ++counters["exploded"];
    }

    bool on_ = true, plays_ = false, echo_ = false;
    u64 of_world_ = 0, lie_ = 0;
    u16 seq_ = static_cast<u16>(GetTickCount64());         // not the same as before the game was started again: the others may still know those
    std::deque<std::pair<PlayerId, u16>> done_;
    double told_ = 0;
    Rate rate_;
    std::map<PlayerId, Rate> rates_;
    std::deque<Due> due_;
    std::vector<Sent> sent_;
    std::vector<Copy> copies_;
    std::string last_, played_, ended_, other_;
} g_throws;
}  // namespace
} // namespace st2
