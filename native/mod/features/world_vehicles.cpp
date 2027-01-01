// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Vehicles: bikes, trucks, coffin boards. docs/re/world.md 5.
//
// A vehicle is one row, made by the host. The row's owner is the player who drives it, otherwise the host: only the owner tells where it
// is and how it does. Everybody else moves the own copy: in the vehicle's own update, by position and speed of the physics body, so it
// still hits things and carries its load. The host gives the seat; who comes second gets off the way the game takes a player off.
// Rows are matched to this game's vehicles by the level's locator, by the number the host's save gave them (everybody loaded that save),
// or, for a new one, by the player and count of who built it. A row that nothing here matches is spawned.
// The seat beside the driver of a truck is given by the host too, as an object of its own: ride.hpp.
// Vehicles of enemies (origin 3, or a driver who is not a player) belong to the enemies.
#include <array>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "../transfer.hpp"
#include "cargo.hpp"
#include "ride.hpp"
#include "ride_engine.hpp"
#include "rate.hpp"
#include "world_common.hpp"
#include "vehicle_garage.hpp"
#include "vehicle_lock.hpp"
#include "vehicle_rules.hpp"
#include "world_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;

bind::Var<u8*> Mgr{"vehicles", "VehicleManagerPtr"};
bind::Var<u8> EmptyString{"vehicles", "EmptyStringText"};
bind::Var<u8*> Resources{"vehicles", "VehicleResourceTablePtr"};
bind::Fn<void(u8* mgr, const void* record)> QueueSpawn{"vehicles", "Vehicle_QueueSpawn"};
bind::Fn<u64(u8* mgr, u8* reader)> LoadSave{"vehicles", "Vehicle_LoadSave"};
bind::Fn<u64(u8* mgr, u8* writer)> WriteSave{"vehicles", "Vehicle_WriteSave"};
bind::Fn<void(void* system, ride::PlayerRecord* record)> PlayerWriteSave{"vehicles", "Player_WriteSave"}, PlayerLoadSave{"vehicles", "Player_LoadSave"};
bind::Fn<u8*(u8* mgr, int kind)> PickEviction{"vehicles", "Vehicle_PickEviction"};
bind::Fn<void(u8* own, u8* v, u8 quiet)> KeepOwn{"vehicles", "Vehicle_KeepOwn"};
bind::Fn<void(u8* v, float dt)> UpdateInput{"vehicles", "Vehicle_UpdateInput"};
bind::Fn<void(u8* v, const void* transform, u32 flags, i16 area)> RequestTeleport{"vehicles", "Vehicle_RequestTeleport"};
bind::Fn<void(u8* body, const void* transform, const float* velocity, const float* spin)> SetBody{"vehicles", "PhysicsBody_SetTransform"};
bind::Fn<u8(u8* player, u8* v)> CanRide{"vehicles", "Player_CanRideVehicle"};
bind::Fn<void()> RideOff{"vehicles", "RideOffVehicleForcibly"};
bind::Fn<u8(u8* v, u8* marker, const double* camera)> FillMarker{"vehicles", "Vehicle_FillMarker"};
bind::Fn<u8(u8* listener, const u8* contact)> CapsuleContact{"vehicles", "Capsule_ContactValidate"};
bind::Fn<u8(u8* fall)> LosesFooting{"vehicles", "PlayerFall_LosesFooting"};
bind::Fn<void(u8* e, const void* transform, bool ground, bool b)> PlaceEntity{"players", "EntityPlace"};
bind::Fn<u8*(const u8* ref)> CollisionInstance{"vehicles", "PhysicsCollisionInstance_FromRef"};
bind::Fn<u64(u8* life, u8* info, u8* v, u8* v2)> ApplyDamage{"vehicles", "Vehicle_ApplyDamage"};
bind::Fn<void(u8* lamps, float dt)> LampsUpdate{"vehicles", "VehicleLamps_Update"};
bind::Fn<u8*(u8* info)> AttackOf{"vehicles", "DamageInfo_Attack"};

struct Transform { double pos[3]; float r[9]; float pad; };
static_assert(sizeof(Transform) == 64);

#pragma pack(push, 1)
struct IdentWire {
    u64 cid = 0, guid[2]{};
    u32 parts = 0, colour = 0;
    u32 token = 0;
    u8 kind = 0, creator = kNobody, gone = 0;
};
struct PoseWire {
    double ms = 0, pos[3]{};
    float vel[3]{};
    i16 r0[3]{}, r1[3]{};
    u16 area = 0;
    u8 driver = kNobody, moving = 0;
    ride::ControlsWire controls;     // of the driver
};
struct CareWire { float life = 0, repair = 0, battery = 0, down = 0; };   // down: seconds until a battery that ran out or was shorted works again
#pragma pack(pop)
enum Field : unsigned { kIdent, kPose, kCare, kFields };
enum Ask : u8 { kBuilt = 1, kSeat, kLeft, kRefused, kRemoved, kBeside, kLeftBeside, kLooks, kCamp, kHit };
constexpr u8 kTruck = 1, kBoard = 3;
constexpr const char* kKinds[] = {"none", "truck", "bike", "coffin"};

struct Row {
    IdentWire id;
    PoseWire pose;
    CareWire care;
    PlayerId owner = kHost;
    bool has_id = false, has_pose = false, has_care = false;
    u8* v = nullptr;                 // this game's copy
    u64 lost_ms = 0;                 // since when there is none
    u64 next_ms = 0;                 // the next attempt to make or remove it
    u64 hold_ms = 0;                 // host: not to be told before, it is still being brought to its place
    u8 tries = 0;
    double rest_ms = 0;              // the resting place already applied
    u64 rest_tp_ms = 0, sent_ms = 0, care_ms = 0;
    u8 rest_tries = 0;               // how often it was put back there
    u64 away_ms = 0;                 // host: since when its driver is in no world
    u64 granted_ms = 0;              // host: when the seat was given, until the first word from it
    bool used = false;               // guest: this player sat in it, and where it is now has not been told: the host has not given it to him yet
    bool given_back = false;         // host: its driver left the game
    double last[3]{};                // where the copy was last seen, and on which of the two maps: places on both have the same coordinates
    u16 last_area = 0;
    struct Looks { u32 parts = 0, colour = 0; bool operator==(const Looks&) const = default; };
    std::optional<Looks> had, given;               // what the copy had on when last looked at, and what it was given last
    u64 looks_ms = 0;
};
struct Follow { u8* v; bool push, stands; double pos[3]; float vel[3]; Transform at; };   // pos: where it is by now

// ---- shared with the detours, which may run on job threads
SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<Follow> g_follow;                  // copies somebody else moves
struct Occupied { const u8* v; bool beside, dark; };
std::vector<Occupied> g_taken;                 // copies with another player in the seat; beside: there is a place next to him; dark: he drives without headlights
struct Friend { u16 area; double pos[3]; PlayerId id; };
std::vector<Friend> g_friends;                 // where the others are
struct Theirs { const u8* v; u64 key; PlayerId owner; };
std::vector<Theirs> g_theirs;                  // vehicles whose life another game keeps
struct Hit { u64 key; PlayerId owner; float life; };
std::vector<Hit> g_dealt;                      // what this player did to them, not told yet; with g_lock
std::atomic<bool> g_guest{false}, g_on{false};
std::atomic<const u8*> g_self{nullptr};        // the local player's body
struct Question { const u8* v; u64 ms; u8 answer; bool taken; };
Question g_question{};                         // the game's last question whether he can get on; game thread only
std::mutex g_open_mutex;
struct Open { const u8* v; u64 ms, first; bool enemys; };
std::vector<Open> g_open;                      // copies that drove into the local player, and when they last touched him
struct EnemyDriven { const u8* v; u64 ms; double pos[3]; float r[9]; };
std::vector<EnemyDriven> g_led;                // vehicles of enemies another game moves, fast ones only; under g_lock
std::atomic<u32> g_hits{0};
std::atomic<u32> g_loads{0};
u64 (*o_load)(u8*, u8*) = nullptr;
u64 OnLoad(u8* mgr, u8* reader) { ++g_loads; return o_load(mgr, reader); }
u64 (*o_write)(u8*, u8*) = nullptr;
u64 OnWrite(u8* mgr, u8* writer) { u64 r = 0; ride::Unmanned(ride::Carrier(), [&] { r = o_write(mgr, writer); }); return r; }
// The game knows him only as somebody at the wheel. A guest gets the host's save, and the host may have sat in a vehicle.
void (*o_player_write)(void*, ride::PlayerRecord*) = nullptr;
void OnPlayerWrite(void* system, ride::PlayerRecord* r) {
    o_player_write(system, r);
    if (const u8* v = ride::Carrier(); v && ride::InVehicle(*r)) { const auto& at = At<Transform>(v, 0xE8); ride::OnFoot(*r, at.pos, at.r); }
}
void (*o_player_load)(void*, ride::PlayerRecord*) = nullptr;
void OnPlayerLoad(void* system, ride::PlayerRecord* r) {
    if (session::GuestRole() && ride::InVehicle(*r)) r->vehicle = ~0ull;
    o_player_load(system, r);
}
void (*o_update)(u8*, float) = nullptr;
u8* (*o_pick)(u8*, int) = nullptr;
void (*o_keep)(u8*, u8*, u8) = nullptr;
u8 (*o_can_ride)(u8*, u8*) = nullptr;
u8 (*o_marker)(u8*, u8*, const double*) = nullptr;
u8 (*o_contact)(u8*, const u8*) = nullptr;
u8 (*o_footing)(u8*) = nullptr;

struct Spawned { void** vt; u64 key; std::atomic<u64> since; };   // the game's IVehicleSpawned; since: waiting from then on, 0 = free
struct Made { u8* v; u64 key; };
std::mutex g_made_mutex;
std::vector<Made> g_made;
void* SpawnedDtor(Spawned* s, u32) { return s; }
void OnSpawned(Spawned* s, u8* v) {
    { std::lock_guard l(g_made_mutex); g_made.push_back({v, s->key}); }
    s->since = 0;
}
void* g_spawned_vt[] = {reinterpret_cast<void*>(&SpawnedDtor), reinterpret_cast<void*>(&OnSpawned)};
Spawned g_spawned[32];

