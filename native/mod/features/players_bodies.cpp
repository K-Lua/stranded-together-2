// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "players_bodies.hpp"

#include <mutex>
#include <set>
#include <string_view>
#include <unordered_map>

#include "../characters.hpp"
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
bind::Var<u8> TResource{"players", "EntityResource_rtti"};
bind::Fn<u8*(void* unused, const Guid* id)> FindObject{"players", "FindObjectByUUID"};
bind::Fn<void(u8* resource)> InitResource{"players", "EntityResource_Init"};

bind::Fn<u8*(void* container, const void* type)> FindComponent{"players", "EntityFindComponent"};
bind::Fn<u8*(u8* e, u8* resource, u8 replace)> CreateComponent{"players", "Entity_CreateComponent"};
bind::Fn<void(u8* e, u8* component, u8 a)> RemoveComponent{"players", "Entity_RemoveComponent"};
bind::Fn<void(u8* controller, u8 on)> ShowPart{"players", "ArtPartController_SetVisible"};
bind::Fn<void(u8* child, u8* parent, const Guid* mount, u8 remove_with_parent)> AttachTo{"players", "Entity_SetParentAndAttachToHelperByUUID"};
bind::Fn<void(u8* e, u8 on, u8 a)> SetCollision{"players", "Entity_SetCollision"};
bind::Fn<void(u8* e, u8 on)> SetVisible{"players", "Entity_SetVisible"};
bind::Var<u8> TCapsule{"players", "CapsuleComponent_rtti"};
bind::Var<SRWLOCK> TreeLock{"players", "g_EntityTreeLock"};
bind::Var<u8> TMeshAlpha{"players", "DSMeshAlphaComponent_rtti"};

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

