// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Two players in one truck. docs/re/ride.md.
//
// In this game nobody drives a friend's truck: it is a copy that follows his. So the game may let the local player get on it as on any
// other, with its own prompt, animation, camera and way out, and only what would make him the driver is taken from him: he sits on the other
// side, the truck listens to the friend instead of his pad, and his hands lie on his thighs. The place is an offset from the seat in the truck
// itself, so it holds at any speed.
#include "../hook.hpp"
#include "../json.hpp"
#include "../world.hpp"
#include "players_bodies.hpp"
#include "players_pose.hpp"
#include "ride.hpp"
#include "ride_engine.hpp"

namespace st2::ride {
namespace {
bind::Var<u8*> PlayerSystem{"vehicles", "PlayerSystemPtr"};
bind::Fn<u64(u8* state, u8* v)> SideOn{"vehicles", "PlayerRide_SideOn"};
bind::Fn<u64(u8* plugin)> SideOff{"vehicles", "PlayerRide_SideOff"};
bind::Fn<void(u8* controller, float dt)> Driving{"vehicles", "PlayerDriving_Update"};
bind::Fn<void(u8* pose, i32 first, i32 count)> ModelMatrices{"players", "Pose_ModelMatrices"};
struct alignas(16) Link { u64 name[2]; float m[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; };
bind::Fn<bool(u8* resource, const Link* link, u8* skeleton, i32* joint, float* out)> ResolveLink{"gear", "SkinnedModelResource_ResolveLink"};
bind::Fn<bool(u8* main_model, u8* skeleton, const Link* link, i32* joint, float* out)> ResolveInParts{"gear", "ArtPartsMainModel_ResolveLink"};
u64 (*o_side_on)(u8*, u8*) = nullptr;
u64 (*o_side_off)(u8*) = nullptr;
void (*o_driving)(u8*, float) = nullptr;
void (*o_matrices)(u8*, i32, i32) = nullptr;

constexpr i32 kLeft = 0, kRight = 1;
std::atomic<u8*> g_truck{nullptr}, g_mover{nullptr}, g_controller{nullptr};
std::atomic<u8*> g_seat{nullptr};              // the mover that holds this player in any vehicle
std::atomic<u64> g_on_ms{0}, g_off_ms{0};
std::atomic<u8*> g_model{nullptr};             // the local Sam's, while his hands are to be moved
std::atomic<float> g_hands{0};
std::atomic<bool> g_company{false};             // somebody sits beside this player, who drives
SRWLOCK g_lock = SRWLOCK_INIT;
Controls g_friend, g_own;                      // with the lock
float g_beside = 0;

void Reset() {
    g_truck = nullptr;
    g_mover = nullptr;
    g_controller = nullptr;
    g_model = nullptr;
    g_hands = 0;
    g_on_ms = g_off_ms = 0;
    g_beside = 0;
}
u64 OnSideOn(u8* state, u8* v) {
    const u64 side = o_side_on(state, v);
    Reset();
    u8* mover = At<u8*>(state, 0xB0);
    g_seat = mover ? At<u8*>(mover, 8) : nullptr;
    if (!Friends(v)) return side;
    AcquireSRWLockExclusive(&g_lock);
    g_friend = {};
    ReleaseSRWLockExclusive(&g_lock);
    g_mover = g_seat.load();
    g_controller = At<u8*>(v, 0x5C0);
    g_on_ms = NowMs();
    g_truck = v;
    return kLeft;
}
// Each goes down on the side he sits on, not over the other one. Unless something stands there: the game then takes another side.
u64 OnSideOff(u8* plugin) {
    if (g_truck) g_off_ms = NowMs();
    else if (!g_company) return o_side_off(plugin);
    u8* s = *PlayerSystem;
    const u8 ordered = std::exchange(At<u8>(s, 0x2264BC), u8{1});
    const i32 side = std::exchange(At<i32>(s, 0x2264C0), g_truck ? kLeft : kRight);
    const u64 is = o_side_off(plugin);
    At<u8>(s, 0x2264BC) = ordered;
    At<i32>(s, 0x2264C0) = side;
    return is;
}
void OnDriving(u8* c, float dt) {
    if (g_truck && c == g_controller) {
        AcquireSRWLockShared(&g_lock);
        const Controls f = g_friend;
        ReleaseSRWLockShared(&g_lock);
        Write(c, f);
        return;
    }
    o_driving(c, dt);
    AcquireSRWLockExclusive(&g_lock);
    g_own = {At<float>(c, 0x08), At<float>(c, 0x0C), At<float>(c, 0x10), At<float>(c, 0x14), At<float>(c, 0x38), At<u16>(c, 0x24)};
    ReleaseSRWLockExclusive(&g_lock);
}
// The last thing an animation does. What is changed here goes to the others as well: his pose is read after it.
void OnMatrices(u8* p, i32 first, i32 count) {
    if (u8* model = g_model.load(std::memory_order_relaxed); model && (p == model + 0xD0 || p == model + 0x180) && first == 0 && count == pose::kJoints) {
        const u8* skeleton = At<u8*>(p, 0x20);
        if (skeleton && At<u32>(skeleton, 0x80) == pose::kHumanLayout && At<pose::Joint*>(skeleton, 0x28)) pose::RestHands(At<pose::Joint*>(p, 0x30), At<pose::Joint*>(skeleton, 0x28), g_hands);
    }
    o_matrices(p, first, count);
}
}  // namespace

bool Setup() {
    return hook::Install(SideOn, &OnSideOn, &o_side_on) & hook::Install(SideOff, &OnSideOff, &o_side_off) & hook::Install(Driving, &OnDriving, &o_driving) &
           hook::Install(ModelMatrices, &OnMatrices, &o_matrices);
}
void Forget() { Reset(); g_seat = nullptr; }
u8* Carrier() { return g_truck; }
void Company(bool is) { g_company = is; }
void Follow(const Controls& c) {
    AcquireSRWLockExclusive(&g_lock);
    g_friend = c;
    ReleaseSRWLockExclusive(&g_lock);
}
Controls Own() {
    AcquireSRWLockShared(&g_lock);
    const Controls c = g_own;
    ReleaseSRWLockShared(&g_lock);
    return c;
}
void Step(const u8* seat) {
    u8* truck = g_truck;
    if (!truck) return;
    const u64 now = NowMs(), on = now - g_on_ms, off = g_off_ms ? now - g_off_ms : 0;
    if (seat != truck && (on > 1000 || off)) { Reset(); return; }
    u8* mover = g_mover;
    const bool out = g_off_ms != 0;
    g_beside = kBeside * (out ? 1 - Eased(off, 0, kOutTo) : Eased(on, kInFrom, kInTo));
    if (mover && (At<u8>(mover, 0x7F0) == 1 || At<u8>(mover, 0x7F0) == 2)) At<float>(mover, 0x870) = g_beside;
    g_hands = out ? 1 - Eased(off, 0, kHandsOutTo) : Eased(on, kHandsFrom, kHandsTo);
    g_model = g_hands > 0 && g_world.entity ? At<u8*>(g_world.entity, 0xC8) : nullptr;
}
i32 SeatJoint(u8* v) {
    static u8* of = nullptr;
    static u64 name[2]{};
    static i32 joint = -1;
    const u8* mover = g_seat;
    if (!mover || !v || At<u8>(mover, 0x7F0) != 2) return -1;
    if (of == v && !std::memcmp(name, mover + 0x880, sizeof name)) return joint;
    of = v;
    std::memcpy(name, mover + 0x880, sizeof name);
    joint = -1;
    u8* model = At<u8*>(v, 0xC8);
    u8* skeleton = model ? bodies::SkeletonOf(model) : nullptr;
    u8* resource = model ? At<u8*>(model, 0x30) : nullptr;
    if (!skeleton || !resource || !(name[0] | name[1])) return -1;
    Link l{{name[0], name[1]}};
    alignas(32) float m[16];
    i32 at = -1;
    u8* parts = At<u8*>(resource, 0x60);
    u8* main = parts ? At<u8*>(parts, 0x20) : nullptr;
    if (main ? ResolveInParts(main, skeleton, &l, &at, m) : ResolveLink(resource, &l, skeleton, &at, m)) joint = at;
    Log("ride: the seat %016llx%016llx hangs on joint %d", name[1], name[0], joint);
    return joint;
}
bool JointPlace(const u8* e, i32 joint, double* pos, float* axes) {
    const u8* model = At<const u8*>(e, 0xC8);
    if (!model || joint < 0) return false;
    const u8* p = model + 0xD0 + (At<u32>(model, 0x230) & 1) * 0xB0;
    const float* m = At<const float*>(p, 0x40);              // model matrices, 3 rows of 4
    if (!m || At<const u8*>(p, 0x48) - At<const u8*>(p, 0x40) < (joint + 1) * 0x30) return false;
    pose::OnJoint(m + joint * 12, &At<double>(e, 0xE8), &At<float>(e, 0x100), pos, axes);
    return true;
}
std::string State() {
    const u8* truck = g_truck;
    if (!truck) return "\"passenger\":false";
    const u8* mover = g_mover;
    Json j;
    j.Bool("passenger", true).Num("beside", g_beside, 3).Num("hands", g_hands, 2).Int("on_ms", static_cast<long long>(NowMs() - g_on_ms)).Int("attach", mover ? At<u8>(mover, 0x7F0) : -1);
    j.Str("mover", Fmt("0x%llx", reinterpret_cast<u64>(mover)));
    return j.Fields();
}

} // namespace st2::ride