bool Awake(const u8* v) {                      // its physics is loaded
    if (At<u64>(v, 0x98) >> 9 & 1 || !At<u8*>(v, 0x340)) return false;
    const u8* body = At<u8*>(v, 0x348);
    return body && At<u8*>(body, 0x58);
}
void Orthonormal(float* r) {
    auto unit = [](float* a) { const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); if (l > 1e-4f) for (int i = 0; i < 3; ++i) a[i] /= l; };
    unit(r);
    const float d = r[0] * r[3] + r[1] * r[4] + r[2] * r[5];
    for (int i = 0; i < 3; ++i) r[3 + i] -= d * r[i];
    unit(r + 3);
    r[6] = r[1] * r[5] - r[2] * r[4];
    r[7] = r[2] * r[3] - r[0] * r[5];
    r[8] = r[0] * r[4] - r[1] * r[3];
}
void OnUpdate(u8* v, float dt) {
    Follow f{};
    if (g_on) {
        Srw l(&g_lock, false);
        const auto it = std::find_if(g_follow.begin(), g_follow.end(), [v](const Follow& x) { return x.v == v; });
        if (it != g_follow.end()) f = *it;
    }
    // The game parks a vehicle without a driver: it is then held where it stands, whatever its body does. This is its request to wake it.
    if (f.v && !f.stands) At<u32>(v, 0x4F4) |= 4;
    o_update(v, dt);
    if (!f.v || !Awake(v)) return;
    alignas(32) Transform t;
    std::memcpy(&t, v + 0xE8, sizeof t);
    alignas(16) float vel[4] = {f.vel[0], f.vel[1], f.vel[2], 0}, spin[4]{};
    if (!f.push) {
        // Small errors go into the speed: a body whose place is written every frame hops. Far off is the main thread's business (a teleport).
        const float k = std::clamp(dt * 12, 0.f, 1.f);
        const double off = Dist(f.pos, t.pos);
        if (off > 6) return;
        for (int i = 0; i < 3; ++i) {
            const double d = f.pos[i] - t.pos[i];
            if (off < 1.5) vel[i] += static_cast<float>(d * 6);
            else t.pos[i] += d * k;
        }
        for (int i = 0; i < 6; ++i) t.r[i] += (f.at.r[i] - t.r[i]) * k;
        Orthonormal(t.r);
    }
    LockedVehicle(v, [&] { if (u8* body = At<u8*>(v, 0x348)) SetBody(body, &t, vel, spin); });
}
bool Taken(const u8* v, bool* beside = nullptr) {
    Srw l(&g_lock, false);
    const auto t = std::find_if(g_taken.begin(), g_taken.end(), [v](const Occupied& x) { return x.v == v; });
    if (beside) *beside = t != g_taken.end() && t->beside;
    return t != g_taken.end();
}
u8* OnPick(u8* mgr, int kind) {
    if (g_on && g_guest) return nullptr;       // the host's game decides which vehicle is one too many
    u8* info = o_pick(mgr, kind);
    if (!info || !g_on) return info;
    const u8* v = At<u8*>(info, 0xA0);
    Srw l(&g_lock, false);
    if (std::any_of(g_taken.begin(), g_taken.end(), [v](const Occupied& x) { return x.v == v; })) return nullptr;
    for (const Friend& p : g_friends) if (p.area == At<u16>(v, 0x510) && Dist(&At<double>(v, 0xE8), p.pos) < 150) return nullptr;
    return info;
}
// A player may call six bikes and trucks and three boards his own; one more, and the game takes the oldest apart. The list came with the
// host's save, and the oldest may be a friend's by now: in a session only the limit on all vehicles counts.
void OnKeep(u8* own, u8* v, u8 quiet) {
    u8* had[9]{};
    std::memcpy(had, own + 0x10, 6 * sizeof had[0]);
    std::memcpy(had + 6, own + 0xA8, 3 * sizeof had[0]);
    const i32 n = At<i32>(own, 8), boards = At<i32>(own, 0xA0);
    o_keep(own, v, quiet);
    if (!g_on) return;
    for (int i = 0; i < 9; ++i) if (had[i] && (i < 6 ? i < n : i - 6 < boards)) At<u8>(had[i], 0x504) = 0;
}
// The game asks this of the nearest vehicle: is there room to get on? When a friend sits there, only beside him.
u8 OnCanRide(u8* player, u8* v) {
    bool beside = false;
    const bool taken = g_on && Taken(v, &beside);
    const u8 yes = taken && !beside ? u8{0} : o_can_ride(player, v);
    g_question = {v, NowMs(), yes, taken};
    return yes;
}
// The sign over a vehicle. The game writes this player's own account name on every vehicle of origin "own", also on the copy of a friend's.
// In a session these are the players' vehicles and the label over the driver says who it is: with no user the sign keeps the vehicle's
// icon and battery, as over one that belongs to the world. The field itself stays: the garage and the save read it.
u8 OnFillMarker(u8* v, u8* marker, const double* camera) {
    if (!g_on || !(At<i32>(v, 0x498) == 1 || Taken(v))) return o_marker(v, marker, camera);
    const u32 user = std::exchange(At<u32>(v, 0x1070), 0);
    const u8 shown = o_marker(v, marker, camera);
    At<u32>(v, 0x1070) = user;
    return shown;
}
// May this contact hold or push a character? A copy gets its speed anew in every frame, so nothing slows it: it would carry the local
// player along for as long as the friend drives. One that comes at him faster than kNudge goes through him instead, until they are apart.
// Slower ones nudge him as any rolling vehicle does. Who stands on top of it is not hit by it.
constexpr u64 kApartMs = 300, kLedMs = 200;
u8 OnContact(u8* listener, const u8* contact) {
    const u8 valid = o_contact(listener, contact);
    const u8* self = At<const u8*>(listener - 8, 0);
    if (!valid || !g_on || !self || self != g_self) return valid;
    const u8* hit = CollisionInstance(contact + 0x18);
    const u8* v = hit ? At<const u8*>(hit, 0x48) : nullptr;
    if (!v) return valid;
    const u64 now = NowMs();
    std::lock_guard l(g_open_mutex);
    std::erase_if(g_open, [now](const Open& o) { return now - o.ms >= kApartMs; });
    if (const auto o = std::find_if(g_open.begin(), g_open.end(), [v](const Open& x) { return x.v == v; }); o != g_open.end()) { o->ms = now; return Counts(o->enemys, now - o->first) ? valid : u8{0}; }
    bool enemys = false;
    {
        Srw s(&g_lock, false);
        const auto f = std::find_if(g_follow.begin(), g_follow.end(), [v](const Follow& x) { return x.v == v; });
        enemys = std::any_of(g_led.begin(), g_led.end(), [&](const EnemyDriven& x) { return x.v == v && now - x.ms < kLedMs; });
        if (!enemys && (f == g_follow.end() || f->push || f->stands || std::hypot(f->vel[0], f->vel[1]) < kNudge)) return valid;
    }
    if (OnTop(&At<double>(self, 0xE8), &At<double>(v, 0xE8), &At<float>(v, 0x100))) return valid;
    g_open.push_back({v, now, now, enemys});
    ++g_hits;
    return Counts(enemys, 0) ? valid : u8{0};
}
// The game feels for the ground under the player's feet and lets him tumble when it is too steep. A vehicle that goes through him is
// such ground: he would lie there for four seconds. While it does, the question waits; it is asked again in every frame. The contacts
// alone do not tell: they can stop for half a second while the vehicle is still in him.
u8 OnFooting(u8* fall) {
    const u8* self = At<const u8*>(fall, 0x30);
    if (g_on && self && self == g_self) {
        const double* at = &At<double>(self, 0xE8);
        const u64 now = NowMs();
        {
            Srw s(&g_lock, false);
            for (const Follow& f : g_follow) {
                if (!f.push && !f.stands && std::hypot(f.vel[0], f.vel[1]) >= kNudge && Within(at, f.pos, f.at.r) && !OnTop(at, f.pos, f.at.r)) return 0;
            }
            for (const EnemyDriven& x : g_led) if (now - x.ms < kLedMs && Within(at, x.pos, x.r) && !OnTop(at, x.pos, x.r)) return 0;
        }
        std::lock_guard l(g_open_mutex);
        for (const Open& o : g_open) if (now - o.ms < kApartMs) return 0;
    }
    return o_footing(fall);
}

// The driver switches his headlights. On a vehicle that names no driver, as a friend's copy, the game has them on while the engine runs: the lamps'
// own "this bright, whatever else" holds them off then. A passenger is named as the driver here, and his button would switch them: it does nothing.
constexpr u32 kLamps = 0xCF0;                  // in the vehicle
void (*o_lamps)(u8*, float) = nullptr;
void OnLamps(u8* lamps, float dt) {
    Occupied t{};
    if (g_on) {
        Srw l(&g_lock, false);
        const auto it = std::find_if(g_taken.begin(), g_taken.end(), [lamps](const Occupied& x) { return x.v == lamps - kLamps; });
        if (it != g_taken.end()) t = *it;
    }
    if (!t.v) return o_lamps(lamps, dt);
    u8& wanted = At<u8>(lamps, 0xA8);
    wanted = static_cast<u8>(t.dark ? wanted & ~0x40 : wanted | 0x40);
    if (!t.dark || At<u8>(lamps, 0xAC) != 1) return o_lamps(lamps, dt);
    const float bright = std::exchange(At<float>(lamps, 0xA0), 0.f);
    At<u8>(lamps, 0xAC) = 0;
    o_lamps(lamps, dt);
    At<u8>(lamps, 0xAC) = 1;
    At<float>(lamps, 0xA0) = bright;
}

// A vehicle loses life in the game of its owner only: the same bullets and rocks hit it in every game, and a copy that breaks here stays broken, whatever
// its owner says. The hit itself is played as ever. What the owner's game cannot know, a hit by this player or one far away from him, he is told.
u64 (*o_damage)(u8*, u8*, u8*, u8*) = nullptr;
u64 OnDamage(u8* life, u8* info, u8* v, u8* v2) {
    Theirs t{};
    if (g_on) {
        Srw l(&g_lock, false);
        const auto it = std::find_if(g_theirs.begin(), g_theirs.end(), [v](const Theirs& x) { return x.v == v; });
        if (it != g_theirs.end()) t = *it;
    }
    if (!t.v) return o_damage(life, info, v, v2);
    float& left = At<float>(life, 0x60);
    const float before = left;
    const u8* attack = AttackOf ? AttackOf(info) : nullptr;
    const bool mine = attack && At<u64>(attack, 0x20) >> 56 == 0;
    const u64 r = o_damage(life, info, v, v2);
    const float lost = before - left;
    if (!(lost > 0)) return r;
    left = before;
    Srw l(&g_lock, true);
    const auto owner = std::find_if(g_friends.begin(), g_friends.end(), [&](const Friend& f) { return f.id == t.owner; });
    const bool sees = owner != g_friends.end() && owner->area == At<u16>(v, 0x510) && Dist(owner->pos, &At<double>(v, 0xE8)) < kSees;
    if (!Told(mine, sees)) return r;
    const auto h = std::find_if(g_dealt.begin(), g_dealt.end(), [&](const Hit& x) { return x.key == t.key; });
    if (h != g_dealt.end()) h->life += lost;
    else if (g_dealt.size() < 64) g_dealt.push_back({t.key, t.owner, lost});
    return r;
}

