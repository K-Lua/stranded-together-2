// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Enemies, their camps and the areas of the BTs' bosses. Research: docs/re/enemies.md.
//
// An enemy thinks about one player only: the one at its own machine. So one game simulates it, the owner's, and that is the player it
// has to do with: the nearest, the one who hit it, the one it is looking at. Everybody else holds a copy whose brain is off, moved along
// the owner's poses; hits on a copy go to the owner. Being handed over is how an enemy comes to notice and attack another player: from
// then on it is a real one in that player's game, and its bullets are real there.
//
// Kinds whose brain cannot be switched off (BTs, bosses) think in every game; their life is the lowest anybody made it, and their death
// is everybody's. A BT of the open world is drawn where its owner has it, or each game would show it somewhere else. The host decides
// who owns what, from what each player says is awake around them (kEnemyView).
#include <array>
#include <unordered_map>
#include <unordered_set>

#include "../transfer.hpp"
#include "../world.hpp"
#include "enemies.hpp"
#include "enemies_area.hpp"
#include "enemies_body.hpp"
#include "enemies_game.hpp"
#include "enemies_made.hpp"
#include "vehicle_lock.hpp"
#include "vehicle_rules.hpp"
#include "world_common.hpp"
#include "world_rules.hpp"

namespace st2 {
namespace {
using namespace npc;
bind::Fn<void(u8* weapon, void*, void*, void*)> WeaponFires{"shots", "Weapon_Fires"};

constexpr u8 kEnemyView = 33;             // made(player, 0): the enemies awake in that player's game
constexpr u64 kEveryCamp = 1;             // the camp object that stands for all of them
constexpr unsigned kViewFields = 8, kPerView = 112;
constexpr double kDelay = 250;            // a copy is shown this many ms behind its owner
constexpr double kSlide = 3;              // m/s, at least: a BT that is drawn to its owner's place floats there
constexpr double kSeen = 150;              // m: further away nobody sees how an enemy holds his arms
constexpr u64 kSettle = 1000;             // a body that just appeared is not finished
constexpr u64 kForgetBt = 15 * 60 * 1000; // BTs come back by themselves: an old death must not strike the next one
constexpr u64 kForgetIdle = 10 * 60 * 1000;
constexpr u64 kForgetBoss = 5000;         // one whose kind is its name: seen by nobody, the fight is over, and the next one is another
constexpr u64 kForgetMade = 10000;        // one made in the middle of play: when nobody has it any more, the game has taken it away
constexpr double kCopyFrom = 250;         // m: nearer than this to one that another game made, a player gets a copy
// Both are complete, and off until they have been seen with two real games (docs/live-enemies.md, "Switched off"). Host and guests must have the same.
constexpr bool kTurnsAtOnce = false;      // an enemy goes to whom he would turn to if he saw everybody, as alarmed as he is; else to who fights him or is clearly nearer
constexpr bool kShareMade = false;        // reinforcements, drones, mech dogs, support hunters: one for all; else each game has its own
constexpr u64 kLook = kTurnsAtOnce ? 250 : 500;   // ms between two views, and two decisions
constexpr u64 kHealAgain = 5 * 60 * 1000;
constexpr u64 kAreaAgain = 15000;         // a boss area that ended here while the others still fight in it
constexpr double kStrayed = 150;          // a boss this far from where its owner has it is not in the fight at all
constexpr u64 kHitWait = 1500;            // a hit may arrive before the news that its enemy is ours

enum Sub : u8 { kHit = 1, kDown, kPhase, kRevive, kReset, kArea, kAnew, kMadeHere, kMadeGone };
// What a player says of an enemy, above the 55 bits of its name. engaged: he hit it lately, or a BT is at him. sits: at the wheel of the vehicle the table has it in. plain: thinks in
// every game. Above them: how far, in steps of 12 m.
enum ViewBit : u16 { kSits = 1, kEngaged = 2, kNoticed = 4, kDownHere = 8, kPlain = 16 };
constexpr unsigned kFarShift = 5;
constexpr u64 ViewId(u64 e) { return e & (kMadeBit - 1); }
constexpr u16 ViewBits(u64 e) { return static_cast<u16>(e >> 55); }

#pragma pack(push, 1)
struct StaticWire { u8 type = 0, full = 0, led = 0; u64 camp = 0; Guid guid; u32 hash = 0; };
enum Seat : u8 { kOnFoot, kRides, kDrives };                            // rot of a driver is that of the vehicle, of a passenger how he sits in it
struct PoseWire { double ms = 0; i32 pos[3]{}; i16 rot[6]{}; u8 seat = kOnFoot; u64 ride = 0; i16 in[3]{}; };   // cm; right and forward, the third axis follows; which vehicle, and where in it he is
struct GaugeWire { u8 on = 0, alert = 0; u16 frac[4]{}; };             // alert: how sure he is that somebody is there
struct LifeWire { u32 serial = 0; u8 defeat = kAlive; float pos[3]{}; Hit hit; };
struct CampWire { Guid guid; float pos[3]{}, seen[3]{}; u8 phase = 0; u32 alarm = 0, revive = 0, reset = 0; u8 reset_by = kNobody; };   // reset_by: whose game asked for it, and has done it
struct Transform { double pos[3]; float right[3], fwd[3], up[3]; u32 pad; };
#pragma pack(pop)
static_assert(sizeof(Transform) == 0x40);
enum EnemyField { kStatic, kPose, kGauges, kLife, kLimbs, kArms, kMoreLimbs, kEnemyFields = kMoreLimbs + kParts - 1 };
constexpr unsigned LimbsField(unsigned part) { return part ? kMoreLimbs + part - 1 : kLimbs; }
// A game that does not know of bodies in parts would refuse all that is told of such an enemy. So it is done only when all others have said that they do.
constexpr u16 kEvParts = 236;

template <class T> bool Load(const Bytes& b, T& out) {
    if (b.size() != sizeof out) return false;
    std::memcpy(&out, b.data(), sizeof out);
    return true;
}
template <class A, class B> double Dist(const A* a, const B* b) {
    return std::hypot(static_cast<double>(a[0]) - b[0], static_cast<double>(a[1]) - b[1], static_cast<double>(a[2]) - b[2]);
}
bool SanePos(const float* p) { return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]) && std::fabs(p[0]) < 1e5 && std::fabs(p[1]) < 1e5 && std::fabs(p[2]) < 1e5; }
void ToFloat(const double* p, float* out) { for (int i = 0; i < 3; ++i) out[i] = static_cast<float>(p[i]); }
std::string Hex(u64 v) { return Fmt("\"%llx\"", static_cast<unsigned long long>(v)); }
constexpr bool Drawn(u8 type) { return type == 6; }   // a BT out in the world: it thinks here as well, but where it is its owner says
u64 Fnv(const void* p, std::size_t n, u64 h) { for (const u8* b = static_cast<const u8*>(p); n--; ++b) h = (h ^ *b) * 0x100000001b3ull; return h; }

// ---- the hooks: any thread. They look one pointer up, copy numbers and leave.
struct Mark { u64 id; bool swallow; };    // swallow: a copy, the hit is not worked off here
struct Seen { enum { hit, down, revive, reset } what; u64 id; Hit h; u8 type; Guid camp; };   // camp empty: all of them
std::mutex g_hook_mutex;
std::unordered_map<const u8*, Mark> g_marks;   // by damage component
std::unordered_set<const u8*> g_off;           // the brains that stay off
std::vector<Seen> g_seen;
std::atomic<bool> g_guest_acting{false}, g_host{false};
std::map<std::pair<Guid, u8>, Served> g_served;   // host: what was asked for which camp
std::atomic<int> g_same{0};                       // of those, how many were the same step again
std::atomic<u64> g_order_ms{0};                   // host: when the newest of the orders in progress was started
std::atomic<i64> g_held_fire{0};
std::atomic<u64> g_beat{0};                    // the feature's last frame: if it was stopped, nobody works off what is held back here
bool Beating() { return NowMs() - g_beat < 3000; }
thread_local bool t_inside = false;            // a revive resets too

decltype(QueueResult)::Ptr o_queue;
decltype(OnDefeated)::Ptr o_defeated;
decltype(MindClear)::Ptr o_clear;
decltype(ReviveCore)::Ptr o_revive;
decltype(ReviveAll)::Ptr o_revive_all;
decltype(ResetCore)::Ptr o_reset;
decltype(WeaponFires)::Ptr o_fires;
decltype(SpawnBody)::Ptr o_body;

Origins g_origins;
u8* DBody(u8* info) {
    u8* e = o_body(info);
    if (e && !At<Guid>(info, 0xC8)) if (const u8* setup = Loaded(At<void*>(info, 0x28))) g_origins.Saw(At<Guid>(e, 0x10), At<Guid>(setup, 0x10));
    return e;
}

SRWLOCK g_still_lock = SRWLOCK_INIT;
std::vector<const u8*> g_still;                // whom another game thinks for, as entities
bool IsStill(const u8* e) {
    if (!e || !Beating()) return false;
    shared_world::Srw l(&g_still_lock, false);
    return std::find(g_still.begin(), g_still.end(), e) != g_still.end();
}
// What they began before they were stopped goes on, and the trigger with it: here it only counted, nothing has left the barrel yet. Their own game tells of the real shots.
void DFires(u8* weapon, void* a, void* b, void* c) {
    u8 *who = At<u8*>(weapon, 0x338), *does = At<u8*>(weapon, 0x21C0);
    if (who && does && At<u8>(does, 0x4D1) && IsStill(who - 0x20)) { At<u8>(does, 0x4D1) = 0; ++g_held_fire; }
    o_fires(weapon, a, b, c);
}

void Tell(const Seen& s) { std::lock_guard l(g_hook_mutex); if (g_seen.size() < 512) g_seen.push_back(s); }

void DQueue(void* queue, const void* result) {
    if (!t_applying) {
        const u8* r = static_cast<const u8*>(result);
        std::lock_guard l(g_hook_mutex);
        const auto m = g_marks.find(static_cast<const u8*>(queue) - 0x60);
        if (m != g_marks.end()) {
            if (const u8 by = At<u8>(r, 0xB7); (by == 0 || (kShareMade && Helper(by))) && g_seen.size() < 512) g_seen.push_back({Seen::hit, m->second.id, Read(r), 0, {}});
            if (m->second.swallow && Beating()) return;
        }
    }
    o_queue(queue, result);
}
void DDefeated(void* comp, const void* result) {
    o_defeated(comp, result);
    if (!At<u8>(result, 0xFA)) return;        // the game's function turned back at once, and +0x290 is an old word
    std::lock_guard l(g_hook_mutex);
    const auto m = g_marks.find(static_cast<const u8*>(comp));
    if (m != g_marks.end() && g_seen.size() < 512) g_seen.push_back({Seen::down, m->second.id, Read(static_cast<const u8*>(result)), At<u8>(comp, 0x290), {}});
}
void DClear(void* mind) {
    o_clear(mind);
    std::lock_guard l(g_hook_mutex);
    if (Beating() && g_off.contains(static_cast<const u8*>(mind))) Off(static_cast<u8*>(mind)) = 1;
}
// The camp's own name, looked up while the game still means this one by its number.
bool CampGuid(u64 cid, Guid& g) {
    EachCamp([&](u8* info) { if (At<u64>(info, 8) != cid) return false; g = At<Guid>(info, 0xD0); return true; });
    return static_cast<bool>(g);
}
constexpr std::size_t kMostCamps = 1000;       // that guests can make the host write down: far more than the game has
bool IsNew(const Guid& camp, u8 what, PlayerId who) {
    std::lock_guard l(g_hook_mutex);
    if (who != kHost && g_served.size() >= 2 * kMostCamps && !g_served.contains({camp, what})) return false;
    if (g_served[{camp, what}].New(who, NowMs(), g_order_ms)) return true;
    ++g_same;
    return false;
}
// Reviving is the host's to decide: a guest asks instead of doing it. The host's own game asks too: a guest may have been here first.
void DRevive(u64 cid, const u64* camp) {
    Guid g;
    if (!t_applying && (*camp == ~0ull || CampGuid(*camp, g))) {
        if (g_host && !IsNew(g, kRevive, kHost) && Beating()) return;
        Tell({Seen::revive, 0, {}, 0, g});
        if (g_guest_acting && Beating()) return;
    }
    const bool was = t_inside;
    t_inside = true;
    o_revive(cid, camp);
    t_inside = was;
}
void DReviveAll() {
    if (!t_applying) {
        if (g_host && !IsNew({}, kRevive, kHost) && Beating()) return;
        Tell({Seen::revive, 0, {}, 0, {}});
        if (g_guest_acting && Beating()) return;
    }
    const bool was = t_inside;
    t_inside = true;
    o_revive_all();
    t_inside = was;
}
// A reset also clears the game's own bookkeeping of a mission: it always runs, and is passed on.
void DReset(u64 cid, const void* from, const void* to, u8 mode, u8 a, u8 b, const u64* camp, u8 c) {
    o_reset(cid, from, to, mode, a, b, camp, c);
    Guid g;
    if (!t_applying && !t_inside && *camp != ~0ull && CampGuid(*camp, g)) Tell({Seen::reset, 0, {}, 0, g});
}

// ---- how much an enemy matters to a player: asked by the network's thread
std::mutex g_near_mutex;
struct Spot { u16 area = 0; float pos[3]{}; };
std::unordered_map<u64, Spot> g_enemy_at;
std::map<PlayerId, Spot> g_player_at;
float Relevance(PlayerId to, ObjKey key) {
    std::lock_guard l(g_near_mutex);
    const auto e = g_enemy_at.find(KeyId(key));
    const auto p = g_player_at.find(to);
    if (e == g_enemy_at.end() || p == g_player_at.end()) return 1;
    return Worth(Apart(e->second.area, e->second.pos, p->second.area, p->second.pos));
}