// Where each character of characters.hpp is found: a root the game can load, and the character's description in what comes with it.
struct Source { const char *key, *root, *resource; u8 covers = 0; };
constexpr Source kSources[] = {
    {"sam", "130f2b85-09d9-dc4a-9696-83e765cf4689", "da8898ed-bc1c-1848-a2f7-d78d16ebc156"},
    {"tomorrow", "30527b0a-d974-1a45-b4ca-85785823abbe", "aeec4a27-6e4c-7e48-96f3-f1a4275da35b"},
    {"fragile", "b31b142c-c428-4a4e-87f7-a46cd6e6147f", "63f4eaf1-2704-8244-a625-6861e63f1359"},
    {"sam_casual", "130f2b85-09d9-dc4a-9696-83e765cf4689", "61aaf1f7-0c43-594c-95b4-b47654f9846f"},
    {"porter", "fa24f251-524e-bf43-bf0d-bebe8245f3b9", "b2369a61-1dc8-5d47-903c-370b0c4599c2"},
    {"sam_home", "86d6d42b-a440-ed11-a378-b4969171402e", "d72608c0-e15b-9c47-8c1a-0b9d03695f15"},
    {"sam_jacket", "51816bb6-a5d9-954a-9018-594b03607e9d", "5377a448-311d-0043-a14d-d6422d7b0916"},
    {"sam_coat", "bf21d8d7-27fa-744f-868e-b75059e6675e", "09eef5f0-d623-5241-aa58-1084da6b2dc0"},
    {"sam_bridges", "02fe3eb8-9ed3-9142-8f3b-537357736e33", "b2e43703-8901-bd48-90db-d40b2bef4619"},
    {"tomorrow_dress", "2b6f99a3-1d67-2b4e-838e-1cbf0abc66a7", "941d6c65-0569-1845-ae65-d6e640cd81fe"},
    {"tomorrow_jacket", "e380a702-8cd8-0542-8c92-97b209708dba", "c0612ef8-118d-4a40-946a-9209935237d1"},
    {"fragile_suit", "e05aeb79-f79a-ec42-9d68-edc9bba4638b", "13a2d80c-a290-7a47-adf9-a33babf5790e"},
    {"fragile_coat", "8e0e8815-4de1-0646-a762-2eda2daf0162", "11892801-0e64-8245-85e1-aadf1a655861", kHat},
    {"fragile_jacket", "a050e09d-45d8-7940-a040-f16f1d65397f", "6e093d02-e3f3-fd47-a46e-5e1b97976235"},
    {"rainy", "253a8ed3-d12c-a44e-ad6d-47badfff04c6", "03ee0043-9f11-9e46-b6ad-e646d2f4af34"},
    {"rainy_raincoat", "7243b257-b8ed-944a-a592-9d86f77ab3c8", "cdb3981c-5114-1546-b77d-70df8058cca9", kHat},
    {"rainy_jacket", "e05aeb79-f79a-ec42-9d68-edc9bba4638b", "04245c08-359a-2a4d-8ee3-0e351d7bd269"},
    {"tarman", "c522b13c-85ab-1b44-8e9b-1725bdb5b3c6", "541ef5b9-5398-eb4f-b7af-37ee04bc2cef", kHat},
    {"tarman_jacket", "74a7a77f-a2fd-4a4a-815c-c38b9cfa1201", "1d0d8cc4-82cd-0a44-8a00-f5429569032a", kHat},
    {"die_hardman", "74a7a77f-a2fd-4a4a-815c-c38b9cfa1201", "371c2fbd-8ce3-0841-a8dc-8c16424ddfed"},
    {"die_hardman_jacket", "74a7a77f-a2fd-4a4a-815c-c38b9cfa1201", "8f21dc20-5bc3-df45-a4ff-d6252b173e12"},
    {"deadman", "6750bd9d-4358-c84b-aeef-9ace082cda49", "d93dce43-97f6-ca43-8036-36bfc6773962"},
    {"deadman_coat", "797d3999-7e9a-cf40-8293-e9f3d2c60e1c", "b8c9e14e-370e-b94d-9d3e-08e0508643a9"},
    {"heartman", "3155ed7d-a9df-f241-aacf-caf71b73a197", "3f0dd6fb-728b-5444-84fa-95a3f731d7de"},
    {"heartman_jacket", "74a7a77f-a2fd-4a4a-815c-c38b9cfa1201", "4812407f-170a-4140-8492-f9dd3f6b8846"},
    {"doctor", "c4e65eaf-37f6-3344-baa2-e98953c1d7b3", "35f46539-715c-7444-88cc-5fc98cc9fbee"},
    {"lockne", "29db8799-c2ad-614a-800c-e90ab2b52ab4", "1355008c-3c69-9642-bc8f-410158025ec6"},
    {"charlie", "6af5ea4a-7d20-f44c-a5c1-8cc332a12ff4", "f465a54a-80f4-2e46-9ee6-bcd0655eeddb"},
    {"president", "873416c5-f6c1-c74f-9736-2065eb6209f1", "e166852d-1bb4-d047-9847-6183e0558569"},
    {"neil", "a47b7d65-fd60-0d4b-bb7c-f4112f045ddb", "e01475d1-f701-9242-86ee-eba6b265e1b1"},
    {"neil_suit", "fbeb9a1f-5b6c-1f4e-b784-66237a004345", "784a6f7f-eb0b-f34b-b0a5-b98c073575af"},
    {"lucy", "b7f847ec-6881-794d-9148-262067cc10a9", "6da61d93-d1d1-c54d-a1df-39eec5fdc980"},
    {"amelie", "90d3323a-f9ff-764d-86a6-7d816bc3dcf4", "f09f967f-024a-7242-a8bd-64b98c97703f"},
    {"higgs", "5864f1bf-cc74-bf4a-a2d7-b992405b7c6b", "6a3e0d72-3766-2343-abea-d20d720cef8c", kHat | kFace},
    {"higgs_armor", "a44b8e96-8ac5-4b4f-b1e6-b80f799ad89a", "90a39ba6-cb07-3745-b4fd-27e73ff7a228"},
    {"adventurer", "b556c558-c793-d441-8df6-d32166e639f3", "927732b7-5798-204d-9aa7-b76650a9d60c"},
    {"pizza_chef", "1ed8fd20-5c2d-bb4f-bad4-63035e0e899f", "98bd3ca0-fb6d-1843-9f18-de4cbd9f946f", kHat},
    {"official", "9d212ac7-6c59-ad4e-924d-5ff31583a09b", "37a3adab-6b43-c94c-bc2e-6a285f9031aa"},
    {"bridges_guard", "0bf9b080-17ea-7043-bf49-664798f3906d", "13ab2f07-8677-a24d-b67f-2eaad399ee85", kHat | kFace},
    {"bandit", "235fad06-e1bc-8c47-afd5-1dd899d6c05f", "4a2da99b-2d0e-3e4e-a93f-91ac72020e21", kHat | kFace},
    {"skeleton", "5008b3af-17c3-3347-971e-6c09dc9762c3", "dbce8073-b041-984c-af26-9c6c84602713", kHat | kFace},
    {"ghost_mech", "fa3df4e3-b789-3249-9115-896b13ba3ebb", "cd31da17-fc37-6f48-906d-72308da65dc6", kHat | kFace},
    {"ghost_mech_robe", "7c7eb178-55f5-7945-a9e5-81a7c27ab558", "1c561b90-bbf4-f143-adfa-e62bf5ce04d9", kHat | kFace},
};
constexpr bool SameKeys() {
    if constexpr (std::size(kSources) != std::size(kCharacters)) return false;
    for (std::size_t i = 0; i < std::size(kSources); ++i) if (std::string_view(kSources[i].key) != kCharacters[i].key) return false;
    return true;
}
static_assert(SameKeys(), "every character the launcher offers has a source, in the same order");