int KindOf(const u8* v) { return At<i32>(v, 0x490); }
u64 DriverOf(const u8* v) { return At<u64>(v, 0x4B0); }
bool Ours(const u8* v) {                       // not an enemy's
    const u64 d = DriverOf(v);
    return KindOf(v) >= 1 && KindOf(v) <= 3 && At<i32>(v, 0x498) != 3 && (d == ~0ull || d >> 56 == 0);
}
bool Abandoned(const u8* v) { return KindOf(v) >= 1 && KindOf(v) <= 3 && At<i32>(v, 0x498) == 3 && DriverOf(v) == ~0ull; }   // an enemy's, with nobody at the wheel
const Transform& Of(const u8* v) { return At<Transform>(v, 0xE8); }
double Off(const u8* v, const PoseWire& p) { return Apart(At<u16>(v, 0x510), Of(v).pos, p.area, p.pos); }
double Way(const u8* v) { return Apart(At<u16>(v, 0x510), Of(v).pos, g_world.area, g_world.pos); }
u64 KeyOf(u64 cid, const u64* guid) { return Hash(guid[0] | guid[1] ? guid : &cid, guid[0] | guid[1] ? 16 : 8) & ((1ull << 55) - 1); }

class Vehicles : public Feature {
public:
    Vehicles() : Feature("vehicles", 42) {}
    void Types() override {
        TypeInfo t;
        t.fields = kFields;
        t.interval_ms = 50;
        session::Define(kVehicle, "vehicles", t);
        TypeInfo b;
        b.fields = 1;
        session::Define(kRider, "riders", b);
        session::OnEvent(kEvVehicle, false, [this](PlayerId from, Reader& r) {
            const std::size_t n = r.left();
            const u8* p = r.Take(n);
            if (n && n <= 32768 && inbox_.size() < 1024) inbox_.push_back({from, Bytes(p, p + n)});
        });
    }
    void Setup() override {
        for (Spawned& s : g_spawned) s.vt = g_spawned_vt;
        ready_ = hook::Install(LoadSave, &OnLoad, &o_load) & hook::Install(WriteSave, &OnWrite, &o_write) &
                 hook::Install(PlayerWriteSave, &OnPlayerWrite, &o_player_write) & hook::Install(PlayerLoadSave, &OnPlayerLoad, &o_player_load) & hook::Install(UpdateInput, &OnUpdate, &o_update) & hook::Install(PickEviction, &OnPick, &o_pick) &
                 hook::Install(KeepOwn, &OnKeep, &o_keep) &
                 hook::Install(CanRide, &OnCanRide, &o_can_ride) & hook::Install(FillMarker, &OnFillMarker, &o_marker) &
                 (CollisionInstance && hook::Install(CapsuleContact, &OnContact, &o_contact)) & hook::Install(LosesFooting, &OnFooting, &o_footing) & (!kShareHits || hook::Install(ApplyDamage, &OnDamage, &o_damage)) & (!kShareLamps || hook::Install(LampsUpdate, &OnLamps, &o_lamps)) & ride::Setup() & ride::SetupEngines();
        if (!ready_) { state = FeatureState::failed; Note("a hook is missing: vehicles stay as each game has them"); }
    }
    void SessionStart() override {
        inbox_.clear();
        riders_.clear();
        if (session::Host()) {
            for (auto& [k, r] : rows_) { r.owner = kHost; r.given_back = false; r.pose.driver = kNobody; r.pose.moving = 0; WriteAll(k, r); }
            return;
        }
        rows_.clear();                         // was_ still says which vehicle is which, if the world is still the same
        for (const session::Update& u : session::All(kVehicle)) Take(u);
        for (const session::Update& u : session::All(kRider)) TakeRider(u);
    }

    void Before(float) override {
        if (!ready_) return;
        for (const session::Update& u : session::Updates(kVehicle)) Take(u);
        for (const session::Update& u : session::Updates(kRider)) TakeRider(u);
        u8* m = Mgr ? *Mgr : nullptr;
        if (loads_ != g_loads) {
            loads_ = g_loads;
            NewWorld();
            inbox_.clear();                    // of the world before, where the same vehicles have the same keys
            asked_guest_.clear();
            guest_care_.clear();
            // The host's save is the new truth: its vehicles make the table again.
            if (session::HostRole()) { for (auto& [k, r] : rows_) session::Remove(MakeKey(kVehicle, k)); rows_.clear(); by_cid_.clear(); while (!riders_.empty()) NoRider(riders_.begin()->first); }
        }
        if (serial_ != g_world.serial) NewWorld();
        if (m && g_world.in) ride::Step(At<u8*>(m, 0x7AD8)); else ride::Forget();
        if (!Acting() || !m) {
            // The line is down, but he still stands in the session's world, and may drive off.
            if (session::GuestRole() && m && g_world.in && transfer::World()) if (u8* v = At<u8*>(m, 0x7AD8); v && v != ride::Carrier()) ridden_.insert(v);
            if (m && g_world.in) Look(m); else here_.clear();
            Alone();
            Seats(m);
            ride::EnginesDone(here_);
            if (m && g_world.in && ride::Carrier()) GetOff(NowMs());   // the friend's truck goes nowhere now
            Quiet();
            return;
        }
        g_guest = session::Guest();
        const u64 now = NowMs();
        if (!since_) since_ = now;
        if (now - since_ < 3000) { Look(m); Seats(m); return; }     // the save's vehicles are still being made
        Look(m);
        if (!baseline_) { baseline_ = true; for (const auto& [v, cid] : here_) saved_[v] = cid; }
        Bind(now);
        if (session::Host()) for (auto& [k, r] : rows_) if (r.given_back) TakeBack(MakeKey(kVehicle, k), r);
        for (auto& [from, b] : inbox_) Guarded("vehicle request", [&] { Hear(m, from, b, now); });
        inbox_.clear();
        // What he took apart while the line was down. The table that came with the new line still has it.
        for (const u64 k : std::exchange(taken_down_, {})) {
            const auto r = rows_.find(k);
            if (r == rows_.end() || r->second.id.gone || r->second.v || r->second.pose.driver != kNobody || garage::Keeps(k)) continue;
            Say(kRemoved, k);
            r->second.next_ms = now + 15000;
            ++counters["removed_told"];
        }
        Seat(m, now);
        Beside(now);
        Apply(m, now);
        Carry();
        Camps(now);
        Hits(now);
        g_on = true;
    }
    void After(float) override {
        if (!ready_ || !g_on || !Acting()) return;
        const u64 now = NowMs();
        for (auto& [k, r] : rows_) if (r.v && r.owner == session::Self() && here_.contains(r.v)) Tell(k, r, now);
    }

    // The hooks go by what is listed: with nothing in there each vehicle is this game's own again.
    void Stopped() override { Quiet(); ride::Forget(); }