struct Rec {                              // an enemy as the table has it
    PlayerId owner = kNobody;
    bool has_static = false, has_pose = false, has_gauges = false;
    StaticWire st;
    PoseWire to;
    Trail<PoseWire> trail;                // a copy walks along them
    std::array<Trail<BodyPose>, kParts> limbs;   // one for each part, a whole body is in the first
    std::vector<Arm> arms;
    GaugeWire g;
    LifeWire life;
    u32 birth = 0;                        // one more with every row, also of the same name
    u64 held_ms = 0, seen_ms = 0, down_ms = 0;   // host: owner since, last in anybody's view, defeated since
    std::map<PlayerId, u64> led;          // host: who had it before, and until when
    u64 news_ms = 0;                      // host: since when its owner has it down and the table does not
    bool down() const { return life.defeat != kAlive; }
};
struct Local {                            // an enemy as it stands in this game
    u8 *e = nullptr, *comp = nullptr, *low = nullptr, *blow = nullptr, *mind = nullptr;   // the entity and its parts, renewed by Parts()
    u64 cid = 0, id = 0, camp = 0;
    u32 hash = 0;
    Guid guid;
    u8 type = 0;
    bool full = false;                    // one of the sneaking kinds: it belongs to a camp, or could
    bool led = false;                     // its brain can be switched off: one game leads it, here it may be a copy
    bool frozen = false, foreign = false, awake = false;
    Fate fate;                            // what is known of its defeat here and in the table
    u32 birth = 0;                        // the row that is about
    u8 last = kAlive;                     // what it was at the last look, and where: the body may go
    float at[3]{};
    bool anew = false;                    // the one of this name before it died here: another life than the table's
    bool drove = false, heavy = false, noticed = false, have_hit = false, zombie = false, at_me = false;
    u8 fell = kAlive;                     // what the game's defeat function said
    u8 tries = 0, snaps = 0;
    u8* walker = nullptr;                 // what moves it by itself, while we have that off
    bool led_now = false;                 // it was moved by us in this frame
    u64 bound_ms = 0, quiet_ms = 0, try_ms = 0, ask_ms = 0, zombie_ms = 0, hit_ms = 0, pose_ms = 0, gauge_ms = 0, ride_ms = 0, touch_ms = 0;
    double want[3]{};
    Hit hit;
    std::shared_ptr<Puppet> body;         // its joints
    u64 limbs_ms = 0, arms_ms = 0;
    bool arms_due = false;
};
struct CampRec { CampWire w; u32 alarm = 0, revive = 0, reset = 0; std::map<PlayerId, u8> phase; };
struct Copied { u8* info = nullptr; Guid body; u64 ms = 0; u8 tries = 0; bool stood = false; };   // one of another game's that this game made after it
struct BossRec { BossWire w; u32 done = 0; u64 last_ms = 0; std::map<PlayerId, bool> in; };
struct Inbox { PlayerId from; Bytes data; u64 ms; };

class Enemies : public Feature {
public:
    Enemies() : Feature("enemies", 30) {}

    void Setup() override {
        // Without one of them two games would drift apart in silence: then rather each game its own.
        if (!hook::Install(QueueResult, DQueue, &o_queue) || !hook::Install(OnDefeated, DDefeated, &o_defeated) || !hook::Install(ReviveCore, DRevive, &o_revive)
            || !hook::Install(ReviveAll, DReviveAll, &o_revive_all) || !hook::Install(ResetCore, DReset, &o_reset) || !hook::Install(MindClear, DClear, &o_clear)) {
            state = FeatureState::failed;
            Note("a function of the game could not be hooked");
            return;
        }
        Puppet::Setup();
        if (!hook::Install(WeaponFires, DFires, &o_fires)) Note("a bandit that changes hands may shoot in two games for a moment");
        if (kShareMade && !hook::Install(SpawnBody, DBody, &o_body)) Note("enemies made in the middle of play stay each game's own");
        session::OnEvent(kEvParts, false, [this](PlayerId from, Reader& r) { r.U8(); if (r.ok()) knows_parts_.insert(from); });
        session::OnEvent(kEvEnemy, false, [this](PlayerId from, Reader& r) {
            const std::size_t n = r.left();
            const u8* p = r.Take(n);
            // Everybody has his share of the room, so that one who fills it does not silence the others.
            if (p && n <= 4096 && inbox_.size() < 4096 && std::count_if(inbox_.begin(), inbox_.end(), [&](const Inbox& i) { return i.from == from; }) < 512) inbox_.push_back({from, Bytes(p, p + n), NowMs()});
        });
    }
    void Types() override {
        knows_parts_.clear();
        all_know_parts_ = false;
        TypeInfo e;
        e.fields = kEnemyFields;
        e.interval_ms = 80;
        e.relevance = Relevance;
        session::Define(kEnemy, "enemies", e);
        TypeInfo c;
        c.interval_ms = 100;
        session::Define(kCamp, "camps", c);
        session::Define(kBoss, "boss areas", c);
        c.fields = 2;
        session::Define(kMade, "enemies made in play", c);
        TypeInfo v;
        v.fields = kViewFields;
        v.players_create = v.dies_with_owner = true;
        v.interval_ms = kLook * 4 / 5;
        v.priority = 0.5f;
        v.relevance = [](PlayerId, ObjKey) { return 0.05f; };   // only the host reads it
        session::Define(kEnemyView, "enemy views", v);
    }
    void SessionStart() override {
        // Back after a lost line this game still stands in the same world: what it has applied stays applied, the rest is caught up.
        const bool same = !fresh_;
        const auto camps = std::exchange(camps_, {});
        const auto bosses = std::exchange(bosses_, {});
        recs_.clear(); views_.clear(); inbox_.clear();
        for (auto& [id, phase] : reported_) phase = -1;           // tell them again, also that one is quiet
        for (const auto& u : session::All(kEnemy)) TakeEnemy(u);
        for (const auto& u : session::All(kCamp)) TakeCamp(u);
        for (const auto& u : session::All(kBoss)) TakeBoss(u);
        made_.clear();
        for (const auto& u : session::All(kMade)) TakeMade(u);
        if (same) {
            for (const auto& [id, c] : camps) if (const auto n = camps_.find(id); n != camps_.end()) { n->second.revive = c.revive; n->second.reset = c.reset; }
            for (const auto& [id, b] : bosses) if (const auto n = bosses_.find(id); n != bosses_.end()) { n->second.done = b.done; n->second.last_ms = b.last_ms; }
        }
        for (const auto& u : session::All(kEnemyView)) TakeView(u);
        session::Create(MakeKey(kEnemyView, MadeId(session::Self(), 0)));
        for (auto& [cid, l] : locals_) l.birth = 0;               // the rows are read anew: they are still the same ones
        for (auto& [id, l] : fallen_) l.birth = 0;
        area_told_ = {};
        if (same && session::Guest()) for (Bytes& b : asked_.Again(NowMs())) { session::Send(kHost, kEvEnemy, std::move(b)); ++counters["asks_again"]; }
    }
    // The game goes on without us: whom we held is let go, and the hooks know nobody any more.
    void Stopped() override {
        { std::lock_guard l(g_hook_mutex); g_marks.clear(); g_off.clear(); }
        { shared_world::Srw l(&g_still_lock, true); g_still.clear(); }
        Release();
    }

    void Before(float dt) override {
        const Stopwatch watch{spent_};
        lap_ = std::chrono::steady_clock::now();
        ++frames_;
        const u64 now = NowMs();
        dt_ = dt;
        g_beat = now;
        if (session::Up()) {
            for (const auto& u : session::Updates(kEnemy)) TakeEnemy(u);
            for (const auto& u : session::Updates(kCamp)) TakeCamp(u);
            for (const auto& u : session::Updates(kBoss)) TakeBoss(u);
            for (const auto& u : session::Updates(kMade)) TakeMade(u);
            for (const auto& u : session::Updates(kEnemyView)) TakeView(u);
        }
        Lap("table");
        WatchLoads(now);
        counters["held_fire"] = g_held_fire;
        const bool acting = Acting();
        g_guest_acting = acting && session::Guest();
        g_host = session::Host();
        if (const int n = g_same.exchange(0)) counters["asks_same"] += n;
        if (serial_ != g_world.serial || !g_world.in) DropLocals();
        Still();
        if (!acting && was_acting_) Release();
        was_acting_ = acting;
        const bool entered = acting && serial_ != g_world.serial;
        if (entered) NewWorld();
        std::vector<Seen> seen;
        if (const std::unique_lock l(g_hook_mutex, std::try_to_lock); l) seen.swap(g_seen);   // taken: with the next frame
        Lap("hooks");
        if (session::Up()) for (Inbox& i : std::exchange(inbox_, {})) Hear(i, now);
        Lap("events");
        // Camps the host's game stands up while it changes places are stood up for everybody all the same.
        if (session::Host()) for (const Seen& s : seen) if (s.what >= Seen::revive) TellCamp(s);
        if (!acting && now >= scan_ms_) {
            // The line is down, or the table not complete yet. The world goes on, and who falls in it now is told later.
            scan_ms_ = now + 250;
            if (g_world.in && serial_ == g_world.serial) Scan(now); else PayOwed();
        }
        if (!acting) for (const Seen& s : seen) {
            if (s.what == Seen::down) Witness(s, now);
            else if (s.what >= Seen::revive && session::GuestRole() && g_world.in && serial_ == g_world.serial && !fresh_) TellCamp(s, false);   // the line is down: said when it is back
        }
        if (acting) {
            ms_ = session::Ms();
            Puppet::Clock(ms_);
            if (now >= scan_ms_) { scan_ms_ = now + 250; Scan(now); Copies(now); }
            Lap("scan");
            for (const Seen& s : seen) if (s.what < Seen::revive) { if (!entered) Witness(s, now); } else if (!session::Host()) TellCamp(s);
            for (auto& [cid, l] : locals_) if (Ready(l)) { l.led_now = false; Step(l, now); if (!l.led_now) LetWalk(l); Lap(TypeName(l.type)); }
            TellFallen(now);
            Camps(now);
            Lap("camps");
            Bosses(now);
            Lap("bosses");
        }
        if (session::Host() && now >= decide_ms_) { decide_ms_ = now + kLook; Decide(now); }
        Lap("decide");
        Marks();
        Lap("marks");
    }
    // What of this took the longest at once: a frame that stood still says why.
    void Lap(const char* what) {
        const auto now = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - std::exchange(lap_, now)).count();
        if (ms > slowest_ms_) { slowest_ms_ = ms; slowest_ = what; counters["slowest_us"] = static_cast<i64>(ms * 1000); }
        if (ms > 100) Log("enemies: %s took %.0f ms", what, ms);
    }

    void After(float) override {
        const Stopwatch watch{spent_};
        const u64 now = NowMs();
        if (!Acting()) {                                          // whoever is loading has nothing around them
            if (!session::Up() || now < view_ms_) return;
            view_ms_ = now + 500;
            for (unsigned f = 0; f < kViewFields; ++f) session::Set(MakeKey(kEnemyView, MadeId(session::Self(), 0)), f, nullptr, 0);
            views_[session::Self()].clear();
            return;
        }
        for (auto& [cid, l] : locals_) {
            if (!std::exchange(l.drove, false) || !Ready(l)) continue;
            // Did the game put it back? Something in it still moves it: then it takes the heavier call.
            if (Dist(Pos(l.e), l.want) < 0.15) continue;
            ++counters["snapbacks"];
            if (!l.heavy && ++l.snaps >= 3) { l.heavy = true; ++counters["placed"]; }
        }
        if (now < view_ms_) return;
        view_ms_ = now + kLook;
        lap_ = std::chrono::steady_clock::now();
        PublishView(now);
        Lap("view");
        counters["objects"] = static_cast<i64>(recs_.size());
        counters["here"] = static_cast<i64>(locals_.size());
        i64 mine = 0, frozen = 0, zombies = 0;
        for (const auto& [cid, l] : locals_) { const Rec* r = Of(l.id); mine += r && r->owner == session::Self(); frozen += l.frozen; zombies += l.zombie; }
        counters["mine"] = mine;
        counters["frozen"] = frozen;
        counters["zombies"] = zombies;
        counters["frame_us"] = spent_.exchange(0) / 1000 / std::max(frames_, 1);
        counters["pose_us"] = Puppet::Spent() / 1000 / std::max(frames_, 1);
        frames_ = 0;
    }

    u64 Mine(u64 cid) {
        if (cid >> 56 == 14) {
            for (const auto& [c, l] : locals_) if (const u8* v = Lives(l.e, c) ? VehicleOf(l.e) : nullptr; v && Cid(v) == cid && Fit(l)) return VehicleName(v);
            return 0;
        }
        const auto l = locals_.find(cid);
        if (l == locals_.end() || !l->second.led || l->second.frozen) return 0;
        const Rec* r = Of(l->second.id);
        return r && r->owner == session::Self() ? l->second.id : 0;
    }
    u64 Lately(u64 cid) {
        const auto l = locals_.find(cid);
        const Rec* r = l != locals_.end() && l->second.led ? Of(l->second.id) : nullptr;
        return r && NowMs() - r->held_ms < 1000 ? l->second.id : 0;
    }
    // One of ours who can still fight.
    bool Fit(const Local& l) {
        const Rec* r = l.led && !l.frozen ? Of(l.id) : nullptr;
        return r && r->owner == session::Self() && !r->down();
    }
    // Vehicles too: they shoot for the crew, which is in one hand (Decide).
    void Still() {
        std::vector<const u8*> v, ours;
        for (const auto& [cid, l] : locals_) if (const u8* car = Lives(l.e, cid) ? VehicleOf(l.e) : nullptr) { if (l.frozen) v.push_back(car); else if (Fit(l)) ours.push_back(car); }
        std::erase_if(v, [&](const u8* car) { return std::find(ours.begin(), ours.end(), car) != ours.end(); });
        for (const auto& [cid, l] : locals_) if (l.frozen && Lives(l.e, cid)) v.push_back(l.e);
        if (!TryAcquireSRWLockExclusive(&g_still_lock)) return;   // some weapon asks just now: with the next frame
        g_still.swap(v);
        ReleaseSRWLockExclusive(&g_still_lock);
    }
    std::string Why(u64 cid) const {
        const auto l = locals_.find(cid);
        if (l == locals_.end()) return "unknown";
        const auto r = recs_.find(l->second.id);
        return Fmt("led %d frozen %d owner %d", l->second.led, l->second.frozen, r == recs_.end() ? -1 : r->second.owner);
    }
    u8* Whoever(u64 id) { Local* l = Here(id); return l ? l->e : VehicleBy(id); }
    bool Of(u64 id, PlayerId player) {
        const auto his = [&](const Rec& r) { return r.owner == player || NowMs() - r.held_ms < 1000; };
        if (const Rec* r = Of(id)) return his(*r);
        return std::any_of(recs_.begin(), recs_.end(), [&](const auto& x) { return x.second.has_pose && x.second.to.seat && x.second.to.ride == id && his(x.second); });
    }
    u8* Copy(u64 id) { Local* l = Here(id); return l && l->frozen ? l->e : nullptr; }
    std::string Command(const std::vector<std::string>& a) override;