struct Held {
    bool worn = false;         // the local player had it on: its textures are loaded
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
// Down the first base types, as the engine's own test does.
bool IsA(u8* object, const bind::Var<u8>& base) {
    void* type = object ? TypeOf(object) : nullptr;
    for (int i = 0; type && i < 32; ++i) {
        if (type == base.at) return true;
        if (At<u8>(type, 4) != 4 || !At<u8>(type, 6)) return false;
        type = *At<void**>(type, 0x58);
    }
    return false;
}
std::string TypeName(u8* object) {
    void* type = TypeOf(object);
    const char* n = type ? At<const char*>(type, 0x40) : nullptr;
    return n ? n : "";
}

// The description a character is made from. Actors of the story only draw; people of the world also think, talk and fight, so of those
// a copy is used that has nothing but what draws.
u8* FindResource(const Kind& k, std::string& why) {
    why = "the character is not in what was loaded";
    u8* source = FindObject(nullptr, &k.resource);
    if (!IsA(source, TResource)) return nullptr;
    why = "it has nothing to draw";
    const i32 n = At<i32>(source, 0x48);
    u8** list = At<u8**>(source, 0x50);
    if (n <= 0 || n > 1000 || !Readable(list, static_cast<std::size_t>(n) * 8)) return nullptr;
    static const std::set<std::string> draws = {"SkinnedModelResource", "ArtPartsDataResource", "ArtPartsVariationResource", "StencilBufferComponentResource",
        "ExternalAnimationComponentResource", "FootPlacementComponentResource", "LodDistanceOverrideComponentResource", "DSPlayerTakeOverStateComponentResource"};
    std::vector<u8*> keep;
    bool model = false;
    for (i32 i = 0; i < n; ++i) {
        const std::string type = list[i] ? TypeName(list[i]) : "";
        model |= type == "SkinnedModelResource";
        if (draws.contains(type)) keep.push_back(list[i]);
    }
    if (!model) return nullptr;
    if (keep.size() == static_cast<std::size_t>(n) && Is(source, TResource)) return source;
    why = "no plain description is loaded";
    static const Guid backpack = Id("bd0f4072-feff-ea4a-a861-c1ec5603fff0");      // Sam's: always there
    u8* plain = Is(source, TResource) ? source : FindObject(nullptr, &backpack);
    if (!Is(plain, TResource)) return nullptr;
    why = "no memory";
    return Describe(plain, {k.resource.a ^ 0x5354320000000002ull, k.resource.b}, keep);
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
std::vector<Joint> g_local_rest;           // his rest pose, with the same lock
std::atomic<u32> g_local_serial{0};
Body* g_worn = nullptr;                    // the body the local player sees as himself, with g_table
std::array<Joint, kJoints> g_fitted[2];    // what each of the two poses of Sam's own model was given for it; only his animation uses these two
bool g_was_fitted = false;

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
    // Nothing moved him in this update, and what is there is our own work of an earlier one: the pose we have still holds.
    if (g_was_fitted) for (const auto& f : g_fitted) if (!std::memcmp(j + 1, f.data() + 1, (kJoints - 1) * sizeof(Joint))) return;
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
    if (g_local_rest.empty() && rest) g_local_rest.assign(rest, rest + kJoints);
    ReleaseSRWLockExclusive(&g_local_lock);
    ++g_local_serial;
}
void WritePose(u8* model, const pose::Pose& from, const pose::Fit& fit) {
    u8* p = CurrentPose(model);
    if (!p) return;
    fit.Apply(from, At<Joint*>(p, 0x30));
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
            SRWLOCK* const lock = b->worn_ ? &g_local_lock : &b->lock_;
            AcquireSRWLockShared(lock);
            const bool has = b->worn_ ? g_local_serial != 0 : b->has_pose_;
            if (has) p = b->worn_ ? g_local_pose : b->pose_;
            ReleaseSRWLockShared(lock);
            if (has) { WritePose(model, p, *b->fit_); ++b->animated; }
        }
        break;
    }
    ReleaseSRWLockShared(&g_table);
}