    std::string Command(const std::vector<std::string>& a) override {
        const std::string c = a.empty() ? "state" : a[0];
        u8* m = Mgr ? *Mgr : nullptr;
        if (!m || !g_world.in) return Fail("no world");
        Look(m);
        if (c == "state" || c == "hash") return Ok(State(c == "state"));
        if (c == "near" || c == "list") {
            std::vector<u8*> v;
            for (const auto& [e, cid] : here_) v.push_back(e);
            std::sort(v.begin(), v.end(), [](u8* x, u8* y) { return Way(x) < Way(y); });
            const std::size_t n = a.size() > 1 ? std::strtoul(a[1].c_str(), nullptr, 10) : 10;
            if (v.size() > n) v.resize(n);
            return Ok("\"near\":" + JsonList(v, [&](u8* e) { return '{' + Show(e) + '}'; }));
        }
        if (c == "table") {
            std::string s;
            for (const auto& [k, r] : rows_)
                s += (s.empty() ? "" : ",") + Json().Raw("key", Hex(k)).Str("kind", kKinds[r.id.kind & 3]).Bool("gone", r.id.gone).Int("owner", r.owner)
                    .Int("driver", r.pose.driver == kNobody ? -1 : r.pose.driver).Int("area", r.pose.area).Num("x", r.pose.pos[0], 1).Num("y", r.pose.pos[1], 1).Num("z", r.pose.pos[2], 1)
                    .Int("rider", riders_.contains(k) ? riders_.at(k) : -1).Bool("here", r.v != nullptr).Bool("dark", ride::Unpack(r.pose.controls).dark).Num("off", r.v && here_.contains(r.v) ? Off(r.v, r.pose) : -1, 2).Num("life", r.care.life, 0).Num("battery", r.care.battery, 0).Object();
            return Ok("\"table\":[" + s + "]");
        }
        if (c == "spawn") {                          // spawn <bike|truck|coffin> [metres ahead]: what the garage does
            int kind = 0;
            for (int i = 1; a.size() > 1 && i < 4; ++i) if (a[1] == kKinds[i]) kind = i;
            if (!kind) return Fail("spawn <bike|truck|coffin> [metres]");
            alignas(32) Transform t;
            std::memcpy(&t, g_world.entity + 0xE8, sizeof t);
            const double d = a.size() > 2 ? std::atof(a[2].c_str()) : 6;
            for (int i = 0; i < 3; ++i) t.pos[i] += d * t.r[3 + i];
            t.pos[2] += 1;
            return Spawn(m, t, static_cast<u8>(kind), 0, 0, 0) ? Ok() : Fail("the game's vehicle data is not loaded");
        }
        if (c == "again" && a.size() > 1) {          // again <key>: this game's copy asked for once more, as when the first request took too long
            const auto r = rows_.find(std::strtoull(a[1].c_str(), nullptr, 16));
            if (r == rows_.end()) return Fail("no such vehicle");
            return Spawn(m, Place(r->second.pose), r->second.id.kind, r->second.id.parts, r->second.id.colour, r->first, static_cast<i16>(r->second.pose.area)) ? Ok() : Fail("not now");
        }
        if (c == "drive" || c == "remove" || c == "teleport" || c == "life") {   // the nearest vehicle; remove also takes a key
            std::vector<u8*> v;
            for (const auto& [e, cid] : here_) if (Ours(e)) v.push_back(e);
            if (v.empty()) return Fail("no vehicle here");
            std::sort(v.begin(), v.end(), [](u8* x, u8* y) { return Way(x) < Way(y); });
            u8* e = v[0];
            if (c == "remove" && a.size() > 1) {
                const auto r = rows_.find(std::strtoull(a[1].c_str(), nullptr, 16));
                if (r == rows_.end() || !r->second.v || !here_.contains(r->second.v)) return Fail("no such vehicle here");
                e = r->second.v;
            }
            auto num = [&](std::size_t i, float d) { return a.size() > i ? std::strtof(a[i].c_str(), nullptr) : d; };
            if (c == "drive") {                      // drive <vx> <vy> <seconds>: as if this player sat in it
                puppet_ = e;
                puppet_vel_[0] = std::clamp(num(1, 5), -30.f, 30.f);
                puppet_vel_[1] = std::clamp(num(2, 0), -30.f, 30.f);
                puppet_until_ = NowMs() + static_cast<u64>(std::clamp(num(3, 5), 0.f, 60.f) * 1000);
            } else if (c == "teleport") {            // to the player, some metres ahead
                alignas(32) Transform t = Of(e);
                const Transform& me = Of(g_world.entity);
                for (int i = 0; i < 3; ++i) t.pos[i] = me.pos[i] + num(1, 6) * me.r[3 + i];
                t.pos[2] += 1;
                RequestTeleport(e, &t, 0, -1);
            } else if (c == "life") At<float>(e, 0x910) = std::clamp(num(1, 100), 1.f, At<float>(e, 0x914));
            else if (Mine(e)) return Fail("this player sits in it: the game does not survive that");
            else At<u32>(e, 0x4F4) |= 0x20000000;    // the vehicle manager's own mark for "remove"
            return Ok(Show(e));
        }
        return Fail("state | hash | near [n] | table | spawn <bike|truck|coffin> [metres] | drive <vx> <vy> <seconds> | teleport [metres] | life <n> | remove [key] | again <key>");
    }

private:
    // Who sits where is decided by the table alone, also while the host loads or his vehicles are still being made: nobody waits at a wheel for that.
    void Seats(u8* m) {
        if (!session::Host() || !session::Up()) return;
        std::vector<std::pair<PlayerId, Bytes>> later;
        for (auto& [from, b] : inbox_) {
            Reader r(b);
            const u8 what = r.U8();
            const bool seat = what == kSeat || what == kLeft || what == kBeside || what == kLeftBeside;
            if (seat && rows_.contains(r.U64())) Guarded("vehicle request", [&] { Hear(m, from, b, NowMs()); });
            else later.push_back({from, std::move(b)});
        }
        inbox_.swap(later);
    }
    // A guest whose line is down: his world goes on, and the host does not hear what he does to its vehicles.
    void Alone() {
        if (!kTellTakenDown || !session::GuestRole() || here_.empty()) return;
        for (auto& [k, r] : rows_) {
            if (!r.v) continue;
            if (here_.contains(r.v)) { for (int i = 0; i < 3; ++i) r.last[i] = Of(r.v).pos[i]; r.last_area = At<u16>(r.v, 0x510); continue; }
            r.v = nullptr;
            if (!r.id.gone && r.last_area == g_world.area && Dist(r.last, g_world.pos) < 80) taken_down_.insert(k);
        }
    }
    void Quiet() {
        since_ = 0;
        g_on = false;
        g_self = nullptr;
        puppet_ = nullptr;
        Srw l(&g_lock, true);
        g_follow.clear();
        g_led.clear();
        g_taken.clear();
        g_friends.clear();
        g_theirs.clear();
        g_dealt.clear();
    }
    void NewWorld() {
        serial_ = g_world.serial;
        ride::Forget();
        ride::EnginesDone({});
        Quiet();
        baseline_ = false;
        saved_.clear();
        here_.clear();
        first_.clear();
        tokens_.clear();
        guests_.clear();
        was_.clear();
        asked_.clear();
        stray_.clear();
        second_.clear();
        taken_down_.clear();
        ridden_.clear();
        camps_.clear();
        stood_.clear();
        { std::lock_guard l(g_made_mutex); g_made.clear(); }
        for (auto& [k, r] : rows_) { r.v = nullptr; r.lost_ms = 0; r.next_ms = 0; r.tries = 0; r.rest_ms = 0; r.used = false; r.had.reset(); r.given.reset(); }
    }
    void Look(u8* m) {                               // every vehicle of this game, near or far
        here_.clear();
        const i32 n = At<i32>(m, 0x7950);
        for (i32 i = 0; i < n && i < 114; ++i) {
            const u8* info = m + 0x30 + i * 0x110;
            if (u8* v = At<u8*>(info, 0xA0)) here_[v] = At<u64>(info, 8);
        }
    }
    void WriteAll(u64 k, Row& r) {
        const ObjKey key = MakeKey(kVehicle, k);
        session::Create(key);
        session::Put(key, kIdent, r.id);
        if (r.has_pose) session::Put(key, kPose, r.pose);
        if (r.has_care) session::Put(key, kCare, r.care);
    }
    void Take(const session::Update& u) {
        if (u.removed) { rows_.erase(u.id()); return; }
        if (u.data.size() != kFields) return;
        Row& r = rows_[u.id()];
        const PlayerId before = r.owner;
        r.owner = u.owner;
        IdentWire id;
        if (Load(u.data[kIdent], id) && id.kind >= 1 && id.kind <= 3) { if (id.gone != r.id.gone) { r.next_ms = 0; r.tries = 0; } r.id = id; r.has_id = true; }
        PoseWire p;
        if (Load(u.data[kPose], p)) {
            if (Sane(p)) { r.pose = p; r.has_pose = true; if (p.driver == r.owner) r.granted_ms = 0; } else ++counters["bad_pose"];
        }
        CareWire c;
        if (Load(u.data[kCare], c) && Sane(c)) { r.care = c; r.has_care = true; }
        // Its driver left the game and the table gave it back: from his last place on it is the host's. Done once this frame's vehicles are known.
        if (session::Host() && before != kHost && r.owner == kHost) r.given_back = true;
    }

    static bool Sane(const PoseWire& p) {
        bool ok = std::isfinite(p.ms);
        for (int i = 0; i < 3; ++i) ok = ok && std::isfinite(p.pos[i]) && std::fabs(p.pos[i]) < 1e6 && std::isfinite(p.vel[i]) && std::fabs(p.vel[i]) < 200;
        return ok;
    }
    static bool Sane(const CareWire& c) { return std::isfinite(c.life) && std::isfinite(c.battery) && std::isfinite(c.repair) && std::isfinite(c.down); }
    static Transform Place(const PoseWire& p) {
        Transform t{};
        for (int i = 0; i < 3; ++i) { t.pos[i] = p.pos[i]; t.r[i] = p.r0[i] / 32767.f; t.r[3 + i] = p.r1[i] / 32767.f; }
        Orthonormal(t.r);
        return t;
    }
    PoseWire PoseOf(u8* v) const {
        PoseWire p;
        const Transform& t = Of(v);
        p.ms = session::Ms();
        for (int i = 0; i < 3; ++i) {
            p.pos[i] = t.pos[i];
            p.r0[i] = static_cast<i16>(std::clamp(t.r[i], -1.f, 1.f) * 32767);
            p.r1[i] = static_cast<i16>(std::clamp(t.r[3 + i], -1.f, 1.f) * 32767);
        }
        p.area = At<u16>(v, 0x510);
        return p;
    }
    static CareWire CareOf(const u8* v) { return {std::round(At<float>(v, 0x910)), At<float>(v, 0x91C), std::round(At<float>(v, 0x968)), std::ceil(std::max(0.f, At<float>(v, 0x9B4)))}; }
    static IdentWire IdentOf(const u8* v, u64 cid) {
        IdentWire id;
        id.cid = cid;
        std::memcpy(id.guid, v + 0x720, 16);
        id.parts = At<u32>(v, 0x494);
        id.colour = At<u32>(v, 0x49C);
        id.kind = static_cast<u8>(KindOf(v));
        return id;
    }

    void Know(u8* v, u64 cid, u64 key) {
        was_[v] = key;
        if (cid != ~0ull) by_cid_[cid] = key;
    }
    // The row of a vehicle that has none yet: by the level's locator, by who built it, or by its number. A number means the same in all
    // games when it came with the host's save, but a game also gives numbers of its own: where the two disagree, the place decides.
    std::map<u64, Row>::iterator Match(u8* v, u64 cid, const IdentWire& id, bool level, bool host) {
        if (const auto w = was_.find(v); w != was_.end()) return rows_.find(w->second);
        if (level) return rows_.find(KeyOf(cid, id.guid));
        if (const auto t = tokens_.find(v); t != tokens_.end())
            return std::find_if(rows_.begin(), rows_.end(), [&](const auto& x) { return x.second.id.creator == t->second.first && x.second.id.token == t->second.second; });
        if (!host && !saved_.contains(v)) {
            // Made since: only this game knows its number, unless the save was late with it.
            return std::find_if(rows_.begin(), rows_.end(), [&](const auto& x) {
                return !x.second.v && x.second.id.kind == id.kind && x.second.id.cid == cid && Off(v, x.second.pose) < 5; });
        }
        auto best = rows_.end();
        double best_m = 1e18;
        const auto own = by_cid_.find(cid);
        for (auto it = rows_.begin(); it != rows_.end(); ++it) {
            const Row& r = it->second;
            if (r.v || r.id.kind != id.kind || (r.id.guid[0] | r.id.guid[1]) || !(r.id.cid == cid || (own != by_cid_.end() && own->second == it->first))) continue;
            const double m = Off(v, r.pose);
            if (m < best_m) { best = it; best_m = m; }
        }
        return best;
    }