private:
    // ---- the table
    Rec* Of(u64 id) { const auto i = recs_.find(id); return i == recs_.end() ? nullptr : &i->second; }
    void TakeEnemy(const session::Update& u) {
        if (u.removed) { recs_.erase(u.id()); return; }
        Rec& r = recs_[u.id()];
        if (u.added) r = Rec{};                                   // removed and made anew between two frames: another life
        if (!r.birth) r.birth = ++births_;
        const auto has = [&](unsigned f) { return u.added || u.has(f); };
        if (r.owner != u.owner) { r.owner = u.owner; r.held_ms = NowMs(); }
        if (u.data.size() < kEnemyFields) return;
        if (has(kStatic)) r.has_static = Load(u.data[kStatic], r.st);
        PoseWire p;
        if (has(kPose)) { if (Load(u.data[kPose], p) && std::isfinite(p.ms)) TakePose(r, p); else r.has_pose = false; }
        LifeWire w;
        if (has(kLife)) SetLife(r, Load(u.data[kLife], w) ? w : LifeWire{});   // empty: removed and made anew, the next boss of an area
        if (has(kGauges)) r.has_gauges = Load(u.data[kGauges], r.g);
        for (unsigned part = 0; part < kParts; ++part) if (const unsigned f = LimbsField(part); has(f)) {
            Reader b(u.data[f]);
            const u32 ms = b.U32();
            const double now = session::Ms();
            BodyPose limbs;
            const bool good = b.ok() && ReadBody(b, limbs) && !limbs.cut && (limbs.part == kWhole ? 0u : limbs.part) == part;
            if (good) r.limbs[part].Push(now + static_cast<i32>(ms - Low(now)), std::move(limbs)); else r.limbs[part].Clear();
        }
        if (has(kArms)) {
            Reader b(u.data[kArms]);
            r.arms.clear();
            while (b.left()) { Arm a; a.weapon = b.U16(); a.link = b.Pod<Guid>(); for (float& m : a.local) m = b.F32(); if (!b.ok() || !std::all_of(a.local, a.local + 16, [](float m) { return std::isfinite(m); })) break; r.arms.push_back(a); }
            if (Local* l = Here(u.id())) l->arms_due = true;
        }
    }
    static u32 Low(double ms) { return static_cast<u32>(static_cast<i64>(ms)); }
    static void TakePose(Rec& r, const PoseWire& p) {
        if (!r.has_pose || p.seat != r.to.seat) r.trail.Clear();
        r.trail.Push(p.ms, p);
        r.to = p;
        r.has_pose = true;
    }
    static Transform PoseAt(const Rec& r, double at) {
        const PoseWire *a = &r.to, *b = a;
        const double k = r.trail.empty() ? 1 : r.trail.Around(at, a, b);
        return Unpack(*a, *b, k);
    }
    // Where he himself is at that moment. A passenger is where he sits in the vehicle as it stands here.
    static Transform StandAt(const Rec& r, double at, const u8* e) {
        Transform t = PoseAt(r, at);
        const u8* v = r.to.seat == kOnFoot ? nullptr : VehicleBy(r.to.ride);
        if (r.to.seat == kRides) {
            const Transform in = t;
            if (v && Dist(Pos(v), t.pos) < 15) for (int k = 0; k < 3; ++k) {
                const auto out = [&](const float* a) { return a[0] * At<float>(v, 0x100 + k * 4u) + a[1] * At<float>(v, 0x10C + k * 4u) + a[2] * At<float>(v, 0x118 + k * 4u); };
                const float seat[3] = {r.to.in[0] / 100.0f, r.to.in[1] / 100.0f, r.to.in[2] / 100.0f};
                t.pos[k] = Pos(v)[k] + out(seat);
                t.right[k] = out(in.right); t.fwd[k] = out(in.fwd); t.up[k] = out(in.up);
            } else std::memcpy(t.right, &At<float>(e, 0x100), 36);
        } else if (r.to.seat == kDrives) {
            if (v && Dist(Pos(v), t.pos) < 6) { std::memcpy(t.pos, Pos(v), sizeof t.pos); std::memcpy(t.right, &At<float>(v, 0x100), 36); }
            const Transform car = t;
            for (int k = 0; k < 3; ++k) t.pos[k] += (r.to.in[0] * car.right[k] + r.to.in[1] * car.fwd[k] + r.to.in[2] * car.up[k]) / 100.0;
        }
        return t;
    }
    static void SetLife(Rec& r, const LifeWire& w) {
        if (w.defeat != kAlive && !r.down()) r.down_ms = NowMs();
        if (w.defeat == kAlive && Depth(r.life.defeat) == 3) r.has_gauges = false;   // the wounds of the life before
        r.life = w;
        if (!Sane(r.life.hit)) r.life.hit = Hit{};
        if (!SanePos(r.life.pos)) r.life.defeat = kAlive;
    }
    void TakeCamp(const session::Update& u) {
        if (u.removed) { camps_.erase(u.id()); return; }
        CampRec& c = camps_[u.id()];
        if (!u.data.empty()) Load(u.data[0], c.w);
    }
    void TakeBoss(const session::Update& u) {
        if (u.removed) { bosses_.erase(u.id()); return; }
        if (!u.data.empty()) Load(u.data[0], bosses_[u.id()].w);
    }
    void TakeView(const session::Update& u) {
        const PlayerId p = MadeBy(u.key);
        if (u.removed) { views_.erase(p); return; }
        auto& v = views_[p];
        v.clear();
        for (const Bytes& b : u.data)
            for (std::size_t i = 0; i + 8 <= b.size(); i += 8) { u64 e; std::memcpy(&e, b.data() + i, 8); v[ViewId(e)] = ViewBits(e); }
    }
    void TakeMade(const session::Update& u) {
        if (u.removed) { made_.erase(u.id()); return; }
        MadeRec& m = made_[u.id()];
        if (!m.ms) m.ms = NowMs();
        if (!u.data.empty()) Load(u.data[0], m.w);
        if (u.data.size() < 2) return;
        m.claims.clear();
        for (Reader r(u.data[1]); r.left() >= sizeof(Claim);) m.claims.push_back(r.Pod<Claim>());
    }
    void PutLife(u64 id, Rec& r, u8 defeat, const float* pos, const Hit& h) {
        LifeWire w;
        w.serial = r.life.serial + 1;
        w.defeat = defeat;
        std::memcpy(w.pos, pos, sizeof w.pos);
        w.hit = h;
        if (!session::Put(MakeKey(kEnemy, id), kLife, w)) return;
        // Who gets up is unhurt. Whoever joins now would take the old wounds for his.
        if (defeat == kAlive && Depth(r.life.defeat) == 3) session::Set(MakeKey(kEnemy, id), kGauges, nullptr, 0);
        SetLife(r, w);
        ++counters[defeat == kAlive ? "revived" : "defeats"];
    }
    // The host writes for an enemy it does not simulate by taking it first: whatever the former owner still says no longer counts.
    void Seize(u64 id, Rec& r) {
        if (r.owner == session::Self()) return;
        if (session::SetOwner(MakeKey(kEnemy, id), session::Self())) { r.owner = session::Self(); r.held_ms = NowMs(); }
    }

    // ---- worlds
    // A save being read, not an area being changed: the first half of the game's own "is a load busy" (0x140709c60).
    static bool SaveLoading() {
        u8* gm = game::GameModule ? *game::GameModule : nullptr;
        u8** v = gm ? At<u8**>(gm, 0x348) : nullptr;
        for (int i = 0, n = v ? At<i32>(gm, 0x340) : 0; i < n; ++i) if (v[i] && At<u32>(v[i], 0x10) - 5u < 15u) return true;
        return false;
    }
    void WatchLoads(u64 now) {
        if (!g_world.in) { gap_load_ |= SaveLoading(); return; }
        if (!std::exchange(gap_load_, false)) return;
        fresh_ = true;
        if (session::Host() && (!recs_.empty() || !camps_.empty() || !bosses_.empty())) Forget(now);
    }
    // A save loaded on the host is another world: nothing said about the old one holds. The others still stand in the old one, so
    // everybody there gets up; who is dead in the new one is told from what the host sees. Serials go on, or an old one would come twice.
    void Forget(u64 now) {
        Log("enemies: another world, %zu forgotten", recs_.size());
        for (const auto& [id, r] : recs_) session::Remove(MakeKey(kEnemy, id));
        for (const auto& [id, m] : made_) session::Remove(MakeKey(kMade, id));
        recs_.clear(); reported_.clear(); made_.clear();
        { std::lock_guard l(g_hook_mutex); g_served.clear(); }
        for (auto& [id, b] : bosses_) { b.in.clear(); b.w.active = 0; session::Put(MakeKey(kBoss, id), 0, b.w); }
        ++CampFor(kEveryCamp, {}).w.revive;
        for (auto& [id, c] : camps_) { c.phase.clear(); c.w.phase = 0; session::Put(MakeKey(kCamp, id), 0, c.w); }
        own_eyes_ms_ = now + 5000;
    }
    void NewWorld() {
        serial_ = g_world.serial;
        for (auto& [id, c] : camps_) {
            c.alarm = 0;
            // A world just loaded was the host's: what was revived before is in it. After an area change what was missed is still due.
            if (fresh_) { c.revive = c.w.revive; c.reset = c.w.reset; }
        }
        for (auto& [id, b] : bosses_) b.done = 0;
        fresh_ = false;
        area_again_ = true;
        for (auto& [id, phase] : reported_) phase = -1;
        healed_.clear();
        fallen_.clear();
        buried_.clear();
        asked_.Clear();
    }
    // The line is down: every enemy thinks for itself again. They are still watched, as what they were is needed when it is back.
    void Release() {
        for (auto& [cid, l] : locals_) {
            LetGo(l, true);
            l.frozen = l.awake = l.drove = l.foreign = l.zombie = false;
        }
        marks_dirty_ = true;
    }
    void DropLocals() {
        for (auto& [cid, l] : locals_) LetGo(l, false);
        locals_.clear();
        by_id_.clear();
        ambiguous_.clear();
        for (auto& [id, c] : copies_) LetInfo(c.info);            // the entities went with their world
        copies_.clear();
        told_.clear();
        marks_dirty_ = true;
        if (!g_world.in) serial_ = 0;
    }

    void PayOwed() {
        if (!g_world.in) return;
        for (auto i = owed_.begin(); i != owed_.end();) {
            u8* e = i->second.first;
            const bool lives = Lives(e, i->first);
            if (lives && !Awake(e)) { ++i; continue; }
            u8* low = lives ? FindComponent(e + 0xA0, SneakRtti.at) : nullptr;
            u8* mind = lives ? Mind(e) : nullptr;
            if (mind && Off(mind) && (!low || WantsMind(low))) Switch(e, true);
            if (mind) Walk(e, i->second.second);
            i = owed_.erase(i);
        }
    }

    // ---- what is here
    void Scan(u64 now) {
        for (auto i = locals_.begin(); i != locals_.end();) {
            if (Local& l = i->second; Lives(l.e, i->first)) {
                if (Parts(l)) { l.last = Down(l); ToFloat(Pos(l.e), l.at); }
                ++i;
                continue;
            }
            if (const auto b = by_id_.find(i->second.id); b != by_id_.end() && b->second == i->first) by_id_.erase(b);
            // Taken away alive by the game that made it and has it: it is over for everybody.
            if (const Rec* r = made_.count(i->second.id) && !copies_.count(i->second.id) ? Of(i->second.id) : nullptr; r && !r->down() && i->second.last == kAlive && r->owner == session::Self()) TellGone(i->second.id);
            Bury(i->second);
            i = locals_.erase(i);
            marks_dirty_ = true;
        }
        std::unordered_map<u64, u64> camp_names;
        EachCamp([&](u8* info) { camp_names[At<u64>(info, 8)] = CampName(info); return false; });
        i64 nameless = 0;
        for (const u8 type : kTypes) {
            if (Helper(type) && !kShareMade) continue;
            const Table t = LiveOf(type);
            int alive = 0;
            if (type == 5) for (int i = 0; i < t.n; ++i) alive += t.at[i] != nullptr;
            for (int i = 0; i < t.n; ++i) {
                u8* e = t.at[i];
                if (!e || Cid(e) >> 56 != type) continue;
                const u64 cid = Cid(e);
                const auto f = locals_.find(cid);
                if (f != locals_.end()) { if (!f->second.camp) f->second.camp = CampOf(f->second, camp_names); continue; }
                if (Awake(e) && !Bind(e, cid, type, alive, camp_names, now)) ++nameless;
            }
        }
        counters["nameless"] = nameless;
        PayOwed();
    }
    u64 CampOf(const Local& l, const std::unordered_map<u64, u64>& names) {
        if (l.type != 1 && (l.type < 33 || l.type > 37)) return 0;
        const u8* info = GetInfo(nullptr, &l.cid);
        if (!info) return 0;
        const auto n = names.find(At<u64>(info, 0x120));
        return n == names.end() ? 0 : n->second;
    }
    bool Bind(u8* e, u64 cid, u8 type, int alive, const std::unordered_map<u64, u64>& names, u64 now) {
        Local l;
        l.e = e; l.cid = cid; l.type = type; l.bound_ms = now;
        if (!Parts(l)) return false;
        l.guid = At<Guid>(e, 0x288);
        // The game itself takes a sneaking one's spawn guid for a name only when it was placed by the world (0x141bd4720).
        if (l.full) { l.hash = At<u32>(l.low, 0x5C); if (!At<u64>(l.low, 0x60)) l.guid = {}; }
        if (const u64 id = MadeAs(At<Guid>(e, 0x10))) l.id = id;
        else if (Unique(type)) l.id = Name(type, Guid{1, 1});
        else if (type == 5 && alive == 1 && ActiveArea()) l.id = Name(type, AreaGuid(ActiveArea()));
        else if (l.guid || l.hash) l.id = Name(type, l.guid, l.hash);
        else { TellMade(l, now); return false; }                  // made by this game in the middle of play: nameless until the host has given it a row
        if (ambiguous_.count(l.id)) return false;
        if (const auto b = by_id_.find(l.id); b != by_id_.end()) {
            Local& other = locals_[b->second];
            const bool up = Ready(other) && Down(other) == kAlive;
            LetGo(other, true);
            if (up) {                                             // two with one name: nobody could say which is meant
                ambiguous_.insert(l.id);
                locals_.erase(b->second);
                by_id_.erase(b);
                marks_dirty_ = true;
                ++counters["dup"];
                return false;
            }
            Bury(other);
            locals_.erase(b->second);                             // a body, and the one that came after it
        }
        l.anew = buried_.erase(l.id) != 0;
        l.camp = CampOf(l, names);
        if (const auto o = owed_.find(cid); o != owed_.end()) {    // still off from before: ours to switch on, not a scene's
            l.frozen = o->second.first == e && l.led && Off(l.mind);
            l.walker = o->second.first == e ? o->second.second : nullptr;
            owed_.erase(o);
        }
        by_id_[l.id] = cid;
        locals_[cid] = l;
        marks_dirty_ = true;
        return true;
    }
    // ---- made in the middle of play
    u64 MadeAs(const Guid& body) const {
        for (const auto& [id, m] : made_) if (m.Is(body)) return id;
        return 0;
    }
    // Only those that one game can lead: of the others each game would have one that thinks for itself, for one that is there.
    void TellMade(const Local& l, u64 now) {
        const Guid body = At<Guid>(l.e, 0x10), setup = l.led && Down(l) == kAlive ? g_origins.Of(body) : Guid{};
        if (!kShareMade || !setup || !Acting()) return;
        u64& told = told_[body];
        if (told && now - told < 3000) return;                    // said again until its row is here: a dying line may have lost it
        told = now;
        MadeWire m{l.type, session::Self(), setup, body, {}};
        ToFloat(Pos(l.e), m.pos);
        Bytes b;
        Writer w(b);
        w.U8(kMadeHere); w.Raw(&m, sizeof m);
        session::Send(kHost, kEvEnemy, std::move(b));
        ++counters["made_here"];
    }
    void TellGone(u64 id) {
        Bytes b;
        Writer w(b);
        w.U8(kMadeGone); w.U64(id);
        session::Send(kHost, kEvEnemy, std::move(b));
    }
    void HearMade(MadeWire m, PlayerId from, u64 now) {   // host
        m.by = from;
        if (!kShareMade || !m.setup || !m.body || !SanePos(m.pos) || std::find(std::begin(kTypes), std::end(kTypes), m.type) == std::end(kTypes)) return;
        for (const auto& [id, r] : made_) if (r.Is(m.body)) return;
        if (const u64 id = Twin(made_, m, now)) {
            MadeRec& r = made_[id];
            r.claims.push_back({from, m.body});
            session::Set(MakeKey(kMade, id), 1, r.claims.data(), r.claims.size() * sizeof(Claim));
            ++counters["made_twins"];
            return;
        }
        const u64 id = Name(m.type, m.body);
        if (made_.size() >= 200 || !session::Create(MakeKey(kMade, id))) return;
        session::Put(MakeKey(kMade, id), 0, m);
        made_[id] = {m, {}, now};
    }
    static u8* OwnBody(const MadeRec& m) {   // what this game itself made of one that another game told first
        for (const Claim& c : m.claims) { const Guid body = c.body; if (u8* e = EntityBy(nullptr, &body)) return e; }
        return nullptr;
    }
    void ForgetMade(u64 id) { if (made_.erase(id)) session::Remove(MakeKey(kMade, id)); }   // host
    // What another game made stands here as well, for who is near enough to meet it. Its life, its place and who leads it are in its row
    // as an enemy, like everybody's.
    void Copies(u64 now) {
        if (!kShareMade) return;
        for (auto i = copies_.begin(); i != copies_.end();) {
            Copied& c = i->second;
            u8* e = EntityBy(nullptr, &c.body);
            if (c.info && (e || At<u8>(c.info, 0x173) || now - c.ms > 10000)) { LetInfo(std::exchange(c.info, nullptr)); if (!e) ++counters["copies_failed"]; }
            c.stood |= e != nullptr;
            const auto m = made_.find(i->first);
            // The row is gone, or this game has made its own of it after all.
            if (!c.info && (m == made_.end() || OwnBody(m->second))) {
                if (e && Awake(e)) TakeOut(e);
                i = copies_.erase(i);
                continue;
            }
            ++i;
        }
        for (const auto& [id, m] : made_) {
            const Rec* r = Of(id);
            if (!r || r->down() || !r->has_pose || now - m.ms < kOwnFirst || !with_me_.count(r->owner) || by_id_.count(id)) continue;
            const double at[3] = {r->to.pos[0] / 100.0, r->to.pos[1] / 100.0, r->to.pos[2] / 100.0};
            if (Dist(at, g_world.pos) > kCopyFrom || OwnBody(m)) continue;
            u8* setup = setups_.Get(m.w.setup, m.w.type, now);
            Copied& c = copies_[id];
            c.body = m.w.body;
            if (c.info || c.tries >= 3 || (c.ms && now - c.ms < 10000) || !setup || EntityBy(nullptr, &c.body)) continue;
            c.ms = now;
            if (!c.stood) ++c.tries;                              // one that stood here and left with the distance may come back any number of times
            const Transform t = Unpack(r->to, r->to, 1);
            Applying a;
            c.info = Make(setup, &t, c.body);
            ++counters["copies_made"];
        }
        setups_.Tidy(now);
    }
    // The body is gone. A dead one of a kind that comes again by itself (a camp's are revived) is not the next one of that name; and that it
    // died may not have been told yet.
    void Bury(const Local& l) {
        const bool dead = Depth(l.last) == 3;
        if (!l.full && (dead || l.fate.down || l.anew)) buried_.insert(l.id);
        if (dead && !l.anew) (fallen_[l.id] = l).body = nullptr;
    }
    void TellFallen(u64 now) {
        for (auto i = fallen_.begin(); i != fallen_.end();) {
            Local& l = i->second;
            Rec* r = Of(i->first);
            if (r && l.birth && l.birth != r->birth) r = nullptr;
            const bool mine = r && r->owner == session::Self();
            if (!r || (l.fate.Look(r->life.defeat, r->life.serial, l.last, mine, now) != Word::tell && !l.fate.given)) { i = fallen_.erase(i); continue; }
            l.birth = r->birth;
            if (Depth(r->life.defeat) < 3) TellDown(l, *r, l.last, mine, now);
            ++i;
        }
    }
    void TellDown(Local& l, Rec& r, u8 down, bool mine, u64 now) {
        if (mine) PutLife(l.id, r, down, l.at, down != kAlive && l.have_hit ? l.hit : Hit{});
        else if (now - l.ask_ms > 3000) { l.ask_ms = now; Ask(kDown, l, r, down); ++counters["defeats_told"]; }
    }
    // An enemy that falls asleep loses its components, and gets others when it wakes: they are looked up again before every use.
    // False: there is nothing of it to work with now.
    bool Parts(Local& l) {
        u8* const box = l.e + 0xA0;
        u8* comp = Awake(l.e) ? FindComponent(box, DamageRtti.at) : nullptr;
        if (comp && !Life(comp)) comp = nullptr;
        u8* const low = comp ? FindComponent(box, SneakRtti.at) : nullptr;
        u8* const mind = low || (comp && Led(l.type)) ? Mind(l.e) : nullptr;
        if (comp == l.comp && low == l.low && mind == l.mind) return comp;
        if (l.comp) ++counters["parts_changed"];
        l.comp = comp;
        l.low = low;
        l.mind = mind;
        l.blow = low && l.type == 1 ? FindComponent(box, BanditRtti.at) : nullptr;
        if (comp) { l.full = low && mind; l.led = mind != nullptr; }
        l.frozen = l.awake = false;                               // a new brain is on
        l.body = nullptr;
        marks_dirty_ = true;
        return comp;
    }
    bool Ready(Local& l) { return Lives(l.e, l.cid) && Parts(l); }
    Local* Here(u64 id) {
        const auto b = by_id_.find(id);
        if (b == by_id_.end()) return nullptr;
        const auto l = locals_.find(b->second);
        return l != locals_.end() && Ready(l->second) ? &l->second : nullptr;
    }
    static u8 Down(const Local& l) { return !l.blow && l.fell != kAlive ? l.fell : DefeatOf(l.comp, l.blow); }   // a bandit gets up again
    void Marks() {
        if (!marks_dirty_) return;
        std::unordered_map<const u8*, Mark> m;
        std::unordered_set<const u8*> off;
        for (const auto& [cid, l] : locals_) if (l.comp) { m[l.comp] = {l.id, l.frozen}; if (l.frozen) off.insert(l.mind); }
        const std::unique_lock lock(g_hook_mutex, std::try_to_lock);
        if (!lock) return;                                        // an AI worker has it, perhaps one without a processor: with the next frame
        g_marks.swap(m);
        g_off.swap(off);
        marks_dirty_ = false;
    }

    // ---- one enemy, every frame: make it what the table says, or the table what it is
    void Step(Local& l, u64 now) {
        l.awake = true;
        Rec* r = Of(l.id);
        if (!r) { Thaw(l); return; }
        if (l.birth != r->birth) { if (l.birth) l.fate = {}; l.birth = r->birth; }   // what was known was about another row
        if (now - l.bound_ms < kSettle) return;
        if (now < l.quiet_ms) {                                   // just revived: seen on its feet, who falls again falls anew
            if (!r->down() && Down(l) == kAlive) l.fate.Look(kAlive, r->life.serial, kAlive, r->owner == session::Self(), now);
            return;
        }
        const bool mine = r->owner == session::Self();
        if (mine && (!r->has_static || (l.camp && r->st.camp != l.camp))) {
            StaticWire s{l.type, l.full, l.led, l.camp, l.guid, l.hash};
            if (session::Put(MakeKey(kEnemy, l.id), kStatic, s)) { r->st = s; r->has_static = true; }
        }
        const u8 down = Down(l);
        ToFloat(Pos(l.e), l.at);
        l.last = down;
        l.zombie = l.foreign = false;
        if (l.anew) {
            if (fallen_.count(l.id)) return;                      // the death of the one before is not told yet
            l.anew = r->down() && down == kAlive && !(r->has_static && r->st.full);
            if (l.anew) { if (now - l.ask_ms > 3000) { l.ask_ms = now; Ask(kAnew, l, *r, down); } return; }
        }
        const Word word = l.fate.Look(r->life.defeat, r->life.serial, down, mine, now);
        if (r->down() && l.fate.down && word != Word::wait) {     // down in both
            l.tries = 0;
            Thaw(l);
            if (!mine) Recover(l, down, 0.9f);                    // it wakes when the owner's does, not before
        }
        if (word == Word::fell) { Fell(l, *r, down, now); return; }
        if (word == Word::tell) {
            TellDown(l, *r, down, mine, now);
            return;
        }
        if (word == Word::stale) {
            l.zombie = true;
            Recover(l, down, 1);
            if (!l.zombie_ms) l.zombie_ms = now;
            // Dead here, revived there: a revival this world never saw. Once more, for this camp, but not again and again.
            u64* healed = down == kDead && r->life.serial && l.camp && now - l.zombie_ms > 10000 ? &healed_[l.camp] : nullptr;
            if (healed && (!*healed || now - *healed > kHealAgain)) { *healed = now; heal_.push_back(l.camp); }
            return;
        }
        if (r->down()) return;
        l.tries = 0;
        l.zombie_ms = 0;
        const float* f = Forward(l.e);
        const double* p = Pos(l.e);
        const double d = Dist(p, g_world.pos);
        l.noticed = d < 35 && ((g_world.pos[0] - p[0]) * f[0] + (g_world.pos[1] - p[1]) * f[1] + (g_world.pos[2] - p[2]) * f[2]) > 0.5 * d;
        if (mine) {
            if (l.frozen) TakeOver(l, *r);
            PublishState(l, *r, now);
        } else if (l.led) {
            Copy(l, *r);
        } else if (r->has_gauges && (r->g.on & 1)) {
            Gauge& g = GaugeOf(Life(l.comp), 0);
            const float want = std::max(g.max * static_cast<float>(r->g.frac[0]) / 65535, g.max * 0.002f);
            if ((g.on & 1) && g.max > 0 && g.value > want + g.max * 0.005f) { g.before = g.value; g.value = want; ++counters["life_lowered"]; }
            if (l.type == 5) Fetch(l, *r, now);
        }
        l.at_me = Drawn(l.type) && AtPlayer(l.at_me, d);
        if (!mine && !l.full && Drawn(l.type) && r->has_pose && drive_ && !l.at_me) Draw(l, *r);
    }

    // A boss that came up out of reach here, or fell out of the world, is brought to where the others fight it.
    void Fetch(Local& l, const Rec& r, u64 now) {
        if (!r.has_pose || now - l.try_ms < 5000) return;
        const Transform t = Unpack(r.to, r.to, 1);
        if (Dist(t.pos, Pos(l.e)) <= kStrayed || Dist(t.pos, g_world.pos) > kStrayed) return;
        l.try_ms = now;
        Log("enemies: the boss stood at %.0f %.0f %.0f, brought to %.0f %.0f %.0f", Pos(l.e)[0], Pos(l.e)[1], Pos(l.e)[2], t.pos[0], t.pos[1], t.pos[2]);
        Applying a;
        Place(l.e, &t, 0, 0);
        ++counters["bosses_fetched"];
    }

    void Ask(Sub what, const Local& l, const Rec& r, u8 down) {
        const Hit h = l.have_hit ? l.hit : Hit{};
        Bytes b;
        Writer w(b);
        w.U8(what); w.U64(l.id); w.U32(r.life.serial);
        if (what == kDown) { w.U8(down); w.Raw(l.at, sizeof l.at); w.Raw(&h, sizeof h); }
        session::Send(kHost, kEvEnemy, std::move(b));
    }
    static bool Wants(const Local& l) { return !l.low || WantsMind(l.low); }
    void Freeze(Local& l) {
        Switch(l.e, false);
        l.frozen = true;
        marks_dirty_ = true;
    }
    // Only what was switched off here is switched on again: a scene may hold it too.
    void Thaw(Local& l) {
        if (!l.frozen) return;
        if (l.body) l.body->Free();
        l.frozen = false;
        marks_dirty_ = true;
        if (Off(l.mind) && Wants(l)) Switch(l.e, true);
    }
    // What cannot be switched on now (asleep, or the world is out of sight for a moment) is remembered.
    void LetGo(Local& l, bool now) {
        if (!l.frozen) return;
        if (now && Ready(l)) { Thaw(l); LetWalk(l); } else if (l.frozen) owed_[l.cid] = {l.e, l.walker};
    }
    static void Walk(u8* e, u8* walker) {
        if (!walker || Walker(e) != walker || Walks(walker)) return;
        Walks(walker) = 1;
        const Transform t = At<Transform>(e, 0xE8);
        Applying a;
        Place(e, &t, 0, 0);                                       // it goes on from here, not from where it was switched off
    }
    void LetWalk(Local& l) { Walk(l.e, std::exchange(l.walker, nullptr)); }
    // Not what the game has off already: a scene moves that one.
    void Hold(Local& l) {
        u8* w = Walker(l.e);
        if (w != l.walker) l.walker = w && Walks(w) ? w : nullptr;
        if (l.walker) Walks(l.walker) = 0;
    }
    void TakeOver(Local& l, const Rec& r) {
        if (r.has_pose && !VehicleOf(l.e)) {
            Transform t = r.to.seat == kRides ? StandAt(r, ms_, l.e) : Unpack(r.to, r.to, 1);
            // The pose of a driver is his vehicle's, and he is not in it here: beside it, on his side, not in the middle of it.
            const double side = r.to.in[0] / 100.0 + (r.to.in[0] < 0 ? -2.5 : 2.5), ahead = r.to.in[1] / 100.0, over = r.to.in[2] / 100.0;
            if (r.to.seat == kDrives) for (int k = 0; k < 3; ++k) t.pos[k] += side * t.right[k] + ahead * t.fwd[k] + over * t.up[k];
            if (Dist(t.pos, Pos(l.e)) > 0.5) { Applying a; Place(l.e, &t, 0, 0); }
        }
        WriteGauges(l, r);
        // He goes on where the other game's had got to: who was alarmed does not have to notice anybody first, and a calm one stays calm.
        if (Alert* a = kTurnsAtOnce && l.camp && r.has_gauges ? AlertOf(l.cid, l.low) : nullptr; a && a->level != r.g.alert) *a = {r.g.alert, r.g.alert == kAlert ? 100.0f : 0.0f, r.g.alert == kAlert ? 1.0f : 0.0f};
        Thaw(l);
        ++counters["taken_over"];
    }
    // Faint, asleep or tied up: the game counts that gauge up, and it is on its feet again when it is full.
    // Who is tied up may be knocked out as well.
    static void Recover(Local& l, u8 down, float part) {
        if (down < kFaint || down > kRestrained) return;
        const auto fill = [&](unsigned i) {
            Gauge& g = GaugeOf(Life(l.comp), i);
            if ((g.on & 1) && g.max > 0 && (part >= 1) == (g.value < g.max * part)) g.before = g.value = g.max * part;
        };
        fill(down);
        if (down == kRestrained) fill(kFaint);
    }
    static void WriteGauges(Local& l, const Rec& r) {
        if (!r.has_gauges) return;
        for (unsigned i = 0; i < 4; ++i) {
            Gauge& g = GaugeOf(Life(l.comp), i);
            if (!(g.on & 1) || !(r.g.on >> i & 1) || g.max <= 0) continue;
            const float want = std::max(g.max * static_cast<float>(r.g.frac[i]) / 65535, g.max * 0.002f);   // at 0 it would fall by itself
            if (std::fabs(want - g.value) > g.max * 0.005f) g.before = g.value = want;
        }
    }
    void Copy(Local& l, const Rec& r) {
        if (!l.frozen) {
            if (!Wants(l)) { l.foreign = true; return; }  // the game switched it off itself: a scene has it
            Freeze(l);
        } else if (!Off(l.mind)) {                                // the game switched it on
            Switch(l.e, false);
            ++counters["frozen_again"];
        }
        WriteGauges(l, r);
        if (!r.has_pose || drive_ == 0) return;
        std::vector<BodyPose> parts;
        for (const auto& trail : r.limbs) if (!trail.empty()) {
            const BodyPose *a, *b;
            const double k = trail.Around(ms_ - kDelay, a, b);
            parts.push_back(MixBody(*a, *b, static_cast<float>(k)));
        }
        if (!parts.empty()) {
            if (!l.body) l.body = Puppet::Of(l.e);
            if (l.body) l.body->Show(std::move(parts));
        } else if (l.body) l.body->Free();                        // nothing is told of it: it moves as it does here
        if (const u64 now = NowMs(); !r.arms.empty() && (std::exchange(l.arms_due, false) || now - l.arms_ms > 1000)) {
            l.arms_ms = now;
            counters["arms_hung"] += HangArms(l.e, r.arms);
        }
        if (r.to.seat == kDrives) if (u8* v = VehicleBy(r.to.ride); v && !PlayerDrives(v)) Ride(l, v, r, PoseAt(r, ms_ - kDelay));
        if (r.to.seat && VehicleOf(l.e)) return;
        Move(l, StandAt(r, ms_ - kDelay, l.e));                    // also who has no seat here: he sits where his seat is
    }
    // Its brain stays on, so that it can still find and catch whoever is near it here. When another player leads it from now on it floats
    // over to where he has it; only from far away it is put there. Not while it is at the player here: the tar takes him all the same.
    void Draw(Local& l, const Rec& r) {
        Transform t = PoseAt(r, ms_ - kDelay);
        const double off = Dist(t.pos, Pos(l.e)), step = std::max(kSlide, off * 3) * dt_;
        if (off > step && off < 40) for (int i = 0; i < 3; ++i) t.pos[i] = Pos(l.e)[i] + (t.pos[i] - Pos(l.e)[i]) * step / off;
        Move(l, t);
    }
    void Move(Local& l, const Transform& t) {
        const double off = Dist(t.pos, Pos(l.e));
        const float* f = Forward(l.e);
        if (l.frozen) Hold(l);
        l.led_now = true;
        // Something else in it moves it on as soon as we do not: then every frame, also when it stands right.
        if (!l.heavy && off < 0.01 && f[0] * t.fwd[0] + f[1] * t.fwd[1] + f[2] * t.fwd[2] > 0.9999f) return;
        Applying a;
        if (off > 3 || drive_ == 2 || (l.heavy && l.led)) Place(l.e, &t, 0, 0);
        else { SetTransform(l.e, &t); Propagate(l.e); }
        if (l.walker) QueueCollision(l.walker);
        std::memcpy(l.want, t.pos, sizeof l.want);
        l.drove = true;
    }
    // The vehicle's own driver is still at the wheel here: it is put right every frame, and given the speed for the time until the next.
    void Ride(Local& l, u8* v, const Rec& r, const Transform& t) {
        if (!Awake(v)) return;                                    // far away: brought when it wakes
        u8* body = BodyOf(v);
        const u64 now = NowMs();
        if (!body || Dist(t.pos, Pos(v)) > 6) {
            if (now - l.ride_ms < 1000) return;
            l.ride_ms = now;
            TeleportVehicle(v, &t, 0, -1);
            ++counters["vehicles_brought"];
            return;
        }
        const Transform a = PoseAt(r, ms_ - kDelay - 50), b = PoseAt(r, ms_ - kDelay + 50);
        alignas(16) float speed[4]{}, spin[4]{};
        for (int i = 0; i < 3; ++i) speed[i] = static_cast<float>((b.pos[i] - a.pos[i]) * 10);
        alignas(32) const Transform at = t;
        shared_world::Led(v, at.pos, at.right, speed);
        LockedVehicle(v, [&] { SetBody(body, &at, speed, spin); });
    }
    static Transform Unpack(const PoseWire& a, const PoseWire& b, double k) {
        Transform t{};
        float m[6];
        for (int i = 0; i < 3; ++i) t.pos[i] = (a.pos[i] + (static_cast<double>(b.pos[i]) - a.pos[i]) * k) / 100;
        for (int i = 0; i < 6; ++i) m[i] = static_cast<float>((a.rot[i] + (static_cast<double>(b.rot[i]) - a.rot[i]) * k) / 32767);
        const auto unit = [](float* v) { const float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (n < 1e-3f) return false; for (int i = 0; i < 3; ++i) v[i] /= n; return true; };
        float *r = m, *f = m + 3;
        bool good = unit(f);
        const float d = r[0] * f[0] + r[1] * f[1] + r[2] * f[2];
        for (int i = 0; i < 3; ++i) r[i] -= f[i] * d;
        good = unit(r) && good;
        if (!good) { const float one[6] = {1, 0, 0, 0, 1, 0}; std::memcpy(m, one, sizeof m); }
        std::memcpy(t.right, r, 12);
        std::memcpy(t.fwd, f, 12);
        for (int i = 0; i < 3; ++i) t.up[i] = r[(i + 1) % 3] * f[(i + 2) % 3] - r[(i + 2) % 3] * f[(i + 1) % 3];
        return t;
    }
    void PublishState(Local& l, Rec& r, u64 now) {
        const ObjKey key = MakeKey(kEnemy, l.id);
        if (now - l.pose_ms >= (!others_near_ ? 1500u : l.led ? 100u : Drawn(l.type) ? 200u : 1500u)) {
            l.pose_ms = now;
            PoseWire p;
            p.ms = ms_;
            const u8 *v = VehicleOf(l.e), *from = v && Drives(l.e, v) ? v : l.e;
            p.seat = from == v ? kDrives : v ? kRides : kOnFoot;
            if (v) p.ride = VehicleName(v);
            for (int i = 0; i < 3; ++i) p.pos[i] = static_cast<i32>(std::lround(Pos(from)[i] * 100));
            for (int i = 0; i < 6; ++i) p.rot[i] = static_cast<i16>(std::lround(std::clamp(At<float>(from, 0x100 + i * 4u), -1.0f, 1.0f) * 32767));
            if (v) for (int i = 0; i < 3; ++i) {
                double d = 0, turn[2]{};
                for (int k = 0; k < 3; ++k) {
                    const float axis = At<float>(v, 0x100 + i * 12u + k * 4u);
                    d += (Pos(l.e)[k] - Pos(v)[k]) * axis;
                    for (unsigned a = 0; a < 2; ++a) turn[a] += At<float>(l.e, 0x100 + a * 12 + k * 4u) * axis;
                }
                p.in[i] = static_cast<i16>(std::lround(std::clamp(d, -300.0, 300.0) * 100));
                if (from != v) for (int a = 0; a < 2; ++a) p.rot[a * 3 + i] = static_cast<i16>(std::lround(std::clamp(turn[a], -1.0, 1.0) * 32767));
            }
            bool moved = !r.has_pose || p.seat != r.to.seat;
            for (int i = 0; i < 3; ++i) moved |= std::abs(p.pos[i] - r.to.pos[i]) > (l.led ? 2 : Drawn(l.type) ? 10 : 200);
            for (int i = 0; i < 3; ++i) moved |= std::abs(p.in[i] - r.to.in[i]) > 10;   // still climbing in
            for (int i = 0; i < 6; ++i) moved |= l.led && std::abs(p.rot[i] - r.to.rot[i]) > 300;
            if (moved && session::Put(key, kPose, p)) TakePose(r, p);
        }
        if (l.led) PublishBody(l, r, key, now);
        if (now - l.gauge_ms >= 250) {
            l.gauge_ms = now;
            GaugeWire w;
            bool changed = !r.has_gauges;
            for (unsigned i = 0; i < 4; ++i) {
                const Gauge& g = GaugeOf(Life(l.comp), i);
                if (!(g.on & 1) || g.max <= 0 || !std::isfinite(g.value)) continue;
                w.on |= 1 << i;
                w.frac[i] = static_cast<u16>(std::lround(std::clamp(g.value / g.max, 0.0f, 1.0f) * 65535));
                changed |= std::abs(w.frac[i] - r.g.frac[i]) > 330;
            }
            if (const Alert* a = l.camp ? AlertOf(l.cid, l.low) : nullptr) w.alert = static_cast<u8>(std::clamp(a->level, 0, kAlert));
            changed |= w.on != r.g.on || w.alert != r.g.alert;
            if (changed && session::Put(key, kGauges, w)) { r.g = w; r.has_gauges = true; }
        }
    }
    // How it stands and what it holds: only while somebody else is near enough to see it.
    void PublishBody(Local& l, Rec& r, ObjKey key, u64 now) {
        double seen_from = 1e9;
        for (const auto& p : others_) seen_from = std::min(seen_from, Dist(p.data(), Pos(l.e)));
        if (seen_from > kSeen) return;
        if (!l.body && !(l.body = Puppet::Of(l.e))) return;
        std::vector<BodyPose> parts;
        double ms = 0;
        if (l.body->Seen(parts, ms, all_know_parts_)) for (unsigned k = 0; k < kParts; ++k) {
            auto& told = r.limbs[k];
            if (k >= parts.size() || parts[k].cut) {              // rather nothing than a part of it
                if (k < parts.size()) ++counters["poses_too_large"];
                if (!told.empty() && session::Set(key, LimbsField(k), nullptr, 0)) told.Clear();
                continue;
            }
            if (!told.empty() && !Moved(told.last(), parts[k])) continue;
            Bytes b;
            Writer w(b);
            w.U32(Low(ms));
            WriteBody(w, parts[k]);
            counters["pose_bytes"] += static_cast<i64>(b.size());
            if (session::Set(key, LimbsField(k), b)) { told.Push(ms, std::move(parts[k])); ++counters["poses_told"]; }
        }
        if (now - l.limbs_ms >= (seen_from < 60 ? 100u : 250u)) { if (l.body->Watch()) l.limbs_ms = now; }
        if (now - l.arms_ms < 200) return;
        l.arms_ms = now;
        if (auto arms = ArmsOf(l.e); arms != r.arms) {
            Bytes b;
            Writer w(b);
            for (const Arm& a : arms) { w.U16(a.weapon); w.Raw(&a.link, sizeof a.link); w.Raw(a.local, sizeof a.local); }
            if (session::Set(key, kArms, b)) r.arms = std::move(arms);
        }
    }
    // It is down in the table and stands here, or lies here and is dead there: a last hit fells it the way the game does, with the fall
    // and the mission's count.
    void Fell(Local& l, const Rec& r, u8 down, u64 now) {
        if (now - l.try_ms < 2000 || l.tries > 3) return;
        if (l.tries++ == 3) { ++counters["defeat_failed"]; Log("enemies: %s %llx does not fall", TypeName(l.type), static_cast<unsigned long long>(l.id)); return; }
        l.try_ms = now;
        Thaw(l);
        if (down == kAlive && l.led && r.has_pose && Dist(r.life.pos, Pos(l.e)) > 1 && !VehicleOf(l.e)) {
            Transform t = StandAt(r, ms_, l.e);
            for (int i = 0; i < 3; ++i) t.pos[i] = r.life.pos[i];
            Applying a;
            Place(l.e, &t, 0, 0);
        }
        const unsigned want = r.life.defeat <= kRestrained ? r.life.defeat : kDead;   // dying, captured: it is gone
        float lethal = 1e6f;
        for (unsigned i = 0; i < 4; ++i) {
            Gauge& g = GaugeOf(Life(l.comp), i);
            if (!(g.on & 1) || g.max <= 0) continue;
            if (i == want) { g.before = g.value = std::max(g.max * 0.01f, 0.5f); lethal = std::max(lethal, g.max * 4); }
            else if (i < want && g.value <= 0) g.before = g.value = g.max * 0.5f;
        }
        Hit h = r.life.hit.attack || r.life.hit.flags ? r.life.hit : Blank(0, 0);
        h.flags = want == kSleep ? 4 : 0;                         // which gauge it is; the attack's own flags could turn it into something else
        h.attack = 0;
        h.Amounts(want == kDead ? lethal : 0, want == kFaint || want == kSleep ? lethal : 0);
        if (want == kRestrained) EmptyRope(l.comp);
        Give(l.comp, h);
        ++counters["defeats_applied"];
    }

    // Tied up is who has nothing left of that gauge when the next hit is worked off, whatever hit that is.
    static void EmptyRope(u8* comp) { Gauge& g = GaugeOf(Life(comp), kRestrained); g.before = std::max(g.before, 1.0f); g.value = 0; }

    void TellCamp(const Seen& s, bool now = true) {
        const u64 number = Mix(static_cast<u64>(__rdtsc()) ^ static_cast<u64>(session::Self()) << 56);
        Bytes b;
        Writer w(b);
        w.U8(s.what == Seen::revive ? kRevive : kReset);
        w.Raw(&s.camp, sizeof s.camp);
        w.U64(number);
        ++counters[s.what == Seen::revive ? "revives_seen" : "resets_seen"];
        if (!session::Host()) asked_.Add(number, b, NowMs());
        if (now) session::Send(kHost, kEvEnemy, std::move(b));
    }
    void Witness(const Seen& s, u64 now) {
        Local* l = Here(s.id);
        if (!l) return;
        if (s.what == Seen::down) { l->fell = s.type; l->last = Down(*l); l->hit = s.h; l->have_hit = Sane(s.h); return; }
        l->hit_ms = now;
        // What lies in the air or burns hits once a frame, mostly without any damage: a few of those say as much.
        if (s.h.life() == 0 && s.h.faint() == 0 && l->have_hit && l->hit.attack == s.h.attack) {
            if (now - l->touch_ms < 200) return;
            l->touch_ms = now;
        }
        l->hit = s.h;
        l->have_hit = Sane(s.h);
        const Rec* r = Of(s.id);
        if (!r || !l->have_hit || Depth(r->life.defeat) == 3) return;   // who lies there can still be killed, by all together
        if (r->owner == session::Self()) { if (l->frozen) Give(l->comp, s.h); return; }   // it became ours since
        Bytes b;
        Writer w(b);
        w.U8(kHit); w.U64(s.id); w.Raw(&s.h, sizeof s.h);
        session::Send(kHost, kEvEnemy, std::move(b));             // it passes there anyway, and there it is known who has it now
        ++counters["hits_sent"];
    }

    // ---- what others say
    void Hear(const Inbox& in, u64 now) {
        Reader r(in.data);
        const u8 what = r.U8();
        if (what == kHit) {
            const u64 id = r.U64();
            const Hit h = r.Pod<Hit>();
            Rec* rec = Of(id);
            if (!r.ok() || !Sane(h) || !rec || Depth(rec->life.defeat) == 3) return;
            Local* l = Acting() ? Here(id) : nullptr;
            if (rec->owner == session::Self() && l) { Give(l->comp, h); ++counters["hits_taken"]; }
            else if (session::Host() && rec->owner != session::Self()) {
                // Back to who sent it, if it has become theirs since: a copy held the hit back. The other kinds have felt it already.
                if (rec->owner != in.from || rec->st.led) session::Send(rec->owner, kEvEnemy, in.data);
            }
            else if (!session::Host() && rec->owner != session::Self() && now - in.ms < kHitWait) inbox_.push_back(in);
            else ++counters["hits_lost"];
            return;
        }
        if (!session::Host()) return;
        if (what == kDown) {
            const u64 id = r.U64();
            const u32 serial = r.U32();
            const u8 defeat = r.U8();
            const auto pos = r.Pod<std::array<float, 3>>();
            const Hit h = r.Pod<Hit>();
            Rec* rec = Of(id);
            if (!r.ok() || defeat > 6 || !SanePos(pos.data()) || !Sane(h) || !rec || Depth(defeat) <= Depth(rec->life.defeat) || rec->life.serial != serial) return;
            const bool lay = rec->down();
            Seize(id, *rec);
            PutLife(id, *rec, defeat, pos.data(), h);
            // Tied up where he lay: his own game knows best when he is free again.
            if (lay && defeat != kDead && in.from != session::Self() && session::SetOwner(MakeKey(kEnemy, id), in.from)) { rec->owner = in.from; rec->held_ms = now; }
        } else if (what == kAnew) {
            const u64 id = r.U64();
            const u32 serial = r.U32();
            const Rec* rec = Of(id);
            if (!r.ok() || !rec || !rec->down() || rec->life.serial != serial || !rec->has_static || rec->st.full) return;
            session::Remove(MakeKey(kEnemy, id));                 // whoever sees the new one makes it a new row
            recs_.erase(id);
            ++counters["anew"];
        } else if (what == kMadeHere) {
            const auto m = r.Pod<MadeWire>();
            if (r.ok()) HearMade(m, in.from, now);
        } else if (what == kMadeGone) {
            const u64 id = r.U64();
            const Rec* rec = Of(id);
            if (!r.ok() || !made_.count(id) || !rec || rec->owner != in.from || rec->down()) return;
            session::Remove(MakeKey(kEnemy, id));
            recs_.erase(id);
            ForgetMade(id);
            ++counters["made_gone"];
        } else if (what == kPhase) {
            const Guid g = r.Pod<Guid>();
            const auto pos = r.Pod<std::array<float, 3>>();
            const auto last = r.Pod<std::array<float, 3>>();
            const u8 phase = r.U8();
            if (!r.ok() || !g || phase > kAlert || !SanePos(pos.data()) || !SanePos(last.data())) return;
            const u64 id = Name(2, g);
            if (in.from != session::Self() && camps_.size() >= kMostCamps && !camps_.contains(id)) { ++counters["asks_refused"]; return; }
            CampRec& c = CampFor(id, g);
            std::memcpy(c.w.pos, pos.data(), sizeof c.w.pos);
            if (phase == kAlert) std::memcpy(c.w.seen, last.data(), sizeof c.w.seen);
            c.phase[in.from] = phase;
            PutPhase(id, c);
        } else if (what == kRevive || what == kReset) {
            const Guid g = r.Pod<Guid>();
            const u64 number = r.U64();
            const bool did = in.from == session::Self();          // the host's own game has done it already
            if (!r.ok() || !heard_.New(number)) return;
            if (!g && !did) { ++counters["asks_refused"]; return; }   // everybody's camps at one guest's word: no
            if (!(did && what == kRevive) && !IsNew(g, what, in.from)) return;   // the host's own revival was asked about before it was done
            const u64 id = g ? Name(2, g) : kEveryCamp;
            if (!did && camps_.size() >= kMostCamps && !camps_.contains(id)) { ++counters["asks_refused"]; return; }
            CampRec& c = CampFor(id, g);
            if (what == kRevive) {
                ++c.w.revive;
                if (did || (Acting() && DoRevive(g))) c.revive = c.w.revive;   // else its turn comes when the camp is in memory
                c.phase.clear();
                c.w.phase = 0;
                Risen(id, now);
                for (auto& [eid, rec] : recs_) if (rec.down() && rec.st.full && (id == kEveryCamp || rec.st.camp == id)) { Seize(eid, rec); PutLife(eid, rec, kAlive, rec.life.pos, Hit{}); }
            } else {
                ++c.w.reset;
                c.w.reset_by = in.from;
                if (did || (Acting() && DoReset(g))) c.reset = c.w.reset;
            }
            session::Put(MakeKey(kCamp, id), 0, c.w);
        } else if (what == kArea) {
            const Guid g = r.Pod<Guid>();
            const auto pos = r.Pod<std::array<float, 3>>();
            const u16 map = r.U16();
            const bool on = r.U8() != 0;
            if (r.ok() && g && SanePos(pos.data()) && (in.from == session::Self() || bosses_.size() < kMostCamps || bosses_.contains(Name(5, g)))) SetArea(in.from, g, pos.data(), map, on);
        }
    }

    // ---- camps
    static bool HasCamp(const Guid& g, u8** out = nullptr) {
        bool found = false;
        EachCamp([&](u8* info) { if (At<Guid>(info, 0xD0) != g) return false; if (out) *out = info; return found = true; });
        return found;
    }
    static bool DoRevive(const Guid& g) {
        u64 cid = ~0ull;
        u8* info = nullptr;
        if (g) { if (!HasCamp(g, &info)) return false; cid = At<u64>(info, 8); }
        Applying a;
        ReviveCore(cid, &cid);
        return true;
    }
    static bool DoReset(const Guid& g) {
        if (!HasCamp(g)) return false;
        Applying a;
        ResetCamp(&g, 1);
        return true;
    }
    void Risen(u64 camp, u64 now) {
        // give the game time to stand them up before their state is read again
        for (auto& [cid, l] : locals_) if (l.full && (camp == kEveryCamp || l.camp == camp)) { l.quiet_ms = now + 4000; l.zombie_ms = 0; l.fate = {}; l.tries = 0; l.fell = kAlive; }
    }
    CampRec& CampFor(u64 id, const Guid& g) {   // host
        const auto [i, fresh] = camps_.try_emplace(id);
        if (fresh) { i->second.w.guid = g; session::Create(MakeKey(kCamp, id)); }
        return i->second;
    }
    void PutPhase(u64 id, CampRec& c) {   // host
        u8 p = 0;
        for (const auto& [who, x] : c.phase) p = std::max(p, x);
        if (p == kAlert && c.w.phase != kAlert) ++c.w.alarm;
        c.w.phase = p;
        session::Put(MakeKey(kCamp, id), 0, c.w);
    }
    void TellPhase(const Guid& g, const float* pos, const float* seen, u8 phase) {
        Bytes b;
        Writer w(b);
        w.U8(kPhase); w.Raw(&g, sizeof g); w.Raw(pos, 12); w.Raw(seen, 12); w.U8(phase);
        session::Send(kHost, kEvEnemy, std::move(b));
    }
    void Camps(u64 now) {
        if (now < camp_ms_) return;
        camp_ms_ = now + 300;
        // A camp's mood is what its members think, and only games that simulate one of them know.
        std::unordered_set<u64> lead;
        for (const auto& [cid, l] : locals_) if (l.camp && !l.frozen) if (const Rec* r = Of(l.id); r && r->owner == session::Self() && !r->down()) lead.insert(l.camp);
        std::unordered_set<u64> met;
        EachCamp([&](u8* info) {
            u8* body = CampBody(info);
            if (!body) return false;
            const u64 id = CampName(info);
            met.insert(id);
            const Guid g = At<Guid>(info, 0xD0);
            if (const auto c = camps_.find(id); c != camps_.end() && c->second.w.phase == kAlert && c->second.alarm != c->second.w.alarm) {
                c->second.alarm = c->second.w.alarm;
                if (PhaseOf(body) < kAlert) {
                    { Applying a; ForceAlert(&g); }
                    // It says the player of this game was seen. It was somebody else, elsewhere.
                    const float* at = c->second.w.seen;
                    if (at[0] != 0 || at[1] != 0 || at[2] != 0) for (int i = 0; i < 3; ++i) SeenAt(body)[i] = at[i];
                    ++counters["alarms"];
                }
            }
            const int phase = lead.count(id) ? std::clamp(PhaseOf(body), 0, kAlert) : 0;
            const auto told = reported_.find(id);
            if (told == reported_.end() ? !lead.count(id) : told->second == phase) return false;
            reported_[id] = phase;
            float p[3], last[3]{};
            ToFloat(&At<double>(info, 0x10), p);
            if (phase == kAlert) ToFloat(SeenAt(body), last);
            if (!SanePos(last)) std::memset(last, 0, sizeof last);
            TellPhase(g, p, last, static_cast<u8>(phase));
            return false;
        });
        // A camp that left this game's memory has no mood here any more: what was said of it is taken back.
        for (auto& [id, phase] : reported_) if (const auto c = camps_.find(id); phase && !met.count(id) && c != camps_.end()) {
            phase = 0;
            TellPhase(c->second.w.guid, c->second.w.pos, c->second.w.seen, 0);
        }
        for (const u64 id : std::exchange(heal_, {})) {
            Guid g;
            EachCamp([&](u8* info) { if (CampName(info) != id) return false; g = At<Guid>(info, 0xD0); return true; });
            if (g && DoRevive(g)) { Risen(id, now); ++counters["healed"]; }
        }
        for (auto& [id, c] : camps_) {
            // A camp that is not in memory here keeps its turn until it is.
            if (c.revive != c.w.revive && DoRevive(c.w.guid)) { c.revive = c.w.revive; Risen(id, now); if (id == kEveryCamp) healed_.clear(); else healed_.erase(id); ++counters["revives"]; }
            if (c.reset != c.w.reset && c.w.reset - c.reset == 1 && c.w.reset_by == session::Self()) c.reset = c.w.reset;   // this game's own, done when it asked
            if (c.reset != c.w.reset && c.w.guid && DoReset(c.w.guid)) { c.reset = c.w.reset; ++counters["resets"]; }
        }
    }

    // ---- boss areas
    void SetArea(PlayerId who, const Guid& g, const float* pos, u16 map, bool on) {   // host
        const u64 id = Name(5, g);
        const auto [i, fresh] = bosses_.try_emplace(id);
        BossRec& b = i->second;
        if (fresh) session::Create(MakeKey(kBoss, id));
        const bool was = !b.in.empty();
        if (on) b.in[who] = true; else b.in.erase(who);
        b.w.area = g;
        std::memcpy(b.w.pos, pos, sizeof b.w.pos);
        b.w.map = map;
        b.w.active = !b.in.empty();
        if (b.w.active && !was) {
            ++b.w.serial;
            // The boss of the last time is not the boss of this time, nor are its wounds.
            if (Of(id)) { session::Remove(MakeKey(kEnemy, id)); recs_.erase(id); }
        }
        session::Put(MakeKey(kBoss, id), 0, b.w);
    }
    void Bosses(u64 now) {
        if (now < boss_ms_) return;
        boss_ms_ = now + 250;
        u8* a = ActiveArea();
        const Guid is = a ? AreaGuid(a) : Guid{};
        if (is != area_told_ || std::exchange(area_again_, false)) {   // while this game was loading the host may have counted it out
            for (const bool on : {false, true}) {
                const Guid g = on ? is : area_told_;
                if (!g || (!on && g == is)) continue;
                float p[3]{};
                EachArea([&](u8* t) { if (AreaGuid(t) != g) return false; ToFloat(AreaPos(t), p); return true; });
                Bytes b;
                Writer w(b);
                w.U8(kArea); w.Raw(&g, sizeof g); w.Raw(p, sizeof p); w.U16(g_world.area); w.U8(on);
                session::Send(kHost, kEvEnemy, std::move(b));
            }
            area_told_ = is;
        }
        for (auto& [id, b] : bosses_) {
            if (!b.w.active) continue;
            if (is == b.w.area) { b.done = b.w.serial; b.last_ms = now; continue; }
            // It ran here and is over here, but not for the others: once more, unless it is over because the boss is dead.
            const Rec* boss = Of(id);
            if (b.done == b.w.serial && (!boss || boss->down() || now - b.last_ms < kAreaAgain)) continue;
            if (is || g_world.phase != Phase::world || g_world.bit(10) || g_world.bit(41) || b.w.map != g_world.area || Dist(b.w.pos, g_world.pos) > 150) continue;   // 10: in the Seam, 41: dying
            b.done = b.w.serial;
            b.last_ms = now;
            Applying ap;
            StartArea(&b.w.area);
            ++counters["areas_started"];
        }
    }

    // ---- who has what
    void PublishView(u64 now) {
        std::vector<u64> all;
        for (auto& [cid, l] : locals_) {
            if (!l.awake || now - l.bound_ms < kSettle || !Ready(l)) continue;   // the game has run since the last look
            const bool down = Down(l) != kAlive;
            if (down && !l.full && !Of(l.id)) continue;           // a dead BT nobody asked about
            const Rec* r = Of(l.id);
            const u8* v = VehicleOf(l.e);
            const bool sits = v && r && r->to.seat == kDrives && Drives(l.e, v) && VehicleName(v) == r->to.ride;
            const u16 bits = static_cast<u16>((sits ? kSits : 0) | (l.at_me || (now - l.hit_ms < 10000 && l.hit_ms) ? kEngaged : 0) | (l.noticed ? kNoticed : 0) | (down ? kDownHere : 0) | (l.full ? 0 : kPlain)
                | std::min(15, static_cast<int>(std::min(Dist(Pos(l.e), g_world.pos), 1000.0) / 12)) << kFarShift);
            all.push_back(l.id | static_cast<u64>(bits) << 55);
        }
        std::sort(all.begin(), all.end(), [](u64 a, u64 b) { return ViewId(a) < ViewId(b); });
        if (all.size() > kViewFields * kPerView) all.resize(kViewFields * kPerView);
        for (unsigned f = 0; f < kViewFields; ++f) {
            const std::size_t a = std::min<std::size_t>(all.size(), f * kPerView), n = std::min<std::size_t>(all.size() - a, kPerView);
            session::Set(MakeKey(kEnemyView, MadeId(session::Self(), 0)), f, all.data() + a, n * 8);
        }
        auto& own = views_[session::Self()];
        own.clear();
        for (const u64 e : all) own[ViewId(e)] = ViewBits(e);
        if (now >= parts_ms_) { parts_ms_ = now + 5000; session::Send(kEverybody, kEvParts, Bytes{1}); }
        const auto players = session::Players();
        std::erase_if(knows_parts_, [&](PlayerId p) { return std::find(players.begin(), players.end(), p) == players.end(); });   // he may come back with another version
        all_know_parts_ = std::all_of(players.begin(), players.end(), [&](PlayerId p) { return p == session::Self() || knows_parts_.count(p); });
        others_near_ = false;
        others_.clear();
        with_me_ = {session::Self()};
        for (const auto& u : session::All(kPresence)) {
            PresenceWire w;
            if (MadeBy(u.key) == session::Self() || u.data.empty() || !Load(u.data[0], w) || w.area != g_world.area) continue;
            others_.push_back({w.pos[0], w.pos[1], w.pos[2]});
            with_me_.insert(MadeBy(u.key));
            others_near_ |= Dist(w.pos, g_world.pos) < 500;
        }
    }
    void Decide(u64 now) {
        struct There { std::array<double, 3> pos; u16 area; bool dead; };
        std::map<PlayerId, There> there;
        // Whose line is down keeps the place and all objects for a while, but nobody simulates anything there.
        std::unordered_set<PlayerId> here;
        for (const auto& u : session::All(kPlayers)) if (u.data.size() > kPfState && !u.data[kPfState].empty() && u.data[kPfState][0] == static_cast<u8>(PlayerState::here)) here.insert(static_cast<PlayerId>(u.id()));
        for (const auto& u : session::All(kPresence)) {
            if (!here.count(MadeBy(u.key))) continue;
            PresenceWire w;
            if (u.data.empty() || !Load(u.data[0], w) || !(w.flags & 1) || w.phase == static_cast<u8>(Phase::loading)) continue;
            there[MadeBy(u.key)] = {{w.pos[0], w.pos[1], w.pos[2]}, w.area, w.phase == static_cast<u8>(Phase::dead)};
        }
        Orders(now);
        std::unordered_map<u64, std::vector<std::pair<PlayerId, u16>>> seen;
        for (const auto& [p, v] : views_) if (there.count(p)) for (const auto& [id, bits] : v) seen[id].push_back({p, bits});

        for (const auto& [id, by] : seen) {
            if (Of(id) || recs_.size() >= 4000) continue;
            // The nearest. But who has it dead comes first: it fell before it had a name here, and death wins. (A BT's body tells nothing:
            // the next one bears the same name.)
            PlayerId owner = kNobody;
            int best = 99;
            for (const auto& [p, bits] : by) {
                if ((now < own_eyes_ms_ && p != session::Self()) || ((bits & kDownHere) && (bits & kPlain))) continue;
                const int d = bits & kDownHere ? -1 : bits >> kFarShift;
                if (d < best) { best = d; owner = p; }
            }
            if (owner == kNobody || !session::Create(MakeKey(kEnemy, id), owner)) continue;
            Rec& r = recs_[id];
            r.birth = ++births_;
            r.owner = owner;
            r.held_ms = now;
        }
        drivers_.clear();
        for (const auto& [id, r] : recs_) if (r.has_pose && r.to.seat == kDrives && !r.down()) drivers_[r.to.ride] = {0, r.owner};
        // Nobody at the wheel: then the others go with one of them, always the same one.
        for (const auto& [id, r] : recs_) if (r.has_pose && r.to.seat == kRides && !r.down()) {
            const auto [lead, first] = drivers_.try_emplace(r.to.ride, id, r.owner);
            if (!first && id < lead->second.first) lead->second = {id, r.owner};
        }
        for (auto i = recs_.begin(); i != recs_.end();) {
            Rec& r = i->second;
            const auto s = seen.find(i->first);
            if (s != seen.end() || !r.seen_ms) r.seen_ms = now;
            const u64 idle = now - r.seen_ms;
            const bool boss = r.has_static && Unique(r.st.type);
            const bool made = made_.count(i->first) != 0;
            if (made ? idle > (r.down() ? 60000 : kForgetMade) : r.down() ? r.has_static && !r.st.full && idle > 60000 && (boss || now - r.down_ms > kForgetBt) : idle > (boss ? kForgetBoss : kForgetIdle)) {
                session::Remove(MakeKey(kEnemy, i->first));
                ForgetMade(i->first);
                i = recs_.erase(i);
                continue;
            }
            if (s != seen.end()) Assign(i->first, r, s->second, there, now);
            else if (!there.count(r.owner)) Seize(i->first, r);   // gone or loading, and nobody else sees it
            ++i;
        }
        for (auto i = made_.begin(); i != made_.end();) { const auto m = i++; if (!Of(m->first) && now - m->second.ms > 15000) ForgetMade(m->first); }
        for (auto& [id, c] : camps_) {
            const std::size_t n = c.phase.size();
            std::erase_if(c.phase, [&](const auto& x) { return !there.count(x.first); });
            if (c.phase.size() != n) PutPhase(id, c);
        }
        for (auto& [id, b] : bosses_) {
            const std::size_t n = b.in.size();
            std::erase_if(b.in, [&](const auto& x) { return !there.count(x.first); });
            if (n && b.in.empty()) { b.w.active = 0; session::Put(MakeKey(kBoss, id), 0, b.w); }
        }
        const std::unique_lock l(g_near_mutex, std::try_to_lock);
        if (!l) return;                                           // the network asks: in half a second again
        g_player_at.clear();
        for (const auto& [p, t] : there) { g_player_at[p].area = t.area; ToFloat(t.pos.data(), g_player_at[p].pos); }
        g_enemy_at.clear();
        for (const auto& [id, r] : recs_) {
            const auto o = there.find(r.owner);              // it stands where its owner is
            if (!r.has_pose || o == there.end()) continue;
            Spot& s = g_enemy_at[id];
            s.area = o->second.area;
            for (int i = 0; i < 3; ++i) s.pos[i] = r.to.pos[i] / 100.0f;
        }
    }
    // The newest of the orders in progress: from the campaign's rows (campaign_missions.hpp, MissionWire: how far it is stands at byte 10).
    void Orders(u64 now) {
        std::map<u64, u64> orders;
        u64 newest = 0;
        for (const auto& u : session::All(kMission)) {
            const u16 run = !u.data.empty() && u.data[0].size() >= 12 ? At<u16>(u.data[0].data(), 10) : u16{0};
            if (run != 20 && run != 90 && run != 100) continue;
            const auto was = orders_.find(u.id());
            newest = std::max(newest, orders[u.id()] = was == orders_.end() ? now : was->second);
        }
        orders_.swap(orders);
        g_order_ms = newest;
    }
    template <class There> void Assign(u64 id, Rec& r, const std::vector<std::pair<PlayerId, u16>>& by, const There& there, u64 now) {
        const auto cur = std::find_if(by.begin(), by.end(), [&](const auto& x) { return x.first == r.owner; });
        const bool have = cur != by.end();
        if (r.life.defeat == kDead || (r.down() && have)) return;
        // A quiet camp is judged from its middle, so that a patrol is not cut in two by whoever stands nearer to one of them.
        double at[3] = {r.to.pos[0] / 100.0, r.to.pos[1] / 100.0, r.to.pos[2] / 100.0};
        if (const auto c = camps_.find(r.st.camp); r.st.camp && c != camps_.end() && c->second.w.phase < 2) for (int i = 0; i < 3; ++i) at[i] = c->second.w.pos[i];
        const auto dist = [&](PlayerId p) { return r.has_pose ? Dist(there.at(p).pos.data(), at) : 0.0; };
        // Handing over: the best of those in whose game it stands.
        const auto best = [&](auto ok) {
            PlayerId b = kNobody;
            double bd = 1e18;
            for (const auto& [p, bits] : by) if (p != r.owner && ok(p, bits)) if (const double d = dist(p); d < bd) { bd = d; b = p; }
            return b;
        };
        const auto up = [](u16 bits) { return !(bits & kDownHere); };
        // Its owner has it down: his word on that comes behind his view. Given away now, it would be refused.
        if (!have || up(cur->second) || r.down()) r.news_ms = 0;
        else if (!r.news_ms) r.news_ms = now;
        if (r.news_ms && now - r.news_ms < 2000) return;
        // A driver only to whom he sits in it as well: with the others he would stand beside it, and the vehicle would stay there.
        const auto fit = [&](u16 bits) { return up(bits) && (r.to.seat != kDrives || (bits & kSits)); };
        PlayerId to = kNobody;
        if (!have || !up(cur->second)) {
            to = best([&](PlayerId, u16 bits) { return fit(bits); });
            if (to == kNobody) to = best([&](PlayerId, u16 bits) { return r.down() || up(bits); });
        }
        else if (!r.has_static || (!r.st.led && !Drawn(r.st.type))) return;   // these think in every game: no reason to move them
        else if (Helper(r.st.type)) return;                       // his player's, as long as his game has him
        else if (r.st.led && Boss(r.st.type)) {
            // A boss fights the player whose game leads it. Everybody around it has his turn.
            std::vector<Turn> all;
            for (const auto& [p, bits] : by) {
                const auto was = r.led.find(p);
                all.push_back({p, up(bits) && !there.at(p).dead, (bits & kEngaged) != 0, (bits >> kFarShift) * 12.0, was == r.led.end() ? 0 : was->second});
            }
            to = NextTurn(all, r.owner, now - r.held_ms);
        }
        else if (const auto lead = drivers_.find(r.to.ride); r.has_pose && r.to.seat == kRides && lead != drivers_.end() && lead->second.first != id) {
            // A driver waits for the others of his game to get in: a crew in two hands never leaves, and its vehicle shoots in both games.
            to = best([&](PlayerId p, u16 bits) { return p == lead->second.second && up(bits); });
        }
        else {
            const u64 held = now - r.held_ms;
            const double d = dist(r.owner);
            const bool fights = cur->second & kEngaged;
            if (!kTurnsAtOnce) {
                const bool sees = cur->second & kNoticed;
                if (Leaves(Drawn(r.st.type), fights, sees, held)) to = best([&](PlayerId, u16 bits) { return fit(bits) && (bits & kEngaged); });
                if (to == kNobody && Leaves(false, fights, sees, held)) to = best([&](PlayerId p, u16 bits) { return fit(bits) && ((bits & (kEngaged | kNoticed)) || (dist(p) < 8 && d > 12)); });
                if (to == kNobody && (fights || sees)) to = best([&](PlayerId p, u16 bits) { return fit(bits) && (bits & kEngaged) && ClearlyNearer(d, dist(p), held); });
            } else if (Drawn(r.st.type)) {
                if (Leaves(true, fights, false, held)) to = best([&](PlayerId, u16 bits) { return fit(bits) && (bits & kEngaged); });
            } else {
                std::vector<Aim> all;
                const double here[3] = {r.to.pos[0] / 100.0, r.to.pos[1] / 100.0, r.to.pos[2] / 100.0};   // he himself, not his camp
                if (r.has_pose) for (const auto& [p, bits] : by)
                    all.push_back({p, (p == r.owner ? up(bits) : fit(bits)) && !there.at(p).dead, (bits & kEngaged) != 0, (bits & kNoticed) != 0, Dist(there.at(p).pos.data(), here)});
                to = TurnsTo(all, r.owner, r.has_gauges ? r.g.alert : 0, held);
            }
            if (to == kNobody && held > 10000 && !fights && !(kTurnsAtOnce && r.has_gauges && r.g.alert >= kWary)) to = best([&](PlayerId p, u16 bits) { return fit(bits) && dist(p) + 15 < d; });
        }
        if (to == kNobody || !session::SetOwner(MakeKey(kEnemy, id), to)) return;
        r.led[r.owner] = now;
        r.owner = to;
        r.held_ms = now;
        ++counters["handovers"];
    }

    // ---- for the pipe
    u64 Find(const std::string& s) {
        if (s != "near") return std::strtoull(s.c_str(), nullptr, 16);
        u64 best = 0;
        double bd = 1e18;
        for (auto& [cid, l] : locals_) if (Ready(l) && Down(l) == kAlive) if (const double d = Dist(Pos(l.e), g_world.pos); d < bd) { bd = d; best = l.id; }
        return best;
    }
    bool FindCamp(const std::string& s, Guid& g) {
        const u64 want = s == "near" ? 0 : std::strtoull(s.c_str(), nullptr, 16);
        double bd = 1e18;
        EachCamp([&](u8* info) {
            const double d = want ? (CampName(info) == want ? 0 : 1e18) : Dist(&At<double>(info, 0x10), g_world.pos);
            if (d < bd) { bd = d; g = At<Guid>(info, 0xD0); }
            return false;
        });
        return static_cast<bool>(g);
    }
    u64 Hash(int& alive, int& down) const {
        u64 h = 0xcbf29ce484222325ull;
        std::map<u64, const Rec*> v;
        for (const auto& [id, r] : recs_) v[id] = &r;
        for (const auto& [id, r] : v) {
            ++(r->down() ? down : alive);
            h = Fnv(&id, 8, h); h = Fnv(&r->owner, 1, h); h = Fnv(&r->life.serial, 4, h); h = Fnv(&r->life.defeat, 1, h);
        }
        for (const auto& [id, c] : camps_) { h = Fnv(&id, 8, h); h = Fnv(&c.w.phase, sizeof c.w - offsetof(CampWire, phase), h); }
        for (const auto& [id, m] : made_) { h = Fnv(&id, 8, h); h = Fnv(&m.w, sizeof m.w, h); h = Fnv(m.claims.data(), m.claims.size() * sizeof(Claim), h); }
        for (const auto& [id, b] : bosses_) { h = Fnv(&id, 8, h); h = Fnv(&b.w.active, sizeof b.w - offsetof(BossWire, active), h); }
        return h;
    }

    std::unordered_map<u64, Rec> recs_;
    std::unordered_map<u64, std::pair<u64, PlayerId>> drivers_;       // host: vehicle -> the rider who leads instead of a driver (0: there is one), and who has him
    std::map<u64, CampRec> camps_;
    std::map<u64, BossRec> bosses_;
    std::map<u64, MadeRec> made_;                 // those made in the middle of play, by their name as an enemy
    std::map<u64, Copied> copies_;                // of them, the ones that others' games made and this one after them
    std::map<Guid, u64> told_;                    // this game's own, and when the host was told
    std::unordered_set<PlayerId> with_me_;        // who is in this game's area
    Setups setups_;
    std::map<PlayerId, std::map<u64, u16>> views_;
    std::unordered_map<u64, Local> locals_;       // by ContentID
    std::unordered_map<u64, u64> by_id_;
    std::unordered_set<u64> ambiguous_;
    std::unordered_map<u64, int> reported_;       // camp phases as told to the host
    std::vector<Inbox> inbox_;
    Asked asked_;                                 // what this game asked the host for its camps
    Heard heard_;                                 // host: the numbers of those that came
    std::unordered_map<u64, std::pair<u8*, u8*>> owed_;   // by ContentID: the entity of a brain still off, and its walker
    std::unordered_map<u64, u64> healed_;         // camps stood up once more in this world, and when
    std::unordered_map<u64, Local> fallen_;       // dead here and the body gone, before everybody knew: only its numbers are of use
    std::map<u64, u64> orders_;                   // host: the orders in progress, and since when
    std::unordered_set<u64> buried_;              // dead here, and the body is gone: the next of that name is another one
    std::vector<u64> heal_;
    Guid area_told_;
    std::vector<std::array<double, 3>> others_;   // where the other players in this area are
    u32 serial_ = 0, births_ = 0;
    double ms_ = 0;                               // the session's clock, once a frame
    std::chrono::steady_clock::time_point lap_;
    double slowest_ms_ = 0;
    const char* slowest_ = "";
    std::atomic<i64> spent_{0};                   // what this costs the game's frame, for the counters
    int frames_ = 0;
    int drive_ = 1;                               // 0 off, 1 as needed, 2 always the heavy call
    float dt_ = 0;
    std::unordered_set<PlayerId> knows_parts_;    // who said that he knows of bodies in parts
    u64 parts_ms_ = 0;
    bool all_know_parts_ = false;
    bool was_acting_ = false, marks_dirty_ = false, others_near_ = false, gap_load_ = false;
    bool fresh_ = true;                           // the world was loaded from a save and not acted in yet
    bool area_again_ = false;
    u64 scan_ms_ = 0, view_ms_ = 0, decide_ms_ = 0, camp_ms_ = 0, boss_ms_ = 0, own_eyes_ms_ = 0;
} g_enemies;