// The local Sam. While another body is seen in his place, his own, unseen one gets its proportions: his gear hangs on these joints.
void OwnAnimated(u8* model) {
    ReadLocal(model);
    g_was_fitted = false;
    AcquireSRWLockShared(&g_table);
    u8* p = g_worn && g_worn->seen_ && !g_worn->fit_->Same() ? CurrentPose(model) : nullptr;
    if (p) {
        WritePose(model, g_local_pose, *g_worn->fit_);
        std::copy_n(At<Joint*>(p, 0x30), kJoints, g_fitted[At<u32>(model, 0x230) & 1].begin());
        g_was_fitted = true;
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
u8* SkeletonOf(u8* model) {
    if (u8* whole = At<u8*>(model, 0x2F8)) return whole;
    u8* resource = At<u8*>(model, 0x30);
    return resource ? reinterpret_cast<u8* (*)(u8*)>((*reinterpret_cast<void***>(resource))[0x38 / 8])(resource) : nullptr;
}
Guid JointName(u8* model, i32 joint) {
    u8* skeleton = model ? SkeletonOf(model) : nullptr;
    const u8* entry = skeleton ? At<const u8*>(skeleton, 0x40) : nullptr;
    const u32 n = entry ? At<u32>(skeleton, 0x4C) : 0;
    for (u32 i = 0; i < n && i < 65536; ++i, entry += 0x18)
        if (At<u32>(entry, 0x14) && At<i32>(entry, 0x10) == joint) return At<Guid>(entry, 0);
    return {};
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
    if (model == g_local.load(std::memory_order_relaxed)) { OwnAnimated(model); return; }
    bool mine = false;
    Animated(model, mine);
    if (!mine) AnimatedPiece(model, dt);
}
}  // namespace

const std::vector<Kind>& Kinds() {
    static const std::vector<Kind> kinds = [] {
        std::vector<Kind> v;
        for (const Source& s : kSources) v.push_back({s.key, Id(s.root), Id(s.resource), s.covers});
        return v;
    }();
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
        if (proxy && At<u8*>(proxy, 0x20)) {
            h->resource = FindResource(k, h->why);
            h->state = h->resource ? Load::ready : Load::failed;
            if (h->resource) { h->why.clear(); Log("bodies: %s loaded in %llu ms", k.name, NowMs() - h->since); }
            else LogError("bodies: %s: %s", k.name, h->why.c_str());
            return h->state;
        }
    }
    if (NowMs() - h->since > 60000) { h->why = "it does not load"; LogError("bodies: %s: %s", k.name, h->why.c_str()); h->state = Load::failed; }
    return h->state;
}
std::string Why(const Kind& k) { const auto it = g_held.find(&k); return it == g_held.end() ? "" : it->second->why; }