    // Which vehicle here is which row, and what to do about those without the other.
    void Bind(u64 now) {
        std::vector<Made> made;
        { std::lock_guard l(g_made_mutex); made.swap(g_made); }
        for (const Made& x : made) {
            if (!here_.contains(x.v)) { std::lock_guard l(g_made_mutex); g_made.push_back(x); continue; }   // listed a little later
            const auto it = rows_.find(x.key);
            // Asked for twice, since the first was long in coming: one is enough.
            if (kOneOfTwo && (x.key & kMadeBit ? std::any_of(guests_.begin(), guests_.end(), [&](const auto& g) { return g.second == x.key && g.first != x.v && here_.contains(g.first); })
                                 : it != rows_.end() && it->second.v && it->second.v != x.v && here_.contains(it->second.v))) {
                second_.insert(x.v);
                At<u32>(x.v, 0x4F4) |= 0x20000000;
                ++counters["second_removed"];
                continue;
            }
            if (x.key & kMadeBit) { guests_[x.v] = x.key; continue; }        // the host made it for a guest who built it
            if (it == rows_.end()) continue;
            it->second.v = x.v;
            Know(x.v, here_[x.v], x.key);
            first_.try_emplace(x.v, now, std::array<double, 3>{});
            if (it->second.id.guid[0] | it->second.id.guid[1]) std::memcpy(x.v + 0x720, it->second.id.guid, 16);   // the level then makes no second one
        }
        std::unordered_set<u8*> bound;
        for (auto& [k, r] : rows_) {
            if (r.v && !here_.contains(r.v)) { Lost(k, r, now); r.v = nullptr; r.lost_ms = now; r.used = false; r.had.reset(); r.given.reset(); }
            if (!r.v) continue;
            bound.insert(r.v);
            // Made again here, it has another number. That is the one in the save the next to join gets.
            if (const u64 cid = here_[r.v]; session::Host() && r.owner == kHost && r.id.cid != cid && cid != ~0ull) { r.id.cid = cid; session::Put(MakeKey(kVehicle, k), kIdent, r.id); }
        }
        std::vector<u8*> dead;                               // the game uses the memory again: nothing may be remembered by it
        for (const auto& [v, x] : first_) if (!here_.contains(v)) dead.push_back(v);
        for (u8* v : second_) {                              // somebody else has it: he gets off first
            if (!here_.contains(v)) continue;
            if (Sits(v)) GetOff(now); else At<u32>(v, 0x4F4) |= 0x20000000;
        }
        for (u8* v : dead) { first_.erase(v); was_.erase(v); saved_.erase(v); tokens_.erase(v); guests_.erase(v); asked_.erase(v); stray_.erase(v); second_.erase(v); ridden_.erase(v); }
        const bool host = session::Host();
        for (const auto& [v, cid] : here_) {
            if (bound.contains(v) || second_.contains(v) || !Ours(v) || cid == ~0ull || garage::Holds(v)) continue;
            const IdentWire id = IdentOf(v, cid);
            const bool level = id.guid[0] | id.guid[1];
            const auto first = first_.try_emplace(v, std::make_pair(now, std::array<double, 3>{Of(v).pos[0], Of(v).pos[1], Of(v).pos[2]})).first;
            const auto it = Match(v, cid, id, level, host);
            if (it != rows_.end()) {
                Row& r = it->second;
                if (r.v || r.id.kind != id.kind) { ++counters["twice"]; continue; }
                r.v = v;
                r.tries = 0;
                r.used = ridden_.erase(v) != 0;
                bound.insert(v);
                Know(v, cid, it->first);
                stray_.erase(v);
                if (host && r.has_pose && r.owner == kHost && !r.id.gone && Off(v, r.pose) > 0.5) { r.hold_ms = now + 2000; Teleport(v, Place(r.pose), r.pose.area); }
                if (host && r.owner == kHost && (r.id.gone || r.id.cid != cid)) { r.id.gone = 0; r.id.cid = cid; WriteAll(it->first, r); }
                continue;
            }
            if (was_.contains(v)) {                          // its row is gone for good: the host's world has none
                u64& since = stray_[v];
                if (!since || rows_.empty()) since = now;    // an empty table: the host is loading
                if (now - since > 30000 && !Sits(v)) { since = now; At<u32>(v, 0x4F4) |= 0x20000000; ++counters["strays_removed"]; }
                continue;
            }
            if (host) {
                const u64 key = KeyOf(cid, id.guid);
                Row& r = rows_[key];
                r.id = id;
                if (const auto g = guests_.find(v); g != guests_.end()) {
                    r.id.creator = MadeBy(g->second);
                    r.id.token = static_cast<u32>(g->second);
                    if (const auto c = guest_care_.find(g->second); c != guest_care_.end()) { Care(v, c->second); guest_care_.erase(c); }     // as he had it: a new one is full
                }
                r.has_id = r.has_pose = r.has_care = true;
                r.pose = PoseOf(v);
                r.care = CareOf(v);
                r.v = v;
                Know(v, cid, key);
                WriteAll(key, r);
                continue;
            }
            // A guest's new one. Those of the level and of the save are in every game: worth a word only once they are used.
            const auto& [seen, at] = first->second;
            if (now - seen < 2000 || ((level || saved_.contains(v)) && Dist(at.data(), Of(v).pos) < 2 && !Mine(v))) continue;
            u64& asked = asked_[v];
            if (asked && now - asked < 5000) continue;
            asked = now;
            u32 token = 0;
            session::Send(kHost, kEvVehicle, Describe(v, token));
            ++counters["built_told"];
        }
    }
    // Does this player drive it? The game thinks so of a passenger as well.
    bool Mine(const u8* v) const { return v == puppet_ || (v == At<u8*>(*Mgr, 0x7AD8) && v != ride::Carrier()); }
    // Or sits beside the driver. The game does not survive it when the vehicle is taken away under him: he gets off first (Beside).
    bool Sits(const u8* v) const { return Mine(v) || v == ride::Carrier(); }

    static bool Watched(const Row& r) {                     // some player is near enough to have done it
        if (r.last_area == g_world.area && Dist(r.last, g_world.pos) < 150) return true;
        Srw l(&g_lock, false);
        return std::any_of(g_friends.begin(), g_friends.end(), [&](const Friend& f) { return f.area == r.last_area && Dist(r.last, f.pos) < 150; });
    }
    void Lost(u64 k, Row& r, u64 now) {
        if (r.id.gone) { ++counters["removed_here"]; return; }
        if (garage::Keeps(k)) { r.next_ms = now + 15000; return; }      // it is in a garage now, and the garage tells
        if (session::Host()) {
            if (r.owner != kHost) return;                    // its driver still has it: it is made again
            if ((r.id.guid[0] | r.id.guid[1]) && !Watched(r)) { ++counters["lost_far"]; return; }   // the level takes and brings its own
            r.id.gone = 1;
            session::Put(MakeKey(kVehicle, k), kIdent, r.id);
            ++counters["gone"];
        } else if (r.last_area == g_world.area && Dist(r.last, g_world.pos) < 80) {         // taken down or put away by this player
            Say(kRemoved, k);
            r.next_ms = now + 15000;
            ++counters["removed_told"];
        } else ++counters["lost_far"];
    }

    void Hear(u8* m, PlayerId from, const Bytes& b, u64 now) {
        Reader r(b);
        const u8 what = r.U8();
        if (what == kBuilt) {
            IdentWire id = r.Pod<IdentWire>();
            PoseWire p = r.Pod<PoseWire>();
            const CareWire care = r.Pod<CareWire>();
            if (!session::Host() || !r.done() || id.kind < 1 || id.kind > 3 || !Sane(p) || !Sane(care)) { ++counters["bad_request"]; return; }
            id.creator = from;                               // nobody builds for somebody else
            id.gone = 0;
            p.driver = kNobody;
            p.moving = 0;
            const bool level = id.guid[0] | id.guid[1];
            for (const auto& [k, x] : rows_) if (level ? k == KeyOf(0, id.guid) : x.id.creator == id.creator && x.id.token == id.token) return;
            // Each is a row for good, and perhaps a vehicle. He meets many that stand about in the world, but builds few. Refused, he says it again.
            const auto enough = [&](std::map<PlayerId, Allowance>& all, double most, double per_second) {
                if (all.try_emplace(from, most, per_second).first->second.Take(static_cast<double>(now))) return false;
                ++counters["too_many"];
                return true;
            };
            if (level) {                                     // not met by the host yet: a row is enough, he gets it when he comes near
                if (enough(met_, 300, 1)) return;
                Row& x = rows_[KeyOf(0, id.guid)];
                x.id = id;
                x.pose = p;
                x.care = care;
                x.has_id = x.has_pose = x.has_care = true;
                WriteAll(KeyOf(0, id.guid), x);
                return;
            }
            const u64 ticket = MadeId(id.creator, id.token);
            u64& asked = asked_guest_[ticket];
            if ((asked && now - asked < 20000) || Waiting(ticket) || enough(built_, 30, 0.1)) return;
            asked = now;
            if (Spawn(m, Place(p), id.kind, id.parts, id.colour, ticket, static_cast<i16>(p.area))) { guest_care_[ticket] = care; ++counters["built_by_guests"]; }
            return;
        }
        if (what == kCamp) {
            if (from != kHost || session::Host()) return;
            for (int n = r.U8(); n > 0 && r.ok(); --n) {
                const u64 k = r.U64();
                const PoseWire p = r.Pod<PoseWire>();
                if (!r.ok() || !Sane(p)) { ++counters["bad_pose"]; return; }
                Camp& c = camps_[k];
                if (Apart(c.pose.area, c.pose.pos, p.area, p.pos) > 0.5) c.tries = 0;
                c.pose = p;
                c.told_ms = now;
            }
            return;
        }
        const u64 k = r.U64();
        const auto it = rows_.find(k);
        Row::Looks looks;
        if (what == kLooks) { looks.parts = r.U32(); looks.colour = r.U32(); }
        const float hit = what == kHit ? r.F32() : 0;
        if (!r.done() || it == rows_.end()) { ++counters["bad_request"]; return; }
        Row& x = it->second;
        const ObjKey key = MakeKey(kVehicle, k);
        if (what == kRefused) { if (from == kHost) { x.used = false; if (x.v && (Mine(x.v) || x.v == ride::Carrier() || x.v == pulled_)) GetOff(now); } return; }
        if (what == kHit) {
            if (!kShareHits || x.owner != session::Self() || !x.v || !here_.contains(x.v) || !std::isfinite(hit) || !(hit > 0)) return;     // it changed hands meanwhile
            float& life = At<float>(x.v, 0x910);
            life = std::max(0.f, life - hit);
            ++counters["hits_taken"];
            return;
        }
        if (!session::Host()) return;
        if (what == kSeat) {
            const bool free = x.owner == from || (x.owner == kHost ? !(x.v && m && (Mine(x.v) || x.v == pulled_)) : Vacant(x, now));
            if (free && !x.id.gone) {
                if (x.owner != from) { x.owner = from; x.granted_ms = now; session::SetOwner(key, from); ++counters["seats_given"]; }
                return;
            }
            Say(kRefused, k, from);
            ++counters["seats_refused"];
        } else if (what == kBeside) {
            const auto sits = riders_.find(k);
            if (sits != riders_.end() && sits->second == from) return;
            if (sits == riders_.end() && x.id.kind == kTruck && !x.id.gone && x.pose.driver != kNobody && x.pose.driver != from) { SetRider(k, from); return; }
            Say(kRefused, k, from);
            ++counters["seats_refused"];
        } else if (what == kLooks) {
            if (x.owner != kHost || x.id.gone) return;       // who drives it tells himself what it looks like
            if (x.v) PutOn(x.v, looks);
            x.id.parts = looks.parts;
            x.id.colour = looks.colour;
            session::Put(key, kIdent, x.id);
        } else if (what == kLeftBeside) {
            if (const auto sits = riders_.find(k); sits != riders_.end() && sits->second == from) NoRider(k);
        } else if (what == kLeft) {
            if (x.owner == from) TakeBack(key, x);
        } else if (what == kRemoved && (x.owner == from || x.pose.driver == kNobody)) {
            if (x.owner != kHost) TakeBack(key, x);
            if (x.v && Mine(x.v)) return;
            x.id.gone = 1;
            x.next_ms = 0;
            session::Put(key, kIdent, x.id);
            ++counters["gone"];
        }
    }
    // Host: nobody sits there, and nobody was just given the seat whose first word is still on its way.
    static bool Vacant(const Row& x, u64 now) { return x.pose.driver == kNobody && (!x.granted_ms || now - x.granted_ms > 2000); }
    void TakeBack(ObjKey key, Row& x) {
        session::SetOwner(key, kHost);
        x.owner = kHost;
        x.granted_ms = 0;
        x.away_ms = 0;
        x.given_back = false;
        x.pose.driver = kNobody;
        x.pose.moving = 0;
        for (float& f : x.pose.vel) f = 0;
        x.pose.ms = session::Ms();
        session::Put(key, kPose, x.pose);
        // The host's copy may trail: it has to arrive before it is asked where it is.
        x.hold_ms = NowMs() + 2000;
        if (x.v && here_.contains(x.v) && Off(x.v, x.pose) > 0.5) Teleport(x.v, Place(x.pose), x.pose.area);
    }
    void GetOff(u64 now) {
        if (now - off_ms_ < 2000) return;
        off_ms_ = now;
        puppet_ = nullptr;
        if (At<u8*>(*Mgr, 0x7AD8)) RideOff();
        else if (pulled_) cargo::LetGo();
        ++counters["put_off"];
    }

