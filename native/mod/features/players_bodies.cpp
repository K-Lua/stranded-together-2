// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "players_bodies.hpp"

#include <mutex>
#include <set>
#include <span>
#include <string_view>
#include <unordered_map>

#include "../characters.hpp"
#include "../hook.hpp"
#include "../world.hpp"
#include "players_rules.hpp"

namespace st2::bodies {
namespace {

using pose::Joint;
using pose::kJoints;

bind::Var<u8*> Streaming{"players", "StreamingManagerPtr"};
bind::Var<u8> EmptyPath{"players", "EmptyPathString"};
bind::Var<u8*> Entities{"players", "EntityManagerPtr"};
bind::Fn<void(u8* mgr, void* ref, void* path, const Guid* id)> Register{"players", "StreamingManager_Register"};
bind::Fn<void(u8* mgr, void* ref, char priority)> LoadRef{"players", "StreamingManager_Load"};
bind::Fn<void(void* unused, void* ref)> ReleaseRef{"players", "StreamingRef_Release"};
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
bind::Fn<void(u8* e, u8 on)> RunInMenus{"players", "Entity_RunInMenus"};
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
bind::Fn<float*(u8* mover, float* out)> MoverMatrix{"players", "PhysicsCharacterMoverRigidBody_GetMatrix"};
bind::Fn<Transform*(u8* mover, Transform* out, u64 more)> MoverWhere{"players", "PhysicsCharacterMover_GetTransform"};
bind::Fn<void(u8* wheel, u8* vehicle, float dt)> SpinWheel{"players", "VehicleWheel_UpdateSpin"};
bind::Fn<float*(u8* bodies, float* place, const u8* id)> BodyPlace{"players", "PhysicsBodies_GetPosition"};
bind::Fn<float*(u8* bodies, float* turn, const u8* id)> BodyTurn{"players", "PhysicsBodies_GetRotation"};
bind::Fn<void(float* out, const float* turn)> TurnMatrix{"players", "Quat_ToMatrix"};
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
constexpr pose::Vec kHerHead{0, 0.012f, 0.025f};       // her eyes are higher than his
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
    void* ref = nullptr;       // the engine's reference; must not move
    Load state = Load::none;
    u8* resource = nullptr;
    u64 since = 0;
    players::Slow slow;
    players::Unused unused{NowMs()};
    std::vector<std::pair<Guid, u64>> made;   // what was made from it and when it was asked for; until it is gone for certain
    std::string why;
};
std::map<const Kind*, std::unique_ptr<Held>> g_held;
constexpr u64 kPatience = 20000;           // ms: what the engine has not made by then does not come any more

// Bodies let go while the engine was still making them (one frame, but up to a second was seen). Nobody would take them out of the
// world any more, and they would stand there until the next load.
struct Orphan { u8* info; Guid id; u64 asked_ms; u32 world; };
std::vector<Orphan> g_orphans;
void Release(u8* info) {
    if (InterlockedDecrement(reinterpret_cast<long*>(info + 8)) == 0) reinterpret_cast<void (*)(u8*, int)>((*reinterpret_cast<void***>(info))[0])(info, 1);
}
// By identity, whatever became of the world meanwhile: a moment of darkness counts as a new world too, and takes nothing out of the old one.
// An identity is never used twice, so nothing else can be meant.
void ClearOrphans() {
    if (!g_world.in) return;
    std::erase_if(g_orphans, [](const Orphan& o) {
        u8* e = FindEntity(nullptr, &o.id);
        const bool there = Usable(e);
        if (!there && !At<u8>(o.info, 0x173) && NowMs() - o.asked_ms < kPatience) return false;
        if (o.world == g_world.serial) Release(o.info);   // else the request is left alone, it may name things of a world that is gone
        if (there) { RemoveEntity(e); Log("bodies: one that nobody wanted any more was taken out"); }
        return true;
    });
}
// Bodies whose player is gone, unseen and with their capsule far away, until no wheel can ask for it any more.
struct Leaving { Guid id; solid::Parting parting; };
std::vector<Leaving> g_leaving;
void ClearLeaving() {
    if (!g_world.in) return;                          // as above
    const u64 now = NowMs();
    std::erase_if(g_leaving, [&](Leaving& l) {
        if (!l.parting.Over(now)) return false;
        if (u8* e = FindEntity(nullptr, &l.id); e && Usable(e)) RemoveEntity(e);
        return true;
    });
}
// Loaded again when somebody wants him.
void ReleaseUnused() {
    static u64 next = 0;
    const u64 now = NowMs();
    if (now < next) return;
    next = now + 1000;
    for (auto it = g_held.begin(); it != g_held.end();) {
        Held& h = *it->second;
        if (*Entities) std::erase_if(h.made, [&](const auto& m) { return now - m.second > kPatience && !FindEntity(nullptr, &m.first); });
        if (!h.unused.Over(now, !g_world.in || !h.made.empty())) { ++it; continue; }
        if (h.ref) ReleaseRef(nullptr, &h.ref);
        Log("bodies: %s given back, nobody uses it", it->first->name);
        it = g_held.erase(it);
    }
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
    static u64 copies = 0;                            // a character that comes back gets another one: the first names things that are gone
    return Describe(plain, {k.resource.a ^ (0x5354320000000002ull + (++copies << 8)), k.resource.b}, keep);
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
std::vector<Joint> g_local_rest;           // Sam's rest pose; game thread
// A Sam who can have another body in his place: [0] the local player's, [1] the second one, whom the game shows in its menus.
}  // namespace
struct Wearer {
    std::atomic<u8*> model{nullptr};
    SRWLOCK lock = SRWLOCK_INIT;           // pose
    pose::Pose pose;
    std::atomic<u32> serial{0};
    Body* worn = nullptr;                  // with g_table
    std::array<Joint, kJoints> fitted[2];  // what each of the two poses of his own model was given for it; only his animation uses these two
    bool was_fitted = false;
};
namespace {
Wearer g_sams[2];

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
void ReadLocal(Wearer& s, u8* model) {
    u8* p = CurrentPose(model);
    if (!p) return;
    const Joint* j = At<Joint*>(p, 0x30);
    // Nothing moved him in this update, and what is there is our own work of an earlier one: the pose we have still holds.
    if (s.was_fitted) for (const auto& f : s.fitted) if (!std::memcmp(j + 1, f.data() + 1, (kJoints - 1) * sizeof(Joint))) return;
    const Joint* rest = At<Joint*>(At<u8*>(p, 0x20), 0x28);
    HoldSrw hold(&s.lock, HoldSrw::exclusive);
    for (int i = 0; i < kJoints; ++i) s.pose.rot[static_cast<std::size_t>(i)] = j[i].rot;
    s.pose.hips = j[1].pos;
    s.pose.hands = 0;
    for (std::size_t i = 0; i < pose::kHands.size(); ++i) {
        const int k = pose::kHands[i];
        s.pose.hand[i] = j[k].pos;
        if (pose::Differ(j[k], rest[k])) s.pose.hands |= static_cast<u8>(1u << i);
    }
    ++s.serial;
}
void WritePose(u8* model, const pose::Pose& from, const pose::Fit& fit, const pose::Vec& head = {}) {
    u8* p = CurrentPose(model);
    if (!p) return;
    Joint* j = At<Joint*>(p, 0x30);
    fit.Apply(from, j);
    const pose::Vec way = pose::Rotate(j[pose::kHead].rot, head);
    j[pose::kHead].pos = {j[pose::kHead].pos.x + way.x, j[pose::kHead].pos.y + way.y, j[pose::kHead].pos.z + way.z};
    ModelMatrices(p, 0, kJoints);
    At<u32>(p, 0x28) = 3;
    if (At<u32>(model, 0x358)) Bounds(p, model + 0x328, model + 0x300);
}
}  // namespace

void Animated(u8* model, bool& mine) {
    HoldSrw table(&g_table, HoldSrw::shared);
    for (std::size_t i = 0; i < kMost; ++i) {
        if (g_models[i].load(std::memory_order_relaxed) != model) continue;
        if (Body* b = g_bodies[i].load(std::memory_order_acquire)) {
            mine = true;
            pose::Pose p;
            Wearer* const sam = b->worn_ < 0 ? nullptr : &g_sams[b->worn_];
            bool has;
            {
                HoldSrw hold(sam ? &sam->lock : &b->lock_, HoldSrw::shared);
                has = sam ? sam->serial != 0 : b->has_pose_;
                if (has) p = sam ? sam->pose : b->pose_;
            }
            if (has) { WritePose(model, p, *b->fit_); ++b->animated; }
        }
        break;
    }
}

// While another body is seen in his place, his own, unseen one gets its proportions: his gear hangs on these joints, caps and masks on the head.
void OwnAnimated(Wearer& s, u8* model) {
    ReadLocal(s, model);
    s.was_fitted = false;
    HoldSrw table(&g_table, HoldSrw::shared);
    u8* p = s.worn && s.worn->seen_ && !s.worn->fit_->Same() ? CurrentPose(model) : nullptr;
    if (p) {
        WritePose(model, s.pose, *s.worn->fit_, s.worn->head_);
        std::copy_n(At<Joint*>(p, 0x30), kJoints, s.fitted[At<u32>(model, 0x230) & 1].begin());
        s.was_fitted = true;
    }
}

void PosedPiece::Write(u8* model, float dt) {
    u32 n = 0;
    u8* p = PiecePoseOf(model, n);
    HoldSrw hold(&lock_, HoldSrw::exclusive);
    if (p && n == want_.joints) {
        Joint* j = At<Joint*>(p, 0x30);
        const Joint* rest = At<Joint*>(At<u8*>(p, 0x20), 0x28);
        std::vector<Joint> to(rest, rest + n);
        for (const auto& [k, q] : want_.rot) if (k < n) to[k].rot = q;      // the numbers came from another PC
        for (const auto& [k, v] : want_.pos) if (k < n) to[k].pos = v;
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
}
// The one it hangs on was animated before it, in this same update.
void PosedPiece::Follow(u8* model) {
    u32 n = 0;
    u8* p = PiecePoseOf(model, n);
    u8* on = At<u8*>(At<u8*>(model, 0x48), 0x80);             // asked every time: gone with its entity
    u8* body = on ? At<u8*>(on, 0xC8) : nullptr;
    u8* from = p && body && At<u8*>(body, 0) == ModelTable.at ? CurrentPose(body) : nullptr;
    if (!from) return;
    Joint* j = At<Joint*>(p, 0x30);
    const Joint* its = At<Joint*>(from, 0x30);
    if (map_.empty()) { if (n == kJoints) std::copy_n(its, kJoints, j); }
    else for (const auto& [to, k] : map_) if (to < n && k < kJoints) j[to] = its[k];
    ModelMatrices(p, 0, static_cast<i32>(n));
    At<u32>(p, 0x28) = 3;
    if (At<u32>(model, 0x358)) Bounds(p, model + 0x328, model + 0x300);
}
void AnimatedPiece(u8* model, float dt) {
    if (!g_piece_count.load(std::memory_order_relaxed)) return;
    HoldSrw table(&g_table, HoldSrw::shared);
    if (const auto it = g_pieces.find(model); it != g_pieces.end()) { if (it->second->follows_) it->second->Follow(model); else it->second->Write(model, dt); }
}
PosedPiece::PosedPiece(u8* model, const std::vector<JointPair>* from_body) : model_(model), follows_(from_body != nullptr) {
    if (from_body) map_ = *from_body;
    HoldSrw table(&g_table, HoldSrw::exclusive);
    g_pieces[model] = this;
    g_piece_count = g_pieces.size();
}
PosedPiece::~PosedPiece() {
    HoldSrw table(&g_table, HoldSrw::exclusive);
    if (const auto it = g_pieces.find(model_); it != g_pieces.end() && it->second == this) g_pieces.erase(it);
    g_piece_count = g_pieces.size();
}
void PosedPiece::Set(pose::PiecePose p) {
    HoldSrw hold(&lock_, HoldSrw::exclusive);
    if (p.empty()) p.joints = want_.joints;      // back to rest
    want_ = std::move(p);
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
    for (Wearer& s : g_sams) if (model == s.model.load(std::memory_order_relaxed)) { OwnAnimated(s, model); return; }
    bool mine = false;
    Animated(model, mine);
    if (mine) return;
    AnimatedPiece(model, dt);
    if (const auto others = g_on_animated.load(std::memory_order_relaxed)) others(model);
}
}  // namespace

const std::vector<Kind>& Kinds() {
    static const std::vector<Kind> kinds = [] {
        std::vector<Kind> v;
        for (const Source& s : kSources) v.push_back({s.key, Id(s.root), Id(s.resource), s.covers, std::string_view(s.key).starts_with("tomorrow") ? kHerHead : pose::Vec{}});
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
    h->unused.Use(NowMs());
    if (h->state == Load::ready || h->state == Load::failed) return h->state;
    u8* mgr = *Streaming;
    if (!mgr) return Load::none;
    if (h->state == Load::none) {
        u8* sys = At<u8*>(mgr, 0x578);
        if (!sys || !HasRoot(sys, &k.root)) { h->why = "this game has no such character"; LogError("bodies: %s: %s", k.name, h->why.c_str()); return h->state = Load::failed; }
        Register(mgr, &h->ref, EmptyPath.at, &k.root);
        LoadRef(mgr, &h->ref, 7);
        if (!h->since) h->since = NowMs();
        h->slow.Asked(NowMs());
        h->state = Load::loading;
    }
    const u64* box = static_cast<const u64*>(h->ref);
    if (box && static_cast<signed char>(box[1] >> 52) < 0) {
        u8* proxy = reinterpret_cast<u8*>(box[0]);
        if (proxy && At<u8*>(proxy, 0x20)) {
            h->resource = FindResource(k, h->why);
            h->state = h->resource ? Load::ready : Load::failed;
            h->slow.There();
            if (h->resource) { h->why.clear(); Log("bodies: %s loaded in %llu ms", k.name, NowMs() - h->since); }
            else LogError("bodies: %s: %s", k.name, h->why.c_str());
            return h->state;
        }
    }
    if (!h->slow.Late(NowMs())) return h->state;
    if (h->why.empty()) { h->why = "it does not load"; LogError("bodies: %s: %s, asked for again every %llu s", k.name, h->why.c_str(), players::Slow::kAgain / 1000); }
    if (h->slow.Again(NowMs())) { ReleaseRef(nullptr, &h->ref); h->ref = nullptr; h->state = Load::none; }
    return Load::failed;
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
    head_ = pose::FromHead(At<Joint*>(At<u8*>(CurrentPose(model), 0x20), 0x28), kind.head);
    SetRate(e, 6);
    Wake(e, true, true);
    if (std::string_view(kind.name) == kRecommendedCharacter) PutOnGloves(e);
    {
        HoldSrw table(&g_table, HoldSrw::exclusive);
        if (worn_ >= 0) g_sams[worn_].worn = this;
        for (std::size_t i = 0; i < kMost; ++i) {
            if (g_bodies[i]) continue;
            g_bodies[i] = this;
            g_models[i] = model;
            break;
        }
    }
    model_ = model;
    entity_ = e;
    static u32 serials = 0;
    serial_ = ++serials;
    there_ms_ = NowMs();
    fades_ = false;
    animated = 0;
    hidden_.clear();
    if (has_pose_) WritePose(model, pose_, *fit_);   // out of sight it is not animated, and it has to come up with a pose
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
    if (!rule_.Step(now, l)) { PutAway(); return; }
    put_away_ = false;
    if (!capsule_) {
        if (solid_tries_ >= 3) return;
        u8* resource = CapsuleResource();
        if (!resource) return;
        capsule_ = CreateComponent(entity_, resource, 0);
        if (!capsule_) { ++solid_tries_; LogError("bodies: %s gets no capsule", kind.name); return; }
    }
    MoveCapsule(t);
}
void Body::MoveCapsule(const Transform& t) {
    u8* mover = At<u8*>(capsule_, 0x60);
    if (!mover || !At<u8>(capsule_, 0x5C)) return;
    void** table = At<void**>(mover, 0);
    alignas(16) const float still[4]{};
    reinterpret_cast<void (*)(u8*, const Transform*, u8, u8)>(table[0x48 / 8])(mover, &t, 0, 0);
    reinterpret_cast<void (*)(u8*, const float*)>(table[0x100 / 8])(mover, still);    // or it falls
}
// Never deleted while the body lives (solid::Parting says why), but far below everything. Held there in every frame: it would fall, and
// the engine puts it back to the body when that is placed anew.
void Body::PutAway() {
    if (!capsule_) return;
    if (!std::exchange(put_away_, true)) { away_ = At<Transform>(entity_, 0xE8); away_.pos[2] -= 1000; }
    MoveCapsule(away_);
}
static std::size_t Children(u8* e, std::span<u8*> out) {
    HoldSrw tree(&*TreeLock, HoldSrw::shared);
    std::size_t n = 0;
    for (u8* c = At<u8*>(e, 0x88); c && n < out.size(); c = At<u8*>(c, 0x90)) out[n++] = c;
    return n;
}
// An entity of its own that is drawn one update before the rest of him comes up: not to be seen until he moves.
void Body::Face(bool on) {
    if (on && hidden_.empty()) return;
    std::array<u8*, 8> kids{};
    const std::size_t n = Children(entity_, kids);
    for (std::size_t i = 0; i < n; ++i) {
        const Guid& own = At<Guid>(kids[i], 0x10);
        if (on ? std::erase(hidden_, own) == 0 : !(At<u64>(kids[i], 0x98) >> 1 & 1)) continue;
        if (!on) hidden_.push_back(own);
        SetVisible(kids[i], on);
    }
    if (on) hidden_.clear();
}
bool Body::Place(const Transform& t, bool jump, bool on_foot) {
    if (entity_) {
        // Looked up again: the world may have dropped it without asking.
        if (FindEntity(nullptr, &id) != entity_ || !Usable(entity_)) { Log("bodies: %s is gone", kind.name); Remove(); return false; }
        if (At<u64>(entity_, 0x98) >> 9 & 1) Wake(entity_, true, true);
        const bool up = std::exchange(below_, false);
        if (up) Face(false);
        else if (animated >= 2) Face(true);
        if (jump || up) PlaceEntity(entity_, &t, false, false);
        else { SetTransform(entity_, &t); Propagate(entity_); }
        Solid(t, on_foot && !jump);
        return animated >= 6 || NowMs() - there_ms_ > 500;   // or a hat and a mask would be there a moment before him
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
    const std::size_t n = 1 + Children(entity_, std::span(all).subspan(1));
    u8* fades = FindComponent(sam + 0xA0, TMeshAlpha.at);
    for (std::size_t i = 0; i < n; ++i)
        if (!fades || (!FindComponent(all[i] + 0xA0, TMeshAlpha.at) && !CreateComponent(all[i], At<u8*>(fades, 0x30), 0))) LogError("bodies: %s does not fade near the camera", kind.name);
}
bool Body::Wear(u8* sam, bool menu) {
    worn_ = menu ? 1 : 0;
    Wearer& s = g_sams[worn_];
    if (menu) {
        u8* model = At<u8*>(sam, 0xC8);
        s.model = model && At<u8*>(model, 0) == ModelTable.at ? model : nullptr;
    }
    if (!entity_) {
        if (!Make(At<Transform>(sam, 0xE8))) return false;
        if (!HangOn(sam)) { LogError("bodies: %s cannot be worn", kind.name); Remove(); tries_ = 3; }
        return false;
    }
    if (FindEntity(nullptr, &id) != entity_ || !Usable(entity_) || At<u8*>(entity_, 0x80) != sam) { Log("bodies: %s is gone", kind.name); Remove(); return false; }
    if (menu && !(At<u64>(entity_, 0x98) >> 40 & 1)) RunInMenus(entity_, 1);      // the world stands still meanwhile
    if (At<u64>(entity_, 0x98) >> 9 & 1) Wake(entity_, true, true);
    // Should it ever stand still while Sam moves, he is the one to be seen.
    if (const u32 n = animated; n != followed_) { followed_ = n; followed_sam_ = s.serial; }
    if (animated < 2) return false;
    if (!fades_ && !menu) { fades_ = true; Fade(sam); }
    return s.serial - followed_sam_ < 10;
}
void Body::Display(bool on) {
    seen_ = on;
    if (entity_ && (At<u64>(entity_, 0x98) >> 1 & 1) != static_cast<u64>(on)) SetVisible(entity_, on);
}
bool Body::Make(const Transform& t) {
    if (info_) {
        u8* e = FindEntity(nullptr, &id);
        const bool failed = At<u8>(info_, 0x173) != 0;
        if (!(e && Usable(e)) && !failed && NowMs() - asked_ms_ < kPatience) return false;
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
    rest_ = g_local_rest;
    if (rest_.empty()) return false;                  // all poses are Sam's: his own proportions are needed to fit them
    if (FindEntity(nullptr, &id)) return false;       // the engine ends itself when an identity exists twice
    u8* mem = EngineAlloc(0x200);
    if (!mem) return false;
    // It comes with its arms spread and is seen before anything can be done about it: so below the ground, and it comes up with one.
    Transform out = t;
    below_ = worn_ < 0;
    if (below_) out.pos[2] -= 30;
    info_ = SpawnInfo(mem, &out, g_held[&kind]->resource, &id);
    At<u8>(info_, 0x99) = 0;                          // not onto the ground: the place is known
    InterlockedIncrement(reinterpret_cast<long*>(info_ + 8));
    asked_ms_ = NowMs();
    asked_world_ = g_world.serial;
    g_held[&kind]->made.push_back({id, asked_ms_});
    SpawnStart(info_, nullptr);
    return false;
}
void Body::Show(const pose::Pose& p) {
    HoldSrw hold(&lock_, HoldSrw::exclusive);
    pose_ = p;
    has_pose_ = true;
}
void Body::Remove() {
    {
        HoldSrw table(&g_table, HoldSrw::exclusive);
        for (Wearer& s : g_sams) if (s.worn == this) s.worn = nullptr;
        if (worn_ == 1) g_sams[1].model = nullptr;
        for (std::size_t i = 0; i < kMost; ++i) if (g_bodies[i] == this) { g_models[i] = nullptr; g_bodies[i] = nullptr; }
    }
    model_ = nullptr;
    if (info_) {
        g_orphans.push_back({info_, id, asked_ms_, asked_world_});
        info_ = nullptr;
        return;
    }
    // By identity: what the world has dropped already must not be touched.
    u8* e = *Entities ? FindEntity(nullptr, &id) : nullptr;
    if (e && Usable(e)) {
        if (capsule_ && e == entity_) {
            PutAway();
            SetVisible(e, 0);
            g_leaving.push_back({id, {}});
        } else RemoveEntity(e);
    }
    entity_ = capsule_ = nullptr;
    put_away_ = seen_ = false;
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
    return Fmt("in the world, %u poses%s", animated.load(), !capsule_ ? "" : put_away_ ? ", let through" : ", solid");
}
// A wheel asks the mover it touched last where that is now, to know how fast it runs over it, also in the moment in which the mover has left the
// world and is not yet deleted. The game does not look, and crashes. So this is its function once more for the capsules, with that look, and all
// of it under one hold of the lock the mover's body goes under. For one that is gone: the point it touched has not moved, which is also what the
// game takes for a wheel without a mover. On the threads of the physics.
thread_local const u8* t_wheel = nullptr;
void (*o_spin_wheel)(u8*, u8*, float) = nullptr;
void OnSpinWheel(u8* wheel, u8* vehicle, float dt) {
    t_wheel = wheel;
    o_spin_wheel(wheel, vehicle, dt);
    t_wheel = nullptr;
}
Transform* (*o_mover_where)(u8*, Transform*, u64) = nullptr;
std::atomic<unsigned> g_asked_gone{0};
Transform* OnMoverWhere(u8* mover, Transform* out, u64 more) {
    if (At<void*>(At<u8*>(mover, 0), 0x1D0) != reinterpret_cast<void*>(MoverMatrix.at)) return o_mover_where(mover, out, more);
    alignas(16) float turn[4] = {0, 0, 0, 1}, at[4]{}, m[16]{};
    double origin[3]{};
    bool there = false;
    {
        HoldSrw hold(mover + 0xD0, HoldSrw::shared);
        const u8* body = At<u8*>(mover, 0xD8);
        const u8* world = At<u8*>(mover, 0x58);
        if (body && world) {
            there = true;
            BodyTurn(At<u8*>(body, 0x18) + 0x1C0, turn, body + 0x90);
            BodyPlace(At<u8*>(body, 0x18) + 0x1C0, at, body + 0x90);
            std::memcpy(origin, world + 0xF0, sizeof origin);
        }
    }
    TurnMatrix(m, turn);
    for (int i = 0; i < 9; ++i) out->rot[i] = m[i / 3 * 4 + i % 3];
    const float* middle = &At<float>(mover, 0xA0);       // of the capsule, seen from its feet
    for (int i = 0; i < 3; ++i) out->pos[i] = origin[i] + at[i] - (middle[0] * m[i] + middle[1] * m[4 + i] + middle[2] * m[8 + i]);
    if (there) return out;
    ++g_asked_gone;
    for (int i = 0; i < 3; ++i) out->pos[i] = t_wheel ? At<double>(t_wheel, 0x60 + 8 * i) - At<float>(t_wheel, 0x50 + 4 * i) : 0;
    return out;
}
bool Setup() {
    // A net only: bodies do without it.
    if (MoverMatrix && BodyTurn && BodyPlace && TurnMatrix && hook::Install(SpinWheel, &OnSpinWheel, &o_spin_wheel)) hook::Install(MoverWhere, &OnMoverWhere, &o_mover_where);
    return hook::Install(Animate, &OnAnimate, &o_animate);
}
void Observe(u8* e) {
    ClearOrphans();
    ClearLeaving();
    if (const unsigned n = g_asked_gone.exchange(0)) Log("bodies: a wheel asked %u times for something that is gone", n);
    ReleaseUnused();
    g_local_entity = Usable(e) ? e : nullptr;
    static solid::Speed speed;
    if (e) g_local_speed = speed.Step(NowMs(), g_world.pos);
    u8* model = Usable(e) ? At<u8*>(e, 0xC8) : nullptr;
    if (model && At<u8*>(model, 0) != ModelTable.at) model = nullptr;
    // Before he moves for the first time, so that a body can be made for him while it is still dark.
    if (const u8* p = model && g_local_rest.empty() ? CurrentPose(model) : nullptr)
        if (const Joint* rest = At<const Joint*>(At<u8*>(p, 0x20), 0x28)) g_local_rest.assign(rest, rest + kJoints);
    g_sams[0].model = model;
}
bool Local(pose::Pose& out, u32& serial) {
    Wearer& s = g_sams[0];
    const u32 now = s.serial;
    if (now == serial || !s.model.load()) return false;
    HoldSrw hold(&s.lock, HoldSrw::shared);
    out = s.pose;
    serial = now;
    return true;
}
} // namespace st2::bodies