u8* Describe(u8* plain, const Guid& id, const std::vector<u8*>& components) {
    u8* r = EngineAlloc(0xB8);
    u8** list = reinterpret_cast<u8**>(EngineAlloc(components.size() * 8));
    if (!r || !list) return nullptr;
    std::copy(components.begin(), components.end(), list);
    // As its constructor does, except that it keeps its components while it sleeps and does not fall asleep with its parent.
    std::memset(r, 0, 0xB8);                         // +0x0C 0: did not come from a file
    At<u8*>(r, 0) = At<u8*>(plain, 0);
    At<i32>(r, 0x08) = kForever;
    At<Guid>(r, 0x10) = id;
    At<u8>(r, 0x20) = 6;                             // update rate
    At<float>(r, 0x24) = 3.402823466e38f;            // updated at any distance
    At<u8>(r, 0x39) = At<u8>(r, 0x3B) = 1;           // asleep it can be seen; its collision group counts
    At<i32>(r, 0x48) = At<i32>(r, 0x4C) = static_cast<i32>(components.size());
    At<u8**>(r, 0x50) = list;
    InitResource(r);
    return r;
}

bool OnFoot() {
    if (!g_world.player || !Usable(g_world.entity) || At<u8*>(g_world.entity, 0x80)) return false;   // +0x80: it hangs on something
    if (g_world.bit(0)) return false;                        // at a terminal: all have to stand at the same place there
    switch (At<i32>(g_world.player, 0x290 + 0x200)) {        // the action: rest, climb, rope, vehicle, zipline, fall, damage, avalanche, death, scene, rooms
        case 8: case 10: case 11: case 14: case 15: case 21: case 25: case 30: case 34: case 35: case 36: case 37: return false;
        default: return true;
    }
}
bool Usable(u8* e) { const u64 f = e ? At<u64>(e, 0x98) : 0; return (f >> 28 & 1) && !(f >> 29 & 1); }