    // This player's seat.
    void Seat(u8* m, u64 now) {
        if (puppet_ && (now > puppet_until_ || !here_.contains(puppet_))) puppet_ = nullptr;
        u8* v = puppet_ ? puppet_ : At<u8*>(m, 0x7AD8);
        if (v == ride::Carrier()) v = nullptr;
        pulled_ = nullptr;                               // a coffin board on his line has no driver, and is his all the same
        if (double at[3], best = 2.5; cargo::BoardOnLine(at))
            for (auto& [k, r] : rows_) if (r.v && r.id.kind == kBoard && here_.contains(r.v)) if (const double d = Dist(At<Transform>(r.v, 0xE8).pos, at); d < best) { best = d; pulled_ = r.v; }
        if (!v) v = pulled_;
        const PlayerId self = session::Self();
        for (auto& [k, r] : rows_) {
            const bool in = v && r.v == v;
            if (in && session::Guest() && r.owner != self) r.used = true;
            if ((in || r.used) && r.owner != self) {
                if (session::Host()) {
                    if (Vacant(r, now)) { session::SetOwner(MakeKey(kVehicle, k), self); r.owner = self; }
                    else GetOff(now);
                } else if (now - seat_ms_ >= 500) {
                    seat_ms_ = now;
                    Say(kSeat, k);
                }
            } else if (!in && r.owner == self && !session::Host() && (!r.v || !r.used) && (!r.v || (!r.pose.moving && r.pose.driver == kNobody)) && now - r.sent_ms > 500) {
                r.sent_ms = now;                         // left it, and it stands; or it is not in this world any more
                Say(kLeft, k);
            }
            // A driver who left the game: the table gave it back to the host.
            if (!session::Host() || r.owner == self || now < next_owner_) continue;
            if (session::Mine(MakeKey(kVehicle, k))) TakeBack(MakeKey(kVehicle, k), r);
            else if (Present(r.owner)) r.away_ms = 0;
            else if (!r.away_ms) r.away_ms = now;
            else if (now - r.away_ms > 5000) { ++counters["driver_away"]; TakeBack(MakeKey(kVehicle, k), r); }   // he loads, or his line is down: nobody else has to wait for him
        }
        if (now >= next_owner_) next_owner_ = now + 1000;
    }

    // The place beside a friend at the wheel: one for each truck, and it is there only as long as he is.
    void SetRider(u64 k, PlayerId who) {
        const ObjKey key = MakeKey(kRider, k);
        session::Create(key);
        session::Put(key, 0, who);
        riders_[k] = who;
        ++counters["riders"];
    }
    void NoRider(u64 k) {
        session::Remove(MakeKey(kRider, k));
        riders_.erase(k);
    }
    void TakeRider(const session::Update& u) {
        PlayerId who = kNobody;
        if (u.removed || u.data.empty() || !Load(u.data[0], who)) riders_.erase(u.id());
        else riders_[u.id()] = who;
    }
    void Beside(u64 now) {
        const PlayerId self = session::Self();
        const u8* v = ride::Carrier();
        const auto in = v ? std::find_if(rows_.begin(), rows_.end(), [v](const auto& x) { return x.second.v == v; }) : rows_.end();
        const bool ask = now - beside_ms_ >= 500;
        for (auto it = riders_.begin(); it != riders_.end();) {
            const auto [k, who] = *it++;
            const auto r = rows_.find(k);
            const bool goes = r == rows_.end() || r->second.id.gone;
            if (who == self && (in == rows_.end() || r != in)) {   // he got off
                if (session::Host()) NoRider(k);
                else if (ask) { beside_ms_ = now; Say(kLeftBeside, k); }
            } else if (session::Host() && who != self && (goes || !Present(who))) {
                u64& since = rider_away_[k];
                if (!since) since = now;
                if (now - since > (goes ? 1000u : 5000u)) { rider_away_.erase(k); NoRider(k); }
            } else rider_away_.erase(k);
        }
        const u8* mine = At<u8*>(*Mgr, 0x7AD8);
        ride::Company(mine && mine != v && std::any_of(riders_.begin(), riders_.end(), [&](const auto& x) { const auto r = rows_.find(x.first); return r != rows_.end() && r->second.v == mine; }));
        if (!v) { alone_ms_ = 0; return; }
        const auto rider = in == rows_.end() ? riders_.end() : riders_.find(in->first);
        // The driver getting off does not end it: his passenger stays, with nobody's hands on the wheel, until he gets off himself.
        const bool driven = in != rows_.end() && in->second.pose.driver != kNobody && in->second.owner != self;
        if (in == rows_.end() || in->second.id.gone) {
            if (!alone_ms_) alone_ms_ = now;
            if (now - alone_ms_ > 300) GetOff(now);    // the truck is gone
            return;
        }
        alone_ms_ = 0;
        ride::Follow(driven ? ride::Unpack(in->second.pose.controls) : ride::Controls{});
        if (rider != riders_.end() && rider->second != self) GetOff(now);
        else if (rider == riders_.end() && !driven) return;      // nobody to sit beside yet: he is asked for as soon as there is
        else if (rider == riders_.end() && session::Host()) SetRider(in->first, self);
        else if (rider == riders_.end() && ask) { beside_ms_ = now; Say(kBeside, in->first); }
    }
    // What this player did to the others' vehicles: their owners take it off.
    void Hits(u64 now) {
        if (now - hits_ms_ < 100) return;
        hits_ms_ = now;
        std::vector<Hit> dealt;
        { Srw l(&g_lock, true); dealt.swap(g_dealt); }
        for (const Hit& h : dealt) {
            Bytes b;
            Writer w(b);
            w.U8(kHit); w.U64(h.key); w.F32(h.life);
            session::Send(h.owner, kEvVehicle, std::move(b));
            ++counters["hits_told"];
        }
    }
    static void Say(Ask what, u64 k, PlayerId to = kHost) {
        Bytes b;
        Writer w(b);
        w.U8(what); w.U64(k);
        session::Send(to, kEvVehicle, std::move(b));
    }