std::string Enemies::Command(const std::vector<std::string>& a) {
    const std::string cmd = a.empty() ? "state" : a[0], arg = a.size() > 1 ? a[1] : "near";
    if (cmd == "state" || cmd == "hash") {
        int alive = 0, down = 0;
        const u64 h = Hash(alive, down);
        Json j;
        j.Raw("hash", Hex(h)).Int("alive", alive).Int("defeated", down).Int("camps", static_cast<i64>(camps_.size()));
        if (cmd == "hash") return Ok(j.Fields());
        int mine = 0, frozen = 0, foreign = 0, zombies = 0;
        std::map<std::string, int> kinds;
        for (const auto& [cid, l] : locals_) {
            const Rec* r = Of(l.id);
            mine += r && r->owner == session::Self(); frozen += l.frozen; foreign += l.foreign; zombies += l.zombie;
            ++kinds[TypeName(l.type)];
        }
        Json k;
        for (const auto& [n, c] : kinds) k.Int(n.c_str(), c);
        std::string alarms = "[", areas = "[";
        for (const auto& [id, c] : camps_) if (c.w.phase) alarms += (alarms.size() > 1 ? "," : "") + Json().Raw("camp", Hex(id)).Int("phase", c.w.phase).Object();
        for (const auto& [id, b] : bosses_) if (b.w.active) areas += (areas.size() > 1 ? "," : "") + Json().Raw("area", Hex(id)).Int("players", static_cast<i64>(b.in.size())).Object();
        j.Bool("acting", Acting()).Int("here", static_cast<i64>(locals_.size())).Int("mine", mine).Int("frozen", frozen).Int("foreign", foreign).Int("zombies", zombies)
            .Int("ambiguous", static_cast<i64>(ambiguous_.size())).Raw("kinds", k.Object()).Str("slowest", Fmt("%s %.1f ms", slowest_, slowest_ms_)).Raw("alarms", alarms + "]").Raw("areas", areas + "]");
        return Ok(j.Fields());
    }
    if (cmd == "objects") {               // the table alone, whether or not anything of it is here
        std::map<u64, const Rec*> v;
        for (const auto& [id, r] : recs_) v[id] = &r;
        return Ok("\"objects\":" + JsonList(v, [](const auto& x) {
            const Rec& r = *x.second;
            return Json().Raw("id", Hex(x.first)).Str("type", TypeName(r.st.type)).Int("owner", r.owner).Int("defeat", r.down() ? r.life.defeat : -1).Int("serial", r.life.serial)
                .Num("life", r.has_gauges ? r.g.frac[0] / 65535.0 : -1).Num("x", r.to.pos[0] / 100.0, 1).Num("y", r.to.pos[1] / 100.0, 1).Num("z", r.to.pos[2] / 100.0, 1).Object();
        }));
    }
    if (cmd == "made")
        return Ok("\"made\":" + JsonList(made_, [&](const auto& x) {
            const MadeRec& m = x.second;
            const auto c = copies_.find(x.first);
            const u8* own = OwnBody(m);
            return Json().Raw("id", Hex(x.first)).Str("type", TypeName(m.w.type)).Int("by", m.w.by).Str("setup", Str(m.w.setup)).Str("body", Str(own ? At<Guid>(own, 0x10) : m.w.body)).Int("claims", static_cast<i64>(m.claims.size()))
                .Int("copy", c == copies_.end() ? -1 : c->second.tries).Bool("here", by_id_.count(x.first) != 0).Object();
        }));
    if (cmd == "drive" && a.size() > 1) {
        drive_ = arg == "off" ? 0 : arg == "place" ? 2 : 1;
        if (arg == "set") for (auto& [cid, l] : locals_) l.heavy = false;
        return Ok(Json().Int("drive", drive_).Fields());
    }
    if (!g_world.in) return Fail("no world");
    if (cmd == "near") {
        const double within = a.size() > 1 ? std::atof(a[1].c_str()) : 150;
        std::vector<std::pair<double, const Local*>> v;
        for (auto& [cid, l] : locals_) if (Ready(l)) if (const double d = Dist(Pos(l.e), g_world.pos); d <= within) v.push_back({d, &l});
        std::sort(v.begin(), v.end());
        if (v.size() > 40) v.resize(40);
        return Ok(Json().Num("ms", ms_, 0).Fields() + ",\"enemies\":" + JsonList(v, [&](const auto& x) {
            const Local& l = *x.second;
            const Rec* r = Of(l.id);
            const Gauge& g = GaugeOf(Life(l.comp), 0);
            const u8 d = Down(l);
            Json j;
            j.Raw("id", Hex(l.id)).Raw("cid", Hex(l.cid)).Str("type", TypeName(l.type)).Num("dist", x.first, 1).Int("owner", r ? r->owner : -1).Bool("full", l.full).Bool("led", l.led).Bool("frozen", l.frozen).Bool("awake", l.awake)
                .Num("life", g.value, 1).Num("max", g.max, 1).Int("defeat", d == kAlive ? -1 : d).Int("table", r && r->down() ? r->life.defeat : -1);
            if (const Alert* a = l.camp ? AlertOf(l.cid, l.low) : nullptr) j.Int("alert", a->level).Num("sure", a->sure, 0);
            if (l.camp) j.Raw("camp", Hex(l.camp));
            j.Num("x", Pos(l.e)[0]).Num("y", Pos(l.e)[1]).Num("z", Pos(l.e)[2]).Num("yaw", std::atan2(Forward(l.e)[1], Forward(l.e)[0]), 3).Str("guid", Str(l.guid)).Int("name", l.hash);
            if (const auto at = LimbsAt(l.e); !at.empty()) j.Raw("limbs", JsonList(at, [](float f) { return Fmt("%.3f", f); }));
            if (r && r->has_pose) { const double t[3] = {r->to.pos[0] / 100.0, r->to.pos[1] / 100.0, r->to.pos[2] / 100.0}; const u8* v = r->to.seat == kDrives ? VehicleBy(r->to.ride) : nullptr; j.Num("off", Dist(t, Pos(v ? v : l.e))).Int("seat", r->to.seat).Bool("sits", VehicleOf(l.e)); }
            if (r && r->to.seat) j.Raw("ride", Hex(r->to.ride)).Bool("ride_here", VehicleBy(r->to.ride));
            if (const u8* v = VehicleOf(l.e)) j.Raw("in", Hex(VehicleName(v)));
            return j.Object();
        }));
    }
    if (cmd == "bodies") {                // also who lies there or sleeps, and has none of the parts `near` asks for
        const double within = a.size() > 1 ? std::atof(a[1].c_str()) : 150;
        std::vector<const Local*> v;
        for (const auto& [cid, l] : locals_) if (Lives(l.e, cid) && Dist(Pos(l.e), g_world.pos) <= within) v.push_back(&l);
        return Ok("\"bodies\":" + JsonList(v, [&](const Local* l) {
            const Rec* r = Of(l->id);
            return Json().Raw("id", Hex(l->id)).Str("type", TypeName(l->type)).Raw("flags", Hex(Flags(l->e))).Bool("awake", Awake(l->e)).Int("last", l->last == kAlive ? -1 : l->last).Int("table", r && r->down() ? r->life.defeat : -1)
                .Num("dist", Dist(Pos(l->e), g_world.pos), 1).Num("x", Pos(l->e)[0], 1).Num("y", Pos(l->e)[1], 1).Num("z", Pos(l->e)[2], 1).Object();
        }));
    }
    if (cmd == "camps") {
        std::string s = "[";
        EachCamp([&](u8* info) {
            const u64 id = CampName(info);
            const auto c = camps_.find(id);
            Json j;
            j.Raw("id", Hex(id)).Num("dist", Dist(&At<double>(info, 0x10), g_world.pos), 0).Int("phase", CampBody(info) ? PhaseOf(CampBody(info)) : -1).Int("table", c == camps_.end() ? -1 : c->second.w.phase);
            s += (s.size() > 1 ? "," : "") + j.Object();
            return false;
        });
        return Ok("\"camps\":" + s + "]");
    }
    if (cmd == "territories") {
        std::vector<std::pair<double, u8*>> v;
        EachArea([&](u8* t) { v.push_back({Dist(AreaPos(t), g_world.pos), t}); return false; });
        std::sort(v.begin(), v.end());
        if (v.size() > 20) v.resize(20);
        std::vector<const Local*> bosses;                         // however far away: one that is not where it should be is what is looked for
        for (auto& [cid, l] : locals_) if (l.type == 5) bosses.push_back(&l);
        return Ok("\"territories\":" + JsonList(v, [](const auto& x) {
            u8* t = x.second;
            return Json().Raw("id", Hex(Name(5, AreaGuid(t)))).Num("dist", x.first, 0).Bool("active", t == ActiveArea()).Int("living", At<i32>(t, 0x140)).Int("made", At<i32>(t, 0x150))
                .Bool("fight", At<u8>(t, 0x17F)).Bool("ending", At<u8>(t, 0x17C)).Bool("by_place", At<u8>(t, 0x185)).Object();
        }) + ",\"bosses\":" + JsonList(bosses, [&](const Local* l) {
            const double* p = Pos(l->e);
            return Json().Raw("id", Hex(l->id)).Str("x", Fmt("%.1f", p[0])).Str("y", Fmt("%.1f", p[1])).Str("z", Fmt("%.1f", p[2])).Str("dist", Fmt("%.0f", Dist(p, g_world.pos))).Object();
        }));
    }
    if (cmd == "boss") {
        const u64 want = arg == "near" ? 0 : std::strtoull(arg.c_str(), nullptr, 16);
        u8* best = nullptr;
        EachArea([&](u8* t) {
            if (want ? Name(5, AreaGuid(t)) == want : !best || Dist(AreaPos(t), g_world.pos) < Dist(AreaPos(best), g_world.pos)) best = t;
            return false;
        });
        if (!best) return Fail("no such territory");
        if (ActiveArea()) return Fail("an area is active");
        StartArea(&AreaGuid(best));
        return ActiveArea() ? Ok(Json().Raw("area", Hex(Name(5, AreaGuid(best)))).Fields()) : Fail("the game did not start it");
    }
    if (cmd == "alert" || cmd == "reset" || cmd == "revive") {
        Guid g;
        u8* info = nullptr;
        if (arg == "all" && cmd == "revive") { ReviveAll(); return Ok(); }
        if (!FindCamp(arg, g) || !HasCamp(g, &info)) return Fail("no such camp");
        u64 cid = At<u64>(info, 8);
        if (cmd == "alert") { if (!CampBody(info)) return Fail("the camp is not in memory"); ForceAlert(&g); }
        else if (cmd == "reset") ResetCamp(&g, 1);
        else ReviveCore(cid, &cid);
        return Ok(Json().Raw("camp", Hex(CampName(info))).Fields());
    }
    if (cmd == "hit" || cmd == "kill" || cmd == "own" || cmd == "freeze" || cmd == "tie") {
        const u64 id = Find(arg);
        Local* l = Here(id);
        Rec* r = Of(id);
        const Json j = Json().Raw("id", Hex(id));
        if (cmd == "own") {
            if (!session::Host() || !r || a.size() < 3) return Fail("own <id> <player>, on the host, of an enemy in the table");
            const PlayerId to = static_cast<PlayerId>(std::atoi(a[2].c_str()));
            if (!session::SetOwner(MakeKey(kEnemy, id), to)) return Fail("refused");
            r->owner = to;
            r->held_ms = NowMs();
            return Ok(j.Fields());
        }
        if (!l) return Fail("it is not here");
        if (cmd == "freeze") {            // the brain alone, for a look without a session
            if (!l->led) return Fail("this kind has no switch");
            const bool on = a.size() < 3 || a[2] != "0";
            Switch(l->e, !on);
            return Ok(j.Fields());
        }
        if (cmd == "tie") {               // as the rope does in the end
            if (!(GaugeOf(Life(l->comp), kRestrained).on & 1)) return Fail("this kind cannot be tied up");
            EmptyRope(l->comp);
            Give(l->comp, Blank(0, 0));
            return Ok(j.Fields());
        }
        const bool faint = a.size() > 2 && a.back() == "faint";
        if (cmd == "kill") Strike(l->comp, 1e6f, faint);
        else Strike(l->comp, a.size() > 2 ? static_cast<float>(std::atof(a[2].c_str())) : 10.0f, faint);
        return Ok(j.Fields());
    }
    return Fail("state | hash | objects | made | near [m] | bodies [m] | camps | territories | hit <id> <damage> [faint] | kill <id> [faint] | tie <id> | alert, reset, revive <camp> | boss <territory> | own <id> <player> | freeze <id> 0|1 | drive set|place|off");
}
}  // namespace

u64 enemies::Mine(u64 cid) { return g_enemies.Mine(cid); }
u64 enemies::Lately(u64 cid) { return g_enemies.Lately(cid); }
bool enemies::Theirs(const u8* e) { return IsStill(e); }
std::string enemies::Why(u64 cid) { return g_enemies.Why(cid); }
u8* enemies::Whoever(u64 id) { return g_enemies.Whoever(id); }
bool enemies::Of(u64 id, PlayerId player) { return g_enemies.Of(id, player); }
u8* enemies::Copy(u64 id) { return g_enemies.Copy(id); }
} // namespace st2