// Tomorrow's suit comes with bare hands, its gloves are there but hidden.
static void PutOnGloves(u8* e) {
    u8* parts = At<u8*>(e, 0xD8);
    u8* resource = parts ? At<u8*>(parts, 0x30) : nullptr;
    u8* controllers = parts ? At<u8*>(parts, 0x58) : nullptr;
    const u32* names = resource ? At<const u32*>(resource, 0x90) : nullptr;
    if (!names || !controllers) return;
    for (i32 i = 0; i < std::min(At<i32>(resource, 0x88), At<i32>(parts, 0x50)); ++i)
        if (names[i] == 0x37D113D0 || names[i] == 0x01DD9D3E) ShowPart(controllers + i * 0x30, names[i] == 0x37D113D0);
}
bool Body::Adopt(u8* e) {
    u8* model = At<u8*>(e, 0xC8);
    if (!model || At<u8*>(model, 0) != ModelTable.at || !CurrentPose(model)) {
        LogError("bodies: %s came without a human's skeleton", kind.name);
        return false;
    }
    if (!fit_) fit_ = std::make_unique<pose::Fit>(rest_.data(), At<Joint*>(At<u8*>(CurrentPose(model), 0x20), 0x28));
    SetRate(e, 6);
    Wake(e, true, true);
    if (std::string_view(kind.name) == kRecommendedCharacter) PutOnGloves(e);
    AcquireSRWLockExclusive(&g_table);
    if (worn_) g_worn = this;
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
    there_ms_ = NowMs();
    fades_ = false;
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
    return Make(t);
}
// Like the pieces of his gear: a child of Sam, updated after him in the same frame, and gone with him.
bool Body::HangOn(u8* sam) {
    const Guid root = JointName(At<u8*>(sam, 0xC8), 0);
    if (!root) return false;
    SetVisible(entity_, 0);
    SetCollision(entity_, 0, 0);
    AttachTo(entity_, sam, &root, 1);
    return At<u8*>(entity_, 0x80) == sam;
}
// What is Sam's fades with him when the camera comes close: his gear has a component for it that follows the parent's. So get the body and
// what belongs to it, its head.
void Body::Fade(u8* sam) {
    std::array<u8*, 16> all{entity_};
    std::size_t n = 1;
    AcquireSRWLockShared(&*TreeLock);
    for (u8* c = At<u8*>(entity_, 0x88); c && n < all.size(); c = At<u8*>(c, 0x90)) all[n++] = c;
    ReleaseSRWLockShared(&*TreeLock);
    u8* fades = FindComponent(sam + 0xA0, TMeshAlpha.at);
    for (std::size_t i = 0; i < n; ++i)
        if (!fades || (!FindComponent(all[i] + 0xA0, TMeshAlpha.at) && !CreateComponent(all[i], At<u8*>(fades, 0x30), 0))) LogError("bodies: %s does not fade near the camera", kind.name);
}
bool Body::Wear(u8* sam) {
    worn_ = true;
    if (!entity_) {
        if (!Make(At<Transform>(sam, 0xE8))) return false;
        if (!HangOn(sam)) { LogError("bodies: %s cannot be worn", kind.name); Remove(); tries_ = 3; }
        return false;
    }
    if (FindEntity(nullptr, &id) != entity_ || !Usable(entity_) || At<u8*>(entity_, 0x80) != sam) { Log("bodies: %s is gone", kind.name); Remove(); return false; }
    if (At<u64>(entity_, 0x98) >> 9 & 1) Wake(entity_, true, true);
    // Its textures come after it. And should it ever stand still while Sam moves, he is the one to be seen.
    if (const u32 n = animated; n != followed_) { followed_ = n; followed_sam_ = g_local_serial; }
    bool& known = g_held[&kind]->worn;            // after a load they are still there
    if (animated < 3 || (!known && NowMs() - there_ms_ < 700)) return false;
    known = true;
    if (!fades_) { fades_ = true; Fade(sam); }
    return g_local_serial - followed_sam_ < 10;
}
void Body::Display(bool on) {
    seen_ = on;
    if (entity_ && (At<u64>(entity_, 0x98) >> 1 & 1) != static_cast<u64>(on)) SetVisible(entity_, on);
}
bool Body::Make(const Transform& t) {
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
        // One that loads but cannot be made counts as not there from now on: its player is drawn as Sam then.
        if (++tries_ >= 3 && &kind != &Kinds()[0]) { Held& h = *g_held[&kind]; h.state = Load::failed; h.why = "it cannot be made"; }
        return false;
    }
    if (tries_ >= 3 || Want(kind) != Load::ready) return false;
    AcquireSRWLockShared(&g_local_lock);
    rest_ = g_local_rest;
    ReleaseSRWLockShared(&g_local_lock);
    if (rest_.empty()) return false;                  // all poses are Sam's: his own proportions are needed to fit them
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
void Body::Show(const pose::Pose& p) {
    AcquireSRWLockExclusive(&lock_);
    pose_ = p;
    has_pose_ = true;
    ReleaseSRWLockExclusive(&lock_);
}
void Body::Remove() {
    AcquireSRWLockExclusive(&g_table);
    if (g_worn == this) g_worn = nullptr;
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
    seen_ = false;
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