    // The others' vehicles in this game.
    void Apply(u8* m, u64 now) {
        std::vector<Follow> follow;
        std::vector<Occupied> taken;
        std::vector<Friend> friends;
        std::vector<Theirs> theirs;
        const PlayerId self = session::Self();
        for (const PlayerId p : session::Players()) {
            PresenceWire w;
            if (p != self && PresenceOf(p, w)) friends.push_back({w.area, {w.pos[0], w.pos[1], w.pos[2]}, p});
        }
        if (puppet_) {
            Follow f{};
            f.v = puppet_;
            f.push = true;
            for (int i = 0; i < 2; ++i) f.vel[i] = puppet_vel_[i];
            follow.push_back(f);
        }
        const double ms = session::Ms();
        int spawns = 0;
        for (auto& [k, r] : rows_) {
            if (!r.has_id || !r.has_pose) continue;
            const bool other = r.owner != self;
            if (!r.v) {
                if (r.id.gone || spawns >= 2 || garage::Keeps(k)) continue;
                if (!r.lost_ms) r.lost_ms = now;
                const bool level = r.id.guid[0] | r.id.guid[1];
                const bool close = r.pose.area == g_world.area && Dist(r.pose.pos, g_world.pos) < 250;
                if (now - r.lost_ms < 5000 || now < r.next_ms || r.tries >= 3 || !(close || (session::Host() && !level && r.pose.area == g_world.area))) continue;
                r.next_ms = now + 30000;
                ++r.tries;
                ++spawns;
                if (Spawn(m, Place(r.pose), r.id.kind, r.id.parts, r.id.colour, k, static_cast<i16>(r.pose.area))) ++counters["spawned_here"];
                else --r.tries;                          // not even asked
                continue;
            }
            u8* v = r.v;
            for (int i = 0; i < 3; ++i) r.last[i] = Of(v).pos[i];
            r.last_area = At<u16>(v, 0x510);
            if (garage::Rests(v)) continue;              // on the elevator of the garage this player looks at
            if (r.id.gone) {
                if (!Sits(v) && now >= r.next_ms && r.tries < 5) { r.next_ms = now + 5000; ++r.tries; At<u32>(v, 0x4F4) |= 0x20000000; }
                continue;
            }
            Look(k, r, now);
            if (other) theirs.push_back({v, k, r.owner});
            if (!other || Mine(v)) continue;
            // The mark the game gives what its own player has ridden: without it a vehicle found in the world, left more than 150 m away, is not
            // saved. A friend rides it now, perhaps so far off that it is not even loaded here.
            if (u32& marks = At<u32>(v, 0x4EC); r.owner != kHost && (marks & 0x20040) != 0x40) marks = (marks & ~0x20000u) | 0x40;
            if (r.used) continue;                        // it stands where this player left it: the table is behind
            const bool open = r.pose.driver != kNobody && ride::SeatFree(r.id.kind == kTruck, riders_.contains(k), std::hypot(r.pose.vel[0], r.pose.vel[1], r.pose.vel[2]));
            if (r.pose.driver != kNobody) taken.push_back({v, open, ride::Unpack(r.pose.controls).dark});
            if (r.has_care && now - r.care_ms > 1000) { r.care_ms = now; Care(v, r.care); }
            if (r.pose.driver != kNobody && Awake(v) && v != ride::Carrier()) ride::Engine(v, ride::Unpack(r.pose.controls), open);
            const Transform at = Place(r.pose);
            if (r.pose.moving && ms - r.pose.ms < 3000) {
                double p[3];
                for (int i = 0; i < 3; ++i) p[i] = r.pose.pos[i] + r.pose.vel[i] * std::clamp((ms - r.pose.ms) / 1000, 0.0, 0.3);
                const double off = Apart(At<u16>(v, 0x510), Of(v).pos, r.pose.area, p);
                if (off < kElsewhere) worst_off_ = std::max(worst_off_, off);
                if (Awake(v) && off < 6) {
                    Follow f{};
                    f.v = v;
                    f.at = at;
                    for (int i = 0; i < 3; ++i) { f.pos[i] = p[i]; f.vel[i] = r.pose.vel[i]; }
                    follow.push_back(f);
                } else if (off > 2 && now - r.rest_tp_ms > 1000) { r.rest_tp_ms = now; Teleport(v, at, r.pose.area); }
                continue;
            }
            // It stands: brought there once for each new place, and again when it got far away.
            const Transform& t = Of(v);
            const double off = Off(v, r.pose);
            float turn = 0;
            for (int i = 0; i < 6; ++i) turn = std::max(turn, std::fabs(t.r[i] - at.r[i]));
            const bool fresh = r.rest_ms != r.pose.ms;
            if (fresh) r.rest_tries = 0;
            if (RestAgain(fresh, off, turn, now - r.rest_tp_ms, r.rest_tries)) { if (!fresh) ++r.rest_tries; r.rest_tp_ms = now; Teleport(v, at, r.pose.area); }
            r.rest_ms = r.pose.ms;
            // Nobody got off it in this game, so on a slope it rolls away before the game parks it. Held until then.
            if (off > 0.1 && off < 6 && Awake(v)) {
                Follow f{};
                f.v = v;
                f.stands = true;
                f.at = at;
                std::copy_n(r.pose.pos, 3, f.pos);
                follow.push_back(f);
            }
        }
        ride::EnginesDone(here_);
        g_self = g_world.entity;
        Srw l(&g_lock, true);
        g_follow.swap(follow);
        g_taken.swap(taken);
        g_friends.swap(friends);
        g_theirs.swap(theirs);
    }
    // Who stands on a friend's vehicle goes along with it. The game takes the ground under him for still: it would drive away from under his feet.
    void Carry() {
        const u8* was = std::exchange(under_, nullptr);
        u8* e = g_world.entity;
        if (!e || At<u8*>(e, 0x80) || g_world.phase != Phase::world) return;
        alignas(32) Transform t = Of(e);
        for (const Follow& f : g_follow) {
            if (f.push || f.stands || !Aboard(t.pos, Of(f.v).pos, Of(f.v).r)) continue;
            const Transform before = under_at_;
            under_ = f.v;
            under_at_ = Of(f.v);
            const double way = Dist(before.pos, under_at_.pos);
            if (was != f.v || way < 0.002 || way > 2) return;
            Along(before.pos, before.r, under_at_.pos, under_at_.r, t.pos);
            PlaceEntity(e, &t, false, false);
            ++counters["carried"];
            return;
        }
    }
    void Teleport(u8* v, const Transform& t, u16 area) {
        alignas(32) Transform x = t;
        RequestTeleport(v, &x, 0, At<u16>(v, 0x510) == area ? i16{-1} : static_cast<i16>(area));
        ++counters["teleports"];
    }
    void Care(u8* v, const CareWire& c) {
        if (std::fabs(At<float>(v, 0x910) - c.life) >= 1) { At<float>(v, 0x910) = std::clamp(c.life, 0.f, At<float>(v, 0x914)); ++counters["life_set"]; }
        if (std::fabs(At<float>(v, 0x91C) - c.repair) > 0.01f) At<float>(v, 0x91C) = std::clamp(c.repair, 0.f, 1.f);
        if (std::fabs(At<float>(v, 0x968) - c.battery) >= 1) At<float>(v, 0x968) = std::clamp(c.battery, 0.f, 2 * At<float>(v, 0x96C));   // a generator charges it above its maximum
        if (std::fabs(std::max(0.f, At<float>(v, 0x9B4)) - c.down) > 1.5f) At<float>(v, 0x9B4) = std::clamp(c.down, 0.f, 600.f);
    }
    // An enemy's vehicle that nobody drives stays where each game has it, and a camp that starts again puts it back in one of them only. So the
    // host tells where his stand. Only the place: each game has its own, none is made or taken away here.
    void Camps(u64 now) {
        if (now - camps_ms_ < 5000) return;
        camps_ms_ = now;
        if (session::Host()) {
            Bytes b;
            Writer w(b);
            std::vector<std::pair<u64, PoseWire>> stand;
            std::unordered_map<u64, PoseWire> seen;
            for (const auto& [v, cid] : here_) {
                if (!Abandoned(v) || cid == ~0ull) continue;
                const u64 k = KeyOf(cid, reinterpret_cast<const u64*>(v + 0x720));
                const PoseWire p = PoseOf(v);
                if (const auto was = stood_.find(k); was != stood_.end() && Apart(was->second.area, was->second.pos, p.area, p.pos) < 0.2 && stand.size() < 16) stand.emplace_back(k, p);
                seen[k] = p;
            }
            stood_ = std::move(seen);
            if (stand.empty()) return;
            w.U8(kCamp);
            w.U8(static_cast<u8>(stand.size()));
            for (const auto& [k, p] : stand) { w.U64(k); w.Raw(&p, sizeof p); }
            session::Send(kEverybody, kEvVehicle, std::move(b));
            return;
        }
        for (const auto& [v, cid] : here_) {
            if (!Abandoned(v) || cid == ~0ull) continue;
            const auto it = camps_.find(KeyOf(cid, reinterpret_cast<const u64*>(v + 0x720)));
            if (it == camps_.end() || now - it->second.told_ms > 12000 || it->second.tries >= 3 || Off(v, it->second.pose) < 2) continue;
            ++it->second.tries;
            Teleport(v, Place(it->second.pose), it->second.pose.area);
            ++counters["camp_put"];
        }
    }
    // Parts and colour can be changed long after the vehicle was made, in the garage of any player.
    static Row::Looks LooksOf(const u8* v) { return {At<u32>(v, 0x494), At<u32>(v, 0x49C)}; }
    static void PutOn(u8* v, Row::Looks l) {
        if (At<u32>(v, 0x494) != l.parts) (At<void (**)(u8*, u32, u8)>(v, 0)[0xC0 / 8])(v, l.parts, 0);
        if (At<u32>(v, 0x49C) == l.colour) return;
        if (Awake(v)) (At<void (**)(u8*, const u32*)>(v, 0)[0xB8 / 8])(v, &l.colour);
        else At<u32>(v, 0x49C) = l.colour;
    }
    void Look(u64 k, Row& r, u64 now) {
        if (now - r.looks_ms < 1000) return;
        r.looks_ms = now;
        const Row::Looks is = LooksOf(r.v), row{r.id.parts, r.id.colour};
        const bool changed = r.had && *r.had != is;          // here, by this player
        r.had = is;
        if (is == row) return;
        if (r.owner == session::Self()) {
            r.id.parts = is.parts;
            r.id.colour = is.colour;
            session::Put(MakeKey(kVehicle, k), kIdent, r.id);
            ++counters["looks_told"];
        } else if (changed) {
            Bytes b;
            Writer w(b);
            w.U8(kLooks); w.U64(k); w.U32(is.parts); w.U32(is.colour);
            session::Send(kHost, kEvVehicle, std::move(b));
            ++counters["looks_told"];
        } else if (r.given != row) {
            r.given = row;
            PutOn(r.v, row);
            r.had = LooksOf(r.v);
            ++counters["looks_put_on"];
        }
    }
    // Asked for, and the game has not made it yet.
    static bool Waiting(u64 key) { return std::any_of(std::begin(g_spawned), std::end(g_spawned), [key](const Spawned& s) { return s.since && s.key == key; }); }
    bool Spawn(u8* m, const Transform& t, u8 kind, u32 parts, u32 colour, u64 key, i16 area = -1) {
        const u8* table = Resources ? *Resources : nullptr;
        if (!table || At<i32>(table, 0x20) <= kind) return false;      // the game would throw the request away
        Spawned* s = nullptr;
        if (key) {
            // One that was never called back is lost: the game drops its queue when the vehicles' data goes away.
            const u64 now = NowMs();
            for (Spawned& x : g_spawned) if (const u64 at = x.since; !at || now - at > 60000) { s = &x; break; }
            if (!s) { ++counters["spawn_queue_full"]; return false; }
            s->since = now;
            s->key = key;
        }
        alignas(32) u8 rec[0x80]{};
        std::memcpy(rec, &t, sizeof t);
        At<u32>(rec, 0x40) = kind;
        At<u32>(rec, 0x44) = 1;                      // a player's own: the garage takes it, and the host's save keeps it
        At<u32>(rec, 0x48) = parts;
        At<void*>(rec, 0x50) = s;
        At<const u8*>(rec, 0x58) = EmptyString.at;
        At<u32>(rec, 0x68) = colour;
        At<i16>(rec, 0x6E) = area;
        QueueSpawn(m, rec);
        return true;
    }

