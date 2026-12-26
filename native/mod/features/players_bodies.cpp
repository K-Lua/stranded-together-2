#include "players_bodies.hpp"

#include <mutex>
#include <unordered_map>

#include "../hook.hpp"
#include "../world.hpp"

namespace st2::bodies {
namespace {

using pose::Joint;
using pose::kJoints;

bind::Var<u8*> Streaming{"players", "StreamingManagerPtr"};
bind::Var<u8> EmptyPath{"players", "EmptyPathString"};
bind::Var<u8*> Entities{"players", "EntityManagerPtr"};
bind::Fn<void(u8* mgr, void* ref, void* path, const Guid* id)> Register{"players", "StreamingManager_Register"};
bind::Fn<void(u8* mgr, void* ref, char priority)> LoadRef{"players", "StreamingManager_Load"};
bind::Fn<bool(u8* sys, const Guid* id)> HasRoot{"players", "StreamingSystem_HasRoot"};
bind::Fn<u8*(u64 size)> EngineAlloc{"players", "EngineAlloc"};
bind::Fn<u8*(u8* mem, const Transform* t, u8* resource, const Guid* id)> SpawnInfo{"players", "EntitySpawnInfoCtor"};
bind::Fn<void(u8* info, void* source)> SpawnStart{"players", "EntitySpawnStart"};
bind::Fn<u8*(void* unused, const Guid* id)> FindEntity{"players", "FindEntityByGuid"};
bind::Fn<void(u8* e, const Transform* t)> SetTransform{"players", "EntitySetWorldTransform"};
bind::Fn<void(u8* e)> Propagate{"players", "EntityPropagateTransform"};
bind::Fn<void(u8* e, const Transform* t, bool ground, bool b)> PlaceEntity{"players", "EntityPlace"};
bind::Fn<void(u8* e, u8 rate)> SetRate{"players", "Entity_SetUpdateFrequency"};
bind::Fn<void(u8* e, bool a, bool b)> Wake{"players", "EntityRequestWake"};
bind::Fn<void(u8* e)> RemoveEntity{"players", "EntityRemoveAsync"};
bind::Fn<void(u8* model, float dt)> Animate{"players", "SkinnedModel_Animate"};
bind::Fn<void(u8* pose, i32 first, i32 count)> ModelMatrices{"players", "Pose_ModelMatrices"};
bind::Fn<void(u8* pose, void* boxes, void* bounds)> Bounds{"players", "Pose_Bounds"};
bind::Var<u8> ModelTable{"players", "SkinnedModel_vt"};
bind::Var<u8> TCollection{"players", "ObjectCollection_rtti"};
bind::Var<u8> TPlaceHolder{"players", "EntityPlaceHolder_rtti"};
bind::Var<u8> TResource{"players", "EntityResource_rtti"};
bind::Var<u8> TNetworkComponent{"players", "SequenceNetworkComponentResource_rtti"};
bind::Var<u8> TNetwork{"players", "SequenceNetworkResource_rtti"};
bind::Var<u8> TOrigin{"players", "SequenceOriginLocatorVariable_rtti"};
bind::Var<u8> TSpawnVariable{"players", "SpawnSetupSequenceEntityVariable_rtti"};
bind::Var<u8> TSpawnSetup{"players", "SpawnSetup_rtti"};

bind::Fn<u8*(void* container, const void* type)> FindComponent{"players", "EntityFindComponent"};
bind::Fn<u8*(u8* e, u8* resource, u8 replace)> CreateComponent{"players", "Entity_CreateComponent"};
bind::Fn<void(u8* e, u8* component, u8 a)> RemoveComponent{"players", "Entity_RemoveComponent"};
bind::Var<u8> TCapsule{"players", "CapsuleComponent_rtti"};

decltype(Animate)::Ptr o_animate;

// "xxxxxxxx-xxxx-..." as it lies in memory: the first three groups little-endian.
Guid Id(const char* s) {
    u8 b[16]{};
    int n = 0;
    for (const char* p = s; *p && n < 32; ++p) {
        if (*p == '-') continue;
        const int v = *p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10;
        b[n / 2] = static_cast<u8>(n % 2 ? b[n / 2] | v : v << 4);
        ++n;
    }
    std::swap(b[0], b[3]); std::swap(b[1], b[2]); std::swap(b[4], b[5]); std::swap(b[6], b[7]);
    Guid g;
    std::memcpy(&g, b, 16);
    return g;
}

struct Held {
    void* ref = nullptr;       // the engine's reference; must not move
    Load state = Load::none;
    u8* resource = nullptr;
    u64 since = 0;
    std::string why;
};
std::map<const Kind*, std::unique_ptr<Held>> g_held;

// Bodies let go while the engine was still making them (one frame, but up to a second was seen). Nobody would take them out of the
// world any more, and they would stand there until the next load.
struct Orphan { u8* info; Guid id; u64 asked_ms; u32 world; };
std::vector<Orphan> g_orphans;
void Release(u8* info) {
    if (InterlockedDecrement(reinterpret_cast<long*>(info + 8)) == 0) reinterpret_cast<void (*)(u8*, int)>((*reinterpret_cast<void***>(info))[0])(info, 1);
}
void ClearOrphans() {
    std::erase_if(g_orphans, [](const Orphan& o) {
        if (o.world != g_world.serial) return true;       // it went with its world; the request is left alone, it may name things of that world
        if (!g_world.in) return false;
        u8* e = FindEntity(nullptr, &o.id);
        const bool there = Usable(e);
        if (!there && !At<u8>(o.info, 0x173) && NowMs() - o.asked_ms < 20000) return false;
        Release(o.info);
        if (there) { RemoveEntity(e); Log("bodies: one that nobody wanted any more was taken out"); }
        return true;
    });
}

void* TypeOf(u8* object) {
    if (!Readable(object, 0x20)) return nullptr;
    void** table = *reinterpret_cast<void***>(object);
    if (reinterpret_cast<u8*>(table) < bind::Base() || reinterpret_cast<u8*>(table) > bind::Base() + 0x10000000) return nullptr;
    return reinterpret_cast<void* (*)(void*)>(table[0])(object);
}
bool Is(u8* object, const bind::Var<u8>& type) { return object && TypeOf(object) == type.at; }
// The things an array {i32 count, i32 capacity, T**} holds.
std::vector<u8*> List(u8* object, std::size_t off) {
    std::vector<u8*> v;
    if (!Readable(object + off, 16)) return v;
    const i32 n = At<i32>(object, off);
    u8** p = At<u8**>(object, off + 8);
    if (n <= 0 || n > 100000 || !Readable(p, static_cast<std::size_t>(n) * 8)) return v;
    v.assign(p, p + n);
    return v;
}
Guid IdOf(u8* object) { return At<Guid>(object, 0x10); }

// The character is no root of its own: it hangs in the cutscene it belongs to.
u8* FindResource(u8* root, const Guid& wanted, std::string& why) {
    why = "the root is no collection";
    if (!Is(root, TCollection)) return nullptr;
    int step = 0;
    const auto deeper = [&](int s) { if (s > step) step = s; };
    for (u8* holder : List(root, 0x38)) {
        if (!Is(holder, TPlaceHolder)) continue;
        deeper(1);
        u8* scene = At<u8*>(holder, 0x60);
        if (!Is(scene, TResource)) continue;
        if (IdOf(scene) == wanted) return scene;
        deeper(2);
        for (u8* component : List(scene, 0x48)) {
            if (!Is(component, TNetworkComponent)) continue;
            deeper(3);
            u8* network = At<u8*>(component, 0x20);
            if (!Is(network, TNetwork)) continue;
            deeper(4);
            for (u8* origin : List(network, 0x40)) {
                if (!Is(origin, TOrigin)) continue;
                deeper(5);
                for (u8* variable : List(origin, 0x20)) {
                    if (!Is(variable, TSpawnVariable)) continue;
                    deeper(6);
                    u8* setup = At<u8*>(variable, 0x68);
                    if (!Is(setup, TSpawnSetup)) continue;
                    deeper(7);
                    u8* found = At<u8*>(setup, 0x28);
                    if (Is(found, TResource) && IdOf(found) == wanted) return found;
                }
            }
        }
    }
    why = Fmt("not found in its scene (came to step %d of 7)", step);
    return nullptr;
}

// The game has one capsule description, the player's. The bodies get a copy of it in the layer that blocks people.
std::atomic<u8*> g_local_entity{nullptr};
double g_local_speed = 0;
u8* CapsuleResource() {
    static u8 *source = nullptr, *copy = nullptr;
    u8* sam = g_local_entity;
    u8* component = sam ? FindComponent(sam + 0xA0, TCapsule.at) : nullptr;
    u8* now = component ? At<u8*>(component, 0x30) : nullptr;
    if (!now || now == source) return now ? copy : nullptr;
    constexpr std::size_t kSize = 0x70;
    copy = new u8[kSize];                         // never freed: components of an unloaded world may still name it
    std::memcpy(copy, now, kSize);
    At<i32>(copy, 8) = kForever;
    At<u64>(copy, 0x10) ^= 0x5354320000000001ull;
    At<i32>(copy, 0x28) = 10;                     // blocks people
    source = now;
    return copy;
}

// ---------------------------------------------------------------- the pose hook, on whatever thread animates
constexpr std::size_t kMost = 64;
std::atomic<Body*> g_bodies[kMost];
std::atomic<u8*> g_models[kMost];
SRWLOCK g_table = SRWLOCK_INIT;            // shared while a pose is written, exclusive while a body goes
std::unordered_map<u8*, PosedPiece*> g_pieces;   // with the same lock
std::atomic<std::size_t> g_piece_count{0};
std::atomic<u8*> g_local{nullptr};
SRWLOCK g_local_lock = SRWLOCK_INIT;
pose::Pose g_local_pose;
std::atomic<u32> g_local_serial{0};

u8* CurrentPose(u8* model) {
    u8* p = model + 0xD0 + (At<u32>(model, 0x230) & 1) * 0xB0;
    const u8* skeleton = At<u8*>(p, 0x20);
    if (!skeleton || At<u32>(skeleton, 0x80) != pose::kHumanLayout || At<u32>(skeleton, 0x20) != kJoints) return nullptr;
    return At<u8*>(p, 0x38) - At<u8*>(p, 0x30) == kJoints * static_cast<std::ptrdiff_t>(sizeof(Joint)) ? p : nullptr;
}
// The same for any skeleton. nullptr: not one with that many joints.
u8* PiecePoseOf(u8* model, u32& joints) {
    u8* p = model + 0xD0 + (At<u32>(model, 0x230) & 1) * 0xB0;
    const u8* skeleton = At<u8*>(p, 0x20);
    joints = skeleton ? At<u32>(skeleton, 0x20) : 0;
    return joints && joints < 256 && At<u8*>(p, 0x30) && At<u8*>(p, 0x38) - At<u8*>(p, 0x30) == joints * static_cast<std::ptrdiff_t>(sizeof(Joint)) ? p : nullptr;
}
void ReadLocal(u8* model) {
    u8* p = CurrentPose(model);
    if (!p) return;
    const Joint* j = At<Joint*>(p, 0x30);
    const Joint* rest = At<Joint*>(At<u8*>(p, 0x20), 0x28);
    AcquireSRWLockExclusive(&g_local_lock);
    for (int i = 0; i < kJoints; ++i) g_local_pose.rot[static_cast<std::size_t>(i)] = j[i].rot;
    g_local_pose.hips = j[1].pos;
    g_local_pose.hands = 0;
    for (std::size_t i = 0; i < pose::kHands.size(); ++i) {
        const int k = pose::kHands[i];
        g_local_pose.hand[i] = j[k].pos;
        if (pose::Differ(j[k], rest[k])) g_local_pose.hands |= static_cast<u8>(1u << i);
    }
    ReleaseSRWLockExclusive(&g_local_lock);
    ++g_local_serial;
}
void WritePose(u8* model, const pose::Pose& from, float legs) {
    u8* p = CurrentPose(model);
    if (!p) return;
    Joint* j = At<Joint*>(p, 0x30);
    const Joint* bind = At<Joint*>(At<u8*>(p, 0x20), 0x28);
    for (int i = 1; i < kJoints; ++i) {
        if (pose::Sent(i)) j[i].rot = from.rot[static_cast<std::size_t>(i)];
        if (i == 1) { j[1].pos = {from.hips.x * legs, from.hips.y * legs, from.hips.z * legs}; continue; }
        j[i].pos = bind[i].pos;      // the body keeps its own proportions
        j[i].scale = bind[i].scale;
    }
    for (std::size_t i = 0; i < pose::kHands.size(); ++i) {
        const int k = pose::kHands[i];
        const bool moved = from.hands >> i & 1;
        j[k].rot = moved ? from.rot[static_cast<std::size_t>(k)] : bind[k].rot;
        if (moved) j[k].pos = from.hand[i];
    }
    ModelMatrices(p, 0, kJoints);
    At<u32>(p, 0x28) = 3;
    if (At<u32>(model, 0x358)) Bounds(p, model + 0x328, model + 0x300);
}
}  // namespace

void Animated(u8* model, bool& mine) {
    AcquireSRWLockShared(&g_table);
    for (std::size_t i = 0; i < kMost; ++i) {
        if (g_models[i].load(std::memory_order_relaxed) != model) continue;
        if (Body* b = g_bodies[i].load(std::memory_order_acquire)) {
            mine = true;
            pose::Pose p;
            AcquireSRWLockShared(&b->lock_);
            const bool has = b->has_pose_;
            if (has) p = b->pose_;
            ReleaseSRWLockShared(&b->lock_);
            if (has) { WritePose(model, p, b->kind.legs); ++b->animated; }
        }
        break;
    }
    ReleaseSRWLockShared(&g_table);
}

void PosedPiece::Write(u8* model, float dt) {
    u32 n = 0;
    u8* p = PiecePoseOf(model, n);
    AcquireSRWLockExclusive(&lock_);
    if (p && n == want_.joints) {
        Joint* j = At<Joint*>(p, 0x30);
        const Joint* rest = At<Joint*>(At<u8*>(p, 0x20), 0x28);
        std::vector<Joint> to(rest, rest + n);
        for (const auto& [k, q] : want_.rot) to[k].rot = q;
        for (const auto& [k, v] : want_.pos) to[k].pos = v;
        const float t = now_.size() == n ? 1 - std::exp(-10 * std::clamp(dt, 0.f, 1.f)) : 1;
        if (now_.size() != n) now_ = to;
        for (u32 i = 0; i < n; ++i) {
            now_[i].rot = pose::Blend(now_[i].rot, to[i].rot, t);
            now_[i].pos = pose::Blend(now_[i].pos, to[i].pos, t);
            j[i].rot = now_[i].rot;
            j[i].pos = now_[i].pos;
        }
        ModelMatrices(p, 0, static_cast<i32>(n));
        At<u32>(p, 0x28) = 3;
        if (At<u32>(model, 0x358)) Bounds(p, model + 0x328, model + 0x300);
    }
    ReleaseSRWLockExclusive(&lock_);
}
void AnimatedPiece(u8* model, float dt) {
    if (!g_piece_count.load(std::memory_order_relaxed)) return;
    AcquireSRWLockShared(&g_table);
    if (const auto it = g_pieces.find(model); it != g_pieces.end()) it->second->Write(model, dt);
    ReleaseSRWLockShared(&g_table);
}
PosedPiece::PosedPiece(u8* model) : model_(model) {
    AcquireSRWLockExclusive(&g_table);
    g_pieces[model] = this;
    g_piece_count = g_pieces.size();
    ReleaseSRWLockExclusive(&g_table);
}
PosedPiece::~PosedPiece() {
    AcquireSRWLockExclusive(&g_table);
    if (const auto it = g_pieces.find(model_); it != g_pieces.end() && it->second == this) g_pieces.erase(it);
    g_piece_count = g_pieces.size();
    ReleaseSRWLockExclusive(&g_table);
}
void PosedPiece::Set(pose::PiecePose p) {
    AcquireSRWLockExclusive(&lock_);
    if (p.empty()) p.joints = want_.joints;      // back to rest
    want_ = std::move(p);
    ReleaseSRWLockExclusive(&lock_);
}
bool JointsOf(u8* model, std::vector<Joint>& now, const Joint*& rest) {
    u32 n = 0;
    const u8* p = PiecePoseOf(model, n);
    if (!p) return false;
    const Joint* j = At<const Joint*>(p, 0x30);
    now.assign(j, j + n);
    rest = At<const Joint*>(At<const u8*>(p, 0x20), 0x28);
    return rest != nullptr;
}

namespace {
void OnAnimate(u8* model, float dt) {
    o_animate(model, dt);
    if (model == g_local.load(std::memory_order_relaxed)) { ReadLocal(model); return; }
    bool mine = false;
    Animated(model, mine);
    if (!mine) AnimatedPiece(model, dt);
}
}  // namespace

const std::vector<Kind>& Kinds() {
    static const std::vector<Kind> kinds = {
        {"sam", Id("130f2b85-09d9-dc4a-9696-83e765cf4689"), Id("da8898ed-bc1c-1848-a2f7-d78d16ebc156"), 1.f},
        {"tomorrow", Id("30527b0a-d974-1a45-b4ca-85785823abbe"), Id("aeec4a27-6e4c-7e48-96f3-f1a4275da35b"), 0.957f},
        {"fragile", Id("b31b142c-c428-4a4e-87f7-a46cd6e6147f"), Id("63f4eaf1-2704-8244-a625-6861e63f1359"), 0.951f},
        {"sam_casual", Id("09d714b0-7e03-9948-b3fe-6c8e02d19df4"), Id("8cdbcb45-2985-fe42-86d6-5998c0554d6a"), 1.f},
        {"porter", Id("fa24f251-524e-bf43-bf0d-bebe8245f3b9"), Id("b2369a61-1dc8-5d47-903c-370b0c4599c2"), 1.f},
    };
    return kinds;
}
const Kind* FindKind(const std::string& name) {
    for (const Kind& k : Kinds()) if (name == k.name) return &k;
    return nullptr;
}

Load Want(const Kind& k) {
    auto& h = g_held[&k];
    if (!h) h = std::make_unique<Held>();
    if (h->state == Load::ready || h->state == Load::failed) return h->state;
    u8* mgr = *Streaming;
    if (!mgr) return Load::none;
    if (h->state == Load::none) {
        u8* sys = At<u8*>(mgr, 0x578);
        if (!sys || !HasRoot(sys, &k.root)) { h->why = "this game has no such character"; LogError("bodies: %s: %s", k.name, h->why.c_str()); return h->state = Load::failed; }
        Register(mgr, &h->ref, EmptyPath.at, &k.root);
        LoadRef(mgr, &h->ref, 7);
        h->since = NowMs();
        return h->state = Load::loading;
    }
    const u64* box = static_cast<const u64*>(h->ref);
    if (box && static_cast<signed char>(box[1] >> 52) < 0) {
        u8* proxy = reinterpret_cast<u8*>(box[0]);
        if (u8* root = proxy ? At<u8*>(proxy, 0x20) : nullptr) {
            h->resource = FindResource(root, k.resource, h->why);
            h->state = h->resource ? Load::ready : Load::failed;
            if (h->resource) Log("bodies: %s loaded in %llu ms", k.name, NowMs() - h->since);
            else LogError("bodies: %s: %s", k.name, h->why.c_str());
            return h->state;
        }
    }
    if (NowMs() - h->since > 60000) { h->why = "it does not load"; LogError("bodies: %s: %s", k.name, h->why.c_str()); h->state = Load::failed; }
    return h->state;
}
std::string Why(const Kind& k) { const auto it = g_held.find(&k); return it == g_held.end() ? "" : it->second->why; }

bool OnFoot() {
    if (!g_world.player || !Usable(g_world.entity) || At<u8*>(g_world.entity, 0x80)) return false;   // +0x80: it hangs on something
    if (g_world.bit(0)) return false;                        // at a terminal: all have to stand at the same place there
    switch (At<i32>(g_world.player, 0x290 + 0x200)) {        // the action: rest, climb, rope, vehicle, zipline, fall, damage, avalanche, death, scene, rooms
        case 8: case 10: case 11: case 14: case 15: case 21: case 25: case 30: case 34: case 35: case 36: case 37: return false;
        default: return true;
    }
}
bool Usable(u8* e) { const u64 f = e ? At<u64>(e, 0x98) : 0; return (f >> 28 & 1) && !(f >> 29 & 1); }

bool Body::Adopt(u8* e) {
    u8* model = At<u8*>(e, 0xC8);
    if (!model || At<u8*>(model, 0) != ModelTable.at || !CurrentPose(model)) {
        LogError("bodies: %s came without a human's skeleton", kind.name);
        return false;
    }
    SetRate(e, 6);
    Wake(e, true, true);
    AcquireSRWLockExclusive(&g_table);
    for (std::size_t i = 0; i < kMost; ++i) {
        if (g_bodies[i]) continue;
        g_bodies[i] = this;
        g_models[i] = model;
        break;
    }
    ReleaseSRWLockExclusive(&g_table);
    model_ = model;
    entity_ = e;
    static u32 serials = 0;
    serial_ = ++serials;
    Log("bodies: %s is there after %llu ms", kind.name, NowMs() - asked_ms_);
    return true;
}
void Body::Solid(const Transform& t, bool may) {
    static const bool wanted = g_set.on("players.solid", true);
    if (!wanted) return;
    const u64 now = NowMs();
    double head[3];
    solid::Look l;
    l.side = std::hypot(t.pos[0] - g_world.pos[0], t.pos[1] - g_world.pos[1]);
    l.up = t.pos[2] - g_world.pos[2];
    l.speed = std::max(speed_.Step(now, t.pos), g_local_speed);
    // Lying, sitting and crouching have no upright capsule: the head joint of someone who stands is 1.6 m up.
    l.fit = may && g_world.phase == Phase::world && OnFoot() && Head(head) && head[2] - t.pos[2] > 1.3;
    if (!rule_.Step(now, l)) {
        if (capsule_) RemoveComponent(entity_, capsule_, 1);
        capsule_ = nullptr;
        return;
    }
    if (!capsule_) {
        if (solid_tries_ >= 3) return;
        u8* resource = CapsuleResource();
        if (!resource) return;
        capsule_ = CreateComponent(entity_, resource, 0);
        if (!capsule_) { ++solid_tries_; LogError("bodies: %s gets no capsule", kind.name); return; }
    }
    u8* mover = At<u8*>(capsule_, 0x60);
    if (!mover || !At<u8>(capsule_, 0x5C)) return;
    void** table = At<void**>(mover, 0);
    alignas(16) const float still[4]{};
    reinterpret_cast<void (*)(u8*, const Transform*, u8, u8)>(table[0x48 / 8])(mover, &t, 0, 0);
    reinterpret_cast<void (*)(u8*, const float*)>(table[0x100 / 8])(mover, still);    // or it falls
}
bool Body::Place(const Transform& t, bool jump, bool on_foot) {
    if (entity_) {
        // Looked up again: the world may have dropped it without asking.
        if (FindEntity(nullptr, &id) != entity_ || !Usable(entity_)) { Log("bodies: %s is gone", kind.name); Remove(); return false; }
        if (jump) PlaceEntity(entity_, &t, false, false);
        else { SetTransform(entity_, &t); Propagate(entity_); }
        if (At<u64>(entity_, 0x98) >> 9 & 1) Wake(entity_, true, true);
        Solid(t, on_foot && !jump);
        return true;
    }
    if (info_) {
        u8* e = FindEntity(nullptr, &id);
        const bool failed = At<u8>(info_, 0x173) != 0;
        if (!(e && Usable(e)) && !failed && NowMs() - asked_ms_ < 20000) return false;
        Release(info_);
        info_ = nullptr;
        if (e && Usable(e)) {
            if (Adopt(e)) return true;
            RemoveEntity(e);
        } else LogError("bodies: %s was not made (%s)", kind.name, failed ? "refused" : "too late");
        ++tries_;
        return false;
    }
    if (tries_ >= 3 || Want(kind) != Load::ready) return false;
    if (FindEntity(nullptr, &id)) return false;       // the engine ends itself when an identity exists twice
    u8* mem = EngineAlloc(0x200);
    if (!mem) return false;
    info_ = SpawnInfo(mem, &t, g_held[&kind]->resource, &id);
    At<u8>(info_, 0x99) = 0;                          // not onto the ground: the place is known
    InterlockedIncrement(reinterpret_cast<long*>(info_ + 8));
    asked_ms_ = NowMs();
    asked_world_ = g_world.serial;
    SpawnStart(info_, nullptr);
    return false;
}
void Body::Show(const pose::Pose& p, const pose::Vec&) {
    AcquireSRWLockExclusive(&lock_);
    pose_ = p;
    has_pose_ = true;
    ReleaseSRWLockExclusive(&lock_);
}
void Body::Remove() {
    AcquireSRWLockExclusive(&g_table);
    for (std::size_t i = 0; i < kMost; ++i) if (g_bodies[i] == this) { g_models[i] = nullptr; g_bodies[i] = nullptr; }
    ReleaseSRWLockExclusive(&g_table);
    model_ = nullptr;
    if (info_) {
        g_orphans.push_back({info_, id, asked_ms_, asked_world_});
        info_ = nullptr;
        return;
    }
    // By identity: what the world has dropped already must not be touched.
    u8* e = *Entities ? FindEntity(nullptr, &id) : nullptr;
    if (e && Usable(e)) RemoveEntity(e);
    entity_ = capsule_ = nullptr;
}
bool Body::Head(double out[3]) const {
    u8* p = entity_ && model_ ? CurrentPose(model_) : nullptr;
    const float* m = p ? At<float*>(p, 0x40) : nullptr;          // model matrices, 3 rows of 4
    if (!p || At<u8*>(p, 0x48) - At<u8*>(p, 0x40) < kJoints * 0x30) return false;
    m += pose::kHead * 12;
    const Transform& t = At<Transform>(entity_, 0xE8);
    for (int i = 0; i < 3; ++i) out[i] = t.pos[i] + t.rot[i] * m[3] + t.rot[3 + i] * m[7] + t.rot[6 + i] * m[11];   // its rows are the axes
    return true;
}
std::string Body::Describe() const {
    if (!entity_) return info_ ? "being made" : tries_ >= 3 ? "cannot be made" : "waiting";
    return Fmt("in the world, %u poses%s", animated.load(), capsule_ ? ", solid" : "");
}
void Forget() {}

bool Setup() { return hook::Install(Animate, &OnAnimate, &o_animate); }
void Observe(u8* e) {
    ClearOrphans();
    g_local_entity = Usable(e) ? e : nullptr;
    static solid::Speed speed;
    if (e) g_local_speed = speed.Step(NowMs(), g_world.pos);
    u8* model = Usable(e) ? At<u8*>(e, 0xC8) : nullptr;
    g_local = model && At<u8*>(model, 0) == ModelTable.at ? model : nullptr;
}
bool Local(pose::Pose& out, u32& serial) {
    const u32 now = g_local_serial;
    if (now == serial || !g_local.load()) return false;
    AcquireSRWLockShared(&g_local_lock);
    out = g_local_pose;
    ReleaseSRWLockShared(&g_local_lock);
    serial = now;
    return true;
}
} // namespace st2::bodies