    static double Dist3(const float* a, const float* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
    // What this game owns.
    void Tell(u64 k, Row& r, u64 now) {
        const ObjKey key = MakeKey(kVehicle, k);
        const bool in = Mine(r.v);
        const bool lively = in || r.pose.moving;
        const u64 every = lively ? 50 : 200;
        if (now - r.sent_ms < every || now < r.hold_ms || r.id.gone) return;
        PoseWire p = PoseOf(r.v);
        const double dt = (p.ms - r.pose.ms) / 1000, moved = Dist(p.pos, r.pose.pos);
        p.driver = in ? session::Self() : kNobody;
        if (in && r.v != puppet_) {
            ride::Controls c = ride::Own();
            c.dark = r.id.kind != kBoard && !(At<u8>(r.v, kLamps + 0xA8) & 0x40);
            p.controls = ride::Pack(c);
        }
        int turn = 0;
        for (int i = 0; i < 3; ++i) turn = std::max({turn, std::abs(p.r0[i] - r.pose.r0[i]), std::abs(p.r1[i] - r.pose.r1[i])});
        if (dt > 0.02 && dt < 1.5 && moved < 60 * dt + 1) for (int i = 0; i < 3; ++i) p.vel[i] = static_cast<float>((p.pos[i] - r.pose.pos[i]) / dt);
        const float speed = std::hypot(p.vel[0], p.vel[1], p.vel[2]);
        p.moving = in || (r.pose.moving && speed > 0.3f) || moved > 0.3;
        if (!p.moving) for (float& f : p.vel) f = 0;
        // With a player in the seat but standing, once a second: the others take a pose for old after three.
        const double speed_change = Dist3(p.vel, r.pose.vel);
        const bool news = std::exchange(r.used, false) || p.moving != r.pose.moving || p.driver != r.pose.driver || p.area != r.pose.area || ride::Differ(p.controls, r.pose.controls) || moved > (lively ? 0.02 : 0.15) || turn > (lively ? 100 : 1000) ||
                          (p.moving && (speed_change > 0.5 || now - r.sent_ms >= 1000));
        if (news) {
            r.sent_ms = now;
            r.pose = p;
            r.has_pose = true;
            session::Put(key, kPose, p);
            ++counters["poses_sent"];
        }
        if (now - r.care_ms > 1000) {
            r.care_ms = now;
            const CareWire c = CareOf(r.v);
            if (!r.has_care || std::memcmp(&c, &r.care, sizeof c) != 0) { r.care = c; r.has_care = true; session::Put(key, kCare, c); }
        }
    }

    std::string State(bool full) {
        int here = 0, enemy = 0, gone = 0, bound = 0, driven = 0;
        for (const auto& [v, cid] : here_) Ours(v) ? ++here : ++enemy;
        std::vector<std::array<i64, 8>> table, places;
        for (const auto& [k, r] : rows_) {
            gone += r.id.gone;
            bound += r.v != nullptr;
            driven += r.pose.driver != kNobody;
            const auto k64 = static_cast<i64>(k);
            table.push_back({k64, r.id.kind, r.id.gone, r.owner, r.pose.driver, static_cast<i64>(r.pose.pos[0] * 10), static_cast<i64>(r.pose.pos[1] * 10), static_cast<i64>(r.care.battery)});
            if (r.v && here_.contains(r.v)) places.push_back({k64, KindOf(r.v), At<u32>(r.v, 0x494), std::llround(Of(r.v).pos[0] / 4), std::llround(Of(r.v).pos[1] / 4), 0, 0, 0});
        }
        std::sort(table.begin(), table.end());
        std::sort(places.begin(), places.end());
        Json j;
        j.Raw("hash", Hex(Hash(table.data(), table.size() * sizeof table[0]))).Raw("place_hash", Hex(Hash(places.data(), places.size() * sizeof places[0])));
        j.Int("rows", static_cast<long long>(rows_.size())).Int("gone", gone).Int("rows_here", bound).Int("here", here).Int("enemies", enemy).Int("driven", driven);
        if (full) {
            j.Bool("acting", g_on).Int("following", static_cast<long long>(g_follow.size())).Num("worst_off", worst_off_, 2);
            j.Int("driven_into_me", g_hits);
            if (const Question& q = g_question; q.v) {
                Json a;
                a.Str("at", Fmt("0x%llx", reinterpret_cast<u64>(q.v))).Bool("yes", q.answer).Bool("taken", q.taken).Int("ms_ago", static_cast<long long>(NowMs() - q.ms));
                j.Raw("asked", '{' + a.Fields() + '}');
            }
            if (u8* v = At<u8*>(*Mgr, 0x7AD8)) j.Raw("seat", '{' + Show(v) + '}');
            if (pulled_) j.Raw("pulls", '{' + Show(pulled_) + '}');
            j.Int("engines", ride::Engines());
            j.Raw("ride", '{' + ride::State() + '}');
            worst_off_ = 0;
        }
        return j.Fields();
    }
    std::string Show(u8* v) const {
        const auto r = std::find_if(rows_.begin(), rows_.end(), [v](const auto& x) { return x.second.v == v; });
        const Transform& t = Of(v);
        Json j;
        j.Str("at", Fmt("0x%llx", reinterpret_cast<u64>(v))).Str("kind", KindOf(v) >= 0 && KindOf(v) <= 3 ? kKinds[KindOf(v)] : "?").Int("origin", At<i32>(v, 0x498)).Num("m", Dist(t.pos, g_world.pos), 1).Num("x", t.pos[0], 1).Num("y", t.pos[1], 1)
            .Num("z", t.pos[2], 1).Num("speed", At<float>(v, 0x518), 1).Num("life", At<float>(v, 0x910), 0).Num("battery", At<float>(v, 0x968), 0).Int("state", At<i32>(v, 0x4E4)).Num("lamps", At<float>(v, kLamps + 0x58), 1)
            .Raw("driver", Hex(DriverOf(v))).Bool("awake", Awake(v)).Int("area", At<u16>(v, 0x510)).Bool("taken", Taken(v));
        if (r != rows_.end()) j.Raw("key", Hex(r->first)).Int("owner", r->second.owner);
        return j.Fields();
    }

public:
    // For the garages: vehicle_garage.hpp.
    bool Here(const u8* v) const { return here_.contains(const_cast<u8*>(v)); }
    garage::Which RowOf(u8* v) const {
        for (const auto& [k, r] : rows_) if (r.v == v) return {k, r.id.token};
        const auto t = tokens_.find(v);
        return {0, t == tokens_.end() ? 0 : t->second.second};
    }
    Bytes Describe(u8* v, u32& token) {
        const auto here = here_.find(v);
        if (here == here_.end()) return {};
        const auto t = tokens_.try_emplace(v, session::Self(), 0u);
        if (t.second) t.first->second.second = ++token_;
        t.first->second.first = session::Self();             // the number may be another one since the last word
        IdentWire w = IdentOf(v, here->second);
        w.creator = t.first->second.first;
        token = w.token = t.first->second.second;
        Bytes b;
        Writer o(b);
        const PoseWire p = PoseOf(v);
        const CareWire care = CareOf(v);
        o.U8(kBuilt); o.Raw(&w, sizeof w); o.Raw(&p, sizeof p); o.Raw(&care, sizeof care);
        return b;
    }
    void Build(PlayerId by, const Bytes& told) { if (Mgr && *Mgr && !told.empty() && told[0] == kBuilt) Hear(*Mgr, by, told, NowMs()); }
    bool WasMade(u32 token) const { return std::any_of(rows_.begin(), rows_.end(), [token](const auto& x) { return x.second.id.token == token; }); }
    garage::Answer PutAway(u64 k, u32 token, PlayerId by) {
        auto it = k ? rows_.find(k) : std::find_if(rows_.begin(), rows_.end(), [token](const auto& x) { return x.second.id.token == token; });
        if (it == rows_.end()) {
            if (k) return garage::Answer::no;
            // Built just now: the host's game still makes it. If it never heard of it, or could not make it, there is none to take away.
            const auto a = std::find_if(asked_guest_.begin(), asked_guest_.end(), [token](const auto& x) { return static_cast<u32>(x.first) == token; });
            return a != asked_guest_.end() && NowMs() - a->second < 20000 ? garage::Answer::later : garage::Answer::yes;
        }
        Row& r = it->second;
        if (r.id.gone || (r.owner != by && r.pose.driver != kNobody) || (by != session::Self() && r.v && Mine(r.v))) return garage::Answer::no;
        const ObjKey key = MakeKey(kVehicle, it->first);
        if (r.owner != kHost) TakeBack(key, r);
        r.id.gone = 1;
        r.next_ms = 0;
        r.tries = 0;
        session::Put(key, kIdent, r.id);
        ++counters["put_away"];
        return garage::Answer::yes;
    }
    bool Touched(u8* v) {
        for (auto& [k, r] : rows_) {
            if (r.v != v) continue;
            if (r.owner != session::Self() && !r.id.gone) { r.used = true; r.care_ms = 0; }
            return true;
        }
        return false;
    }
    void Drop(u8* v) { if (Here(v)) { second_.insert(v); ++counters["second_removed"]; } }

    u8* With(PlayerId driver) const {
        const u8* m = Mgr ? *Mgr : nullptr;
        if (!m || !g_world.in || serial_ != g_world.serial) return nullptr;
        for (const auto& [k, r] : rows_) {
            if (!r.v || !r.has_pose) continue;
            if (const auto b = riders_.find(k); r.pose.driver != driver && (b == riders_.end() || b->second != driver)) continue;
            for (i32 i = 0; i < At<i32>(m, 0x7950) && i < 114; ++i) if (At<u8*>(m, 0x30 + i * 0x110 + 0xA0) == r.v) return r.v;   // the rows are a frame old
        }
        return nullptr;
    }
private:
    bool ready_ = false, baseline_ = false;
    u32 serial_ = 0, loads_ = 0, token_ = static_cast<u32>(GetTickCount64() * 2654435761u ^ GetCurrentProcessId());
    u64 since_ = 0, seat_ms_ = 0, off_ms_ = 0, next_owner_ = 0, puppet_until_ = 0;
    double worst_off_ = 0;
    u8* pulled_ = nullptr;                                   // the coffin board this player has on his line
    u8* puppet_ = nullptr;                                   // the vehicle the command "drive" moves
    float puppet_vel_[2]{};
    std::map<u64, Row> rows_;
    struct Camp { PoseWire pose; u64 told_ms = 0; int tries = 0; };
    std::unordered_map<u64, Camp> camps_;                    // guest: where the host's empty vehicles of enemies stand
    std::unordered_map<u64, PoseWire> stood_;                // host: where they were at the last look
    u64 camps_ms_ = 0;
    std::unordered_map<u8*, u64> here_;                      // this game's vehicles and their numbers, of this frame
    std::unordered_map<u8*, u64> saved_;                     // those that came with the save
    std::unordered_map<u8*, std::pair<u64, std::array<double, 3>>> first_;
    std::unordered_map<u8*, std::pair<PlayerId, u32>> tokens_;   // built by this player
    std::unordered_map<u8*, u64> guests_;                    // host: made for a guest
    std::unordered_map<u8*, u64> was_;                       // the row each vehicle of this world had
    std::unordered_map<u64, u64> by_cid_;                    // the same by number, which outlives the world
    std::unordered_map<u8*, u64> asked_, stray_;
    std::unordered_set<u64> taken_down_;                     // guest: vehicles he took away while the line was down
    std::unordered_set<u8*> second_;                         // made once too often, on their way out
    std::unordered_set<u8*> ridden_;                         // this player sat in them while the line was down
    std::unordered_map<u64, u64> asked_guest_;
    std::unordered_map<u64, CareWire> guest_care_;           // host: how a guest's new vehicle was when he told of it
    std::map<u64, PlayerId> riders_;                         // who sits beside the driver of which row
    std::unordered_map<u64, u64> rider_away_;                // host: since when he or the driver is not there
    u64 beside_ms_ = 0, alone_ms_ = 0, hits_ms_ = 0;
    const u8* under_ = nullptr;                              // the friend's vehicle he stood on in the last frame, and where it was
    Transform under_at_{};
    std::vector<std::pair<PlayerId, Bytes>> inbox_;
    std::map<PlayerId, Allowance> met_, built_;              // host: how many new vehicles each guest may still tell of
} g_vehicles;
}  // namespace

bool ride::Friends(const u8* v) { return g_on && Taken(v); }
u8* VehicleOf(PlayerId driver) { return g_vehicles.With(driver); }
bool garage::Here(const u8* v) { return g_vehicles.Here(v); }
garage::Which garage::RowOf(u8* v) { return g_vehicles.RowOf(v); }
Bytes garage::Describe(u8* v, u32& token) { return g_vehicles.Describe(v, token); }
void garage::Build(PlayerId by, const Bytes& told) { g_vehicles.Build(by, told); }
bool garage::Made(u32 token) { return g_vehicles.WasMade(token); }
garage::Answer garage::PutAway(u64 key, u32 token, PlayerId by) { return g_vehicles.PutAway(key, token, by); }
bool garage::Touched(u8* v) { return g_vehicles.Touched(v); }
void garage::Drop(u8* v) { g_vehicles.Drop(v); }
void shared_world::Led(const u8* v, const double* pos, const float* axes, const float* speed) {
    const u64 now = NowMs();
    Srw l(&g_lock, true);
    std::erase_if(g_led, [&](const EnemyDriven& x) { return x.v == v || now - x.ms >= kLedMs; });
    if (std::hypot(speed[0], speed[1]) < kNudge) return;
    EnemyDriven x{v, now, {}, {}};
    std::copy_n(pos, 3, x.pos);
    std::copy_n(axes, 9, x.r);
    g_led.push_back(x);
}
} // namespace st2
