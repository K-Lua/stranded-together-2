// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// What the other players wear and carry. Everything worn is an entity hanging on Sam (or on his backpack) by one small link: the name of
// a mount and a matrix. Everyone sends those links; the others hang a passive copy of the same piece on that player's body. A passive
// copy has only the parts that draw: nothing of it can be scanned, picked up, fired or damaged, and the game's own systems never see it.
// docs/re/bodies-gear.md
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <set>

#include "../feature.hpp"
#include "../json.hpp"
#include "../characters.hpp"
#include "../transfer.hpp"
#include "../world.hpp"
#include "cargo.hpp"
#include "players.hpp"
#include "players_bodies.hpp"
#include "players_joints.hpp"
#include "players_lights_rules.hpp"
#include "players_rules.hpp"
#include "players_suit.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using bodies::SkeletonOf;
using bodies::Transform;
using bodies::Usable;
using players::Drawn;

struct alignas(16) Link { Guid name; float m[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; };   // the engine's: mount, then four columns
static_assert(sizeof(Link) == 0x50);

bind::Fn<u8*(void* unused, const Guid* id)> FindObject{"gear", "FindObjectByUUID"};
bind::Fn<u8*(u8* resource, const Transform* t, const Guid* id)> CreateEntity{"gear", "Entity_CreateFromResource"};
bind::Fn<void(u8* e, void* resource, i32 a, u8 b, u8 c)> InitEntity{"gear", "Entity_Initialize"};
bind::Fn<void*(void* unused, u8* e, i32 a)> AddEntity{"gear", "EntityManager_Add"};
bind::Fn<void(u8* e, u8 on, u8 a)> SetCollision{"gear", "Entity_SetCollision"};
bind::Fn<void(u8* e, u8 on)> SetVisible{"gear", "Entity_SetVisible"};
bind::Fn<void(u8* e, u8 rate)> SetRate{"gear", "Entity_SetUpdateFrequency"};
bind::Fn<void(u8* e, bool a, bool b)> Wake{"gear", "EntityRequestWake"};
bind::Fn<void(u8* e)> RemoveEntity{"gear", "EntityRemoveAsync"};
bind::Fn<u8*(void* unused, const Guid* id)> FindEntity{"gear", "FindEntityByGuid"};
bind::Fn<void(u8* child, u8* parent, const Guid* mount, u8 remove_with_parent)> AttachTo{"gear", "Entity_SetParentAndAttachToHelperByUUID"};
bind::Fn<void(u8* mover, const Link* link)> SetLink{"gear", "AttachToHelperMover_SetLink"};
bind::Fn<bool(u8* resource, const Link* link, u8* skeleton, i32* joint, float* out)> ResolveLink{"gear", "SkinnedModelResource_ResolveLink"};
bind::Fn<bool(u8* main_model, u8* skeleton, const Link* link, i32* joint, float* out)> ResolveInParts{"gear", "ArtPartsMainModel_ResolveLink"};
bind::Fn<u8*(void* container, const void* type)> FindComponent{"gear", "EntityFindComponent"};
bind::Fn<u8*(u8* e, u8* resource, u8 replace)> CreateComponent{"gear", "Entity_CreateComponent"};
bind::Fn<float*(u8* helpers, float* out, const float* link, i32 joint, i32 entry, u32 which)> EvaluateHelper{"gear", "ProceduralHelpers_Evaluate"};
bind::Fn<u8*(u8* e, u8* variation)> AddVariation{"gear", "Entity_AddVariation"};
bind::Fn<void(u8* e, u8* component, u8 a)> RemoveComponent{"gear", "Entity_RemoveComponent"};
bind::Fn<void(u8* controller, u8 on)> ShowPart{"gear", "ArtPartController_SetVisible"};
bind::Fn<void(u8* parts, const u32* id, const float* value, i32 count, const u32* part)> SetVariable{"suit", "ArtParts_SetShaderVariable"};   // unknown parts: nothing
bind::Var<u8*> Entities{"gear", "EntityManagerPtr"};
bind::Var<SRWLOCK> TreeLock{"gear", "g_EntityTreeLock"};
bind::Var<u8> ModelTable{"gear", "SkinnedModel_vt"};
bind::Var<u8> TEntityResource{"gear", "RTTI_EntityResource"};
bind::Var<u8> TEquipment{"gear", "RTTI_DSAbstractEquipmentEntityResource"};
bind::Var<u8> TThrowable{"gear", "RTTI_ThrowableResource"};
bind::Var<u8> TCargo{"gear", "RTTI_DSRealizedBaggageComponent"};
bind::Var<u8> THelpers{"gear", "RTTI_ProceduralHelpersComponent"};
bind::Var<u8> TMover{"gear", "RTTI_AttachToHelperMover"};
bind::Var<u8> TCustomMover{"gear", "RTTI_CustomizedAttachToHelperMover"};
bind::Var<u8> TVariationComponent{"gear", "RTTI_ArtPartsVariationComponent"};
bind::Var<u8> TModel{"gear", "RTTI_SkinnedModelResource"};
bind::Var<u8> TParts{"gear", "RTTI_ArtPartsDataResource"};
bind::Var<u8> TVariation{"gear", "RTTI_ArtPartsVariationResource"};
bind::Var<u8> TEffects{"gear", "RTTI_ArtPartsEffectContainerResource"};
bind::Var<u8> TStencil{"gear", "RTTI_StencilBufferComponentResource"};
bind::Var<u8> TAnimation{"gear", "RTTI_ExternalAnimationComponentResource"};
bind::Var<u8> TLights{"gear", "RTTI_AttachedLightsComponent"};
bind::Var<u8> TLightsResource{"gear", "RTTI_AttachedLightsComponentResource"};

// Fields of a player's object: 0 = parts of the body itself, then the pieces, then how the gear holds its own joints. A piece keeps its field
// as long as it exists.
constexpr unsigned kFirstCargo = 33, kFields = 55, kAllFields = 64;
constexpr double kCargoDistance = 60, kGearDistance = 120;   // metres; the backpack is drawn as far as the body
constexpr double kNear = 25;                                 // up to here a load is drawn whole, further away only as much as has a field
constexpr int kMostLoad = 40;
constexpr u64 kFieldLate = 1500;                             // ms a piece of the cargo table waits for its field
constexpr int kNewPerFrame = 2;
constexpr std::size_t kMostVariations = 4;
constexpr i32 kMostParts = 1024;
constexpr u8 kNoJoint = 0xFF;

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

// The pieces of the game's own equipment. Only these, weapons and cargo are sent: Sam's face and hair hang on him in the same way.
const std::map<Guid, const char*>& Names() {
    static const std::map<Guid, const char*> names = [] {
        std::map<Guid, const char*> m;
        for (const auto& [name, id] : std::initializer_list<std::pair<const char*, const char*>>{
                 {"backpack", "bd0f4072-feff-ea4a-a861-c1ec5603fff0"}, {"odradek_arm", "dee65608-0e8e-3a4c-a2b5-91b962a4c564"},
                 {"odradek", "60e8dcf6-4446-6747-a03d-badf361de250"}, {"odradek_shadow", "6054357f-87d3-3347-8c7b-df1ca16d1168"},
                 {"pod", "0df05671-5c65-f240-a186-0c87c352d922"}, {"bb", "0c786b57-f2f4-e94d-9f25-13a4dd75a570"},
                 {"canteen", "9d979548-223d-0143-858e-9334a0951fe9"}, {"spare_boots", "0f2d5c7f-48e9-6341-ae03-418332be864d"},
                 {"ring_terminal", "9d1ee5a2-befa-7848-9151-2e6dd25a9e2e"}, {"cap", "2eb05fde-5ea1-574a-87b1-5b1bca26596e"},
                 {"santa_hat", "2cf9740b-a032-5b4b-a837-62a55a9709a4"}, {"araneae", "d2431db0-9b85-7145-8390-7520c2caf6a0"},
                 {"rat", "685ca542-011e-9946-8709-70f72413c38c"}, {"knitted_hat", "50667191-18f3-e142-9d8f-afa5d0d4295c"},
                 {"rabbit", "4a6e73fb-3bf0-fe43-bc0a-49764096b0d5"}, {"ludens_mask", "71aa4000-4dad-d04a-8c28-1288695b2580"},
                 {"sunglasses", "4aad93a9-d101-b740-956c-afd877e71a7f"}, {"goggles", "bea1f52a-3549-b645-9b86-75889046ef58"},
                 {"amelie_mask", "efdd877d-6d57-5746-9a72-a61427ad8115"}, {"gold_mask", "2be3ade4-ddea-6a4c-a97b-d93279b93df3"},
                 {"yotei_mask", "354624d9-bbdb-4b45-865e-ad62f689b962"}, {"heartman_glasses", "cc823f3b-ab18-d947-8644-b79589c1237f"},
                 {"heart_glasses", "40e791bf-abdf-c741-b44e-2a158f1cc05d"}, {"star_glasses", "ed0c564c-bbf4-354e-b630-c4d5b33e34c2"},
                 {"blind_glasses", "e9c1a087-17c8-dd4f-989d-cab6760d53ed"}, {"deadman_glasses", "8d9e0d69-cb94-be45-be04-27e786e1ad56"},
                 {"glasses_a", "85429c0c-d360-2540-9ce8-1050e11570cc"}, {"glasses_b", "bb0bb862-b067-f94b-a357-3581073e0be4"},
                 {"dollman", "550b5a94-46fd-d74e-812c-92c133c0eec9"}, {"ammo_loader", "1c3034d8-da7e-d848-a835-09810dca43ad"},
                 {"boomerang_holder", "72f7908f-3d60-b643-a4d0-4acfe2966f96"}, {"holster", "c3ead12a-c7ec-1f44-8b18-cfbee3a01f59"},
                 {"harmonica", "f1c8cb57-29fe-2344-b912-408555ee43b7"}, {"weapon_ring", "171882f0-6b35-534f-88db-f04060c78f69"},
                 {"hood_balloon", "3187d5df-38ef-a541-af25-fc912e0f5293"}, {"pod_cord", "60ee2653-b2ab-5d47-953f-58376d2690c0"},
                 {"bb_11_months", "c9e25c8f-aaf6-df48-96bf-5501e1fd5bb7"}, {"tako_bb", "41427add-0767-a540-846b-a04b96584175"},
                 {"hologram", "ead50368-050b-1541-9e02-2997f2c93bb7"}})
            m[Id(id)] = name;
        return m;
    }();
    return names;
}
const Guid& Backpack() { static const Guid id = Id("bd0f4072-feff-ea4a-a861-c1ec5603fff0"); return id; }
// Where a slot's cargo hangs, for a piece without a field. Weapons and tools have other slots and always come as gear.
const Guid* CargoMount(u8 slot) {
    static const std::map<u8, Guid> mounts = {
        {u8{1}, Id("4b8492a5-9b8e-1443-a66a-30488a629035")}, {u8{4}, Id("2b8ff5b1-4742-dd4f-ba61-13a545700867")}, {u8{5}, Id("58560f51-28bc-da41-a1b4-c8ebf50e9446")},
        {u8{6}, Id("b47820fc-6002-4146-8d51-af90d32517b0")}, {u8{7}, Id("26bb20f5-cdaf-ac46-b6fc-ca01a57986f2")}, {u8{8}, Id("5b85b9af-85de-1c46-8c49-5fa088c63dfe")},
        {u8{9}, Id("bb80799d-53d6-f34b-ac7e-41845063d224")}};
    const auto it = mounts.find(slot);
    return it == mounts.end() ? nullptr : &it->second;
}
// How far a headpiece reaches above the head joint, in metres; 0: nothing that matters.
float HatTop(const Guid& resource) {
    static const std::map<std::string, float> tops = {{"araneae", 0.25f}, {"cap", 0.3f}, {"santa_hat", 0.4f}, {"rat", 0.4f}, {"knitted_hat", 0.35f}, {"rabbit", 0.45f},
                                                      {"ludens_mask", 0.35f}, {"amelie_mask", 0.35f}, {"gold_mask", 0.35f}, {"yotei_mask", 0.35f}};
    const auto name = Names().find(resource);
    const auto it = name == Names().end() ? tops.end() : tops.find(name->second);
    return it == tops.end() ? 0 : it->second;
}
// Metres that a headpiece sits higher than the others on a head that is not Sam's (Kind::head): her hair comes through what lies close, and the rat covers it anyway.
float HatLift(const Guid& resource) {
    static const std::map<std::string, float> lifts = {{"cap", 0.03f}, {"knitted_hat", 0.03f}, {"rat", -0.025f}};
    const auto name = Names().find(resource);
    const auto it = name == Names().end() ? lifts.end() : lifts.find(name->second);
    return it == lifts.end() ? 0 : it->second;
}
// What a piece hides of a head: bodies::kHat, kFace.
u8 HeadUse(const Guid& resource) {
    static const std::set<std::string> hats = {"cap", "santa_hat", "araneae", "rat", "knitted_hat", "rabbit", "ludens_mask"},
        faces = {"ludens_mask", "amelie_mask", "gold_mask", "yotei_mask", "sunglasses", "goggles", "heartman_glasses", "heart_glasses", "star_glasses", "blind_glasses",
                 "deadman_glasses", "glasses_a", "glasses_b"};
    const auto it = Names().find(resource);
    return it == Names().end() ? 0 : static_cast<u8>((hats.contains(it->second) ? bodies::kHat : 0) | (faces.contains(it->second) ? bodies::kFace : 0));
}
std::string NameOf(const Guid& resource, unsigned field) {
    const auto it = Names().find(resource);
    return it != Names().end() ? it->second : field >= kFirstCargo ? "cargo" : "item";
}
// Hidden parts of the porter suit: the exoskeletons with their decals, then the hoods. Other bodies do not have them.
constexpr u32 kBodyParts[] = {0x7B7E6305, 0x11783C3E, 0x3B9973B8, 0x4225024C, 0x32BAF632, 0x68D93105, 0x57D3A347, 0x4F151DC6, 0x506236FC, 0x0FE66545,
                              0x353A946A, 0x6ACECBDF, 0x77BF415E, 0x27596D87, 0x4B51236D, 0x1A7A61E0, 0x6EBDA870, 0x2B855E97, 0x3CC45148};
constexpr u32 kExoskeletonParts = 0x3F;   // the first six
constexpr u32 kSuitGroup = 0x0C496803;    // what they and the rest of the suit hang under, without anything to see of its own
constexpr u32 kHoodDown = 1 << 8, kHoodUp = 1 << 10, kSamsHood = 1 << 9;
constexpr u32 kHoodDownHat = 1 << 11;     // down as well: the one for the hat with the ears
constexpr u32 kAnyHoodUp = 0x7FFFF & ~(kExoskeletonParts | 1 << 7 | kHoodDown | kHoodDownHat);   // plain, oxygen, otter and camel
// Colours and levels of the exoskeleton.
const std::vector<Guid>& SkeletonLooks() {
    static const std::vector<Guid> v = {
        Id("6e097dd8-4b88-8d4d-9644-9cb59fb981c5"), Id("5884a398-d87c-3646-86a3-76e8bac8fbf4"), Id("6c272d3d-2d93-b841-b819-8fe540794f79"),
        Id("0af84b34-cd8c-0348-ac53-ae44b66c96b3"), Id("80c2b670-63b2-3045-9cca-a194da184f2e"), Id("c9d6ed90-c89d-9d49-917a-2cc49e337ebc"),
        Id("2ee8bc0e-0dd5-a34b-bb29-71c9a2237682"), Id("a1983bea-c03e-a641-a69c-d7aad56bf880"), Id("853bbd90-e1b8-af44-91d6-8b19868a29c5"),
        Id("4718ea30-42b9-e04e-8771-f6ab70b5209e"), Id("a4d26851-e8e4-db43-b1ef-b10b0df5ad9f"), Id("fda2ac8c-84ba-ab47-a3ed-21b82f55017c")};
    return v;
}

// ---------------------------------------------------------------- places
struct Mat { float r[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; float t[3]{}; };   // p' = r p + t, r by rows
Mat operator*(const Mat& a, const Mat& b) {
    Mat o;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) o.r[i * 3 + j] = a.r[i * 3] * b.r[j] + a.r[i * 3 + 1] * b.r[3 + j] + a.r[i * 3 + 2] * b.r[6 + j];
        o.t[i] = a.r[i * 3] * b.t[0] + a.r[i * 3 + 1] * b.t[1] + a.r[i * 3 + 2] * b.t[2] + a.t[i];
    }
    return o;
}
Mat Inverse(const Mat& a) {
    Mat o;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) o.r[i * 3 + j] = a.r[j * 3 + i];
    for (int i = 0; i < 3; ++i) o.t[i] = -(o.r[i * 3] * a.t[0] + o.r[i * 3 + 1] * a.t[1] + o.r[i * 3 + 2] * a.t[2]);
    return o;
}
Mat FromColumns(const float* m) {
    Mat o;
    for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) o.r[i * 3 + j] = m[j * 4 + i]; o.t[i] = m[12 + i]; }
    return o;
}
// A place without scale, as it is sent.
struct Rigid { pose::Vec pos; pose::Quat rot; };
Rigid ToRigid(const Mat& m) { return {{m.t[0], m.t[1], m.t[2]}, pose::FromMatrix(m.r)}; }
Mat ToMat(const Rigid& r) {
    Mat o;
    pose::ToMatrix(r.rot, o.r);
    o.t[0] = r.pos.x; o.t[1] = r.pos.y; o.t[2] = r.pos.z;
    return o;
}
Link ToLink(const Guid& name, const Rigid& r) {
    Link l;
    l.name = name;
    const Mat m = ToMat(r);
    for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) l.m[j * 4 + i] = m.r[i * 3 + j]; l.m[12 + i] = m.t[i]; }
    return l;
}
float Way(const Rigid& a, const Rigid& b) { return std::hypot(a.pos.x - b.pos.x, a.pos.y - b.pos.y, a.pos.z - b.pos.z); }
float Turn(const Rigid& a, const Rigid& b) {   // radians
    const float d = a.rot.x * b.rot.x + a.rot.y * b.rot.y + a.rot.z * b.rot.z + a.rot.w * b.rot.w;
    return 2 * std::acos(std::min(1.f, std::fabs(d)));
}
bool Sane(const Rigid& r) {
    return std::isfinite(r.pos.x + r.pos.y + r.pos.z + r.rot.x + r.rot.y + r.rot.z + r.rot.w) && std::hypot(r.pos.x, r.pos.y, r.pos.z) < 8;
}
// Where b stands, seen from a. The rows of the engine's rotation are the axes, here they are the columns.
Mat Between(const Transform& a, const Transform& b) {
    Mat ra, rb;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { ra.r[i * 3 + j] = a.rot[j * 3 + i]; rb.r[i * 3 + j] = b.rot[j * 3 + i]; }
    for (int i = 0; i < 3; ++i) rb.t[i] = static_cast<float>(b.pos[i] - a.pos[i]);
    return Inverse(ra) * rb;
}

// ---------------------------------------------------------------- one piece, as it is sent
struct Piece {
    u8 parent = 0;                  // the field of the piece it hangs on; 0 = the body
    Guid resource, mount;
    u64 net = 0;                    // cargo: its name in the shared table, 0 when it is not shared
    Rigid place;                    // seen from the mount
    u8 joint = kNoJoint;            // only for parent 0: for a body that has no such mount
    Rigid from_joint;
    std::vector<Guid> variations;
    u16 part_count = 0;
    Bytes parts;                    // a bit per part: to be seen
    bool SameButPlace(const Piece& o) const {
        return parent == o.parent && resource == o.resource && mount == o.mount && net == o.net && joint == o.joint && variations == o.variations &&
               part_count == o.part_count && parts == o.parts;
    }
};
void Write(Writer& w, const Rigid& r) {
    for (float v : {r.pos.x, r.pos.y, r.pos.z}) w.U16(static_cast<u16>(static_cast<i16>(std::clamp(std::lround(v * 4000), -32767l, 32767l))));
    u8 q[6];
    pose::Pack(r.rot, q);
    w.Raw(q, 6);
}
Rigid ReadRigid(Reader& r) {
    Rigid o;
    for (float* v : {&o.pos.x, &o.pos.y, &o.pos.z}) *v = static_cast<float>(r.Pod<i16>()) / 4000;
    if (const u8* q = r.Take(6)) o.rot = pose::Unpack(q);
    return o;
}
Bytes Encode(const Piece& p) {
    Bytes b;
    Writer w(b);
    w.U8(p.parent);
    w.Raw(&p.resource, 16);
    w.Raw(&p.mount, 16);
    w.U64(p.net);
    Write(w, p.place);
    if (!p.parent) { w.U8(p.joint); Write(w, p.from_joint); }
    w.U8(static_cast<u8>(p.variations.size()));
    for (const Guid& g : p.variations) w.Raw(&g, 16);
    w.U16(p.part_count);
    w.Raw(p.parts.data(), p.parts.size());
    return b;
}
bool Decode(const Bytes& b, Piece& p) {
    Reader r(b);
    p.parent = r.U8();
    p.resource = r.Pod<Guid>();
    p.mount = r.Pod<Guid>();
    p.net = r.U64();
    p.place = ReadRigid(r);
    if (!p.parent) { p.joint = r.U8(); p.from_joint = ReadRigid(r); }
    const std::size_t n = r.U8();
    if (n > kMostVariations || p.parent >= kFields || !p.resource || !p.mount) return false;
    for (std::size_t i = 0; i < n; ++i) p.variations.push_back(r.Pod<Guid>());
    p.part_count = r.U16();
    const std::size_t bytes = (p.part_count + 7u) / 8;
    if (const u8* q = r.Take(bytes)) p.parts.assign(q, q + bytes);
    return r.done();
}
struct BodyParts { u32 known = 0, shown = 0; u8 look = 0xFF; };   // bits by kBodyParts; look = SkeletonLooks

// Everything one player wears. Each change gets a number of its own, so a body knows which ones it has not followed yet.
struct Outfit {
    std::array<std::optional<Piece>, kFields> piece;
    std::array<u32, kFields> rev{};
    BodyParts body;
    std::array<Bytes, kAllFields - kFields> joints;
    u32 joints_rev = 0;
    pose::PiecePose PoseOf(unsigned f) const {
        pose::PiecePose all;
        for (const Bytes& b : joints) if (!b.empty() && !pose::Read(b, static_cast<u8>(f), all)) return {};
        return all;
    }
    bool Take(unsigned f, const Bytes& b) {
        static u32 revs = 0;
        if (f >= kFields) {
            joints[f - kFields] = b;
            joints_rev = ++revs;
            return true;
        }
        rev[f] = ++revs;
        if (f == 0) {
            body = {};
            Reader r(b);
            if (b.empty()) return true;
            body.known = r.U32(); body.shown = r.U32(); body.look = r.U8();
            if (r.done()) return true;
            body = {};
            return false;
        }
        piece[f].reset();
        if (b.empty()) return true;
        Piece p;
        if (!Decode(b, p)) return false;
        piece[f] = std::move(p);
        return true;
    }
};

// ---------------------------------------------------------------- the engine's things
void* TypeOf(u8* object) { return reinterpret_cast<void* (*)(void*)>((*reinterpret_cast<void***>(object))[0])(object); }
// The engine's own test: along the first base type.
bool IsA(void* type, const bind::Var<u8>& base) {
    for (int i = 0; type && i < 32; ++i) {
        if (type == base.at) return true;
        if (At<u8>(type, 4) != 4 || !At<u8>(type, 6)) return false;
        type = *At<void**>(type, 0x58);
    }
    return false;
}
std::string TypeName(u8* object) { const char* n = At<const char*>(TypeOf(object), 0x40); return n ? n : "?"; }
Guid IdOf(const u8* object) { return At<Guid>(object, 0x10); }
u8* ResourceOf(u8* e) {
    const u64* ref = At<const u64*>(e, 0x68);
    return ref && ref[0] && static_cast<signed char>(ref[1] >> 52) < 0 ? At<u8*>(reinterpret_cast<u8*>(ref[0]), 0x20) : nullptr;
}
bool Shown(u8* e) { const u64 f = At<u64>(e, 0x98); return Usable(e) && (f >> 1 & 1) && !(f >> 8 & 1); }
u8* ModelOf(u8* e) { u8* m = At<u8*>(e, 0xC8); return m && At<u8*>(m, 0) == ModelTable.at ? m : nullptr; }
Mat JointPlace(u8* e, i32 joint) {
    Mat o;
    u8* model = ModelOf(e);
    if (!model || joint < 0) return o;
    const u8* p = model + 0xD0 + (At<u32>(model, 0x230) & 1) * 0xB0;
    const float* m = At<const float*>(p, 0x40);              // model matrices, 3 rows of 4
    if (!m || At<const u8*>(p, 0x48) - At<const u8*>(p, 0x40) < (joint + 1) * 0x30) return o;
    m += joint * 12;
    for (int i = 0; i < 3; ++i) { std::copy(m + i * 4, m + i * 4 + 3, o.r + i * 3); o.t[i] = m[i * 4 + 3]; }
    return o;
}
Guid JointName(u8* e, i32 joint) { return bodies::JointName(ModelOf(e), joint); }
i32 JointOf(u8* e, const Guid& name) {
    u8* model = ModelOf(e);
    u8* skeleton = model ? SkeletonOf(model) : nullptr;
    const u8* entry = skeleton ? At<const u8*>(skeleton, 0x40) : nullptr;
    const u32 n = entry ? At<u32>(skeleton, 0x4C) : 0;
    for (u32 i = 0; i < n && i < 65536; ++i, entry += 0x18) if (At<u32>(entry, 0x14) && At<Guid>(entry, 0) == name) return At<i32>(entry, 0x10);
    return -1;
}
// Mounts that follow the pose: hips, shoulders, holster, the Dollman. A component of Sam answers for them, and before his model does.
bool ResolveMoving(u8* e, const Link& l, i32& joint, Mat& out) {
    u8* helpers = FindComponent(e + 0xA0, THelpers.at);
    const u8* resource = helpers ? At<const u8*>(helpers, 0x30) : nullptr;
    const u8* table = resource ? At<const u8*>(resource, 0x20) : nullptr;
    const u8* entry = table ? At<const u8*>(table, 0x38) : nullptr;
    const i32 n = entry ? At<i32>(table, 0x30) : 0;
    for (i32 i = 0; i < n && i < 1000; ++i, entry += 0x28) {
        if (At<Guid>(entry, 0) != l.name) continue;
        joint = JointOf(e, At<Guid>(entry, 0x10));
        if (joint < 0) return false;
        alignas(32) float m[16];
        EvaluateHelper(helpers, m, l.m, joint, i, 0);
        out = Inverse(JointPlace(e, joint)) * FromColumns(m);
        return true;
    }
    return false;
}
// The mount of an entity by name. out = the mount times the link's own matrix, seen from the joint (-1: from the entity itself).
bool Resolve(u8* e, const Link& l, i32& joint, Mat& out) {
    if (ResolveMoving(e, l, joint, out)) return true;
    u8* model = ModelOf(e);
    u8* skeleton = model ? SkeletonOf(model) : nullptr;
    if (!skeleton) return false;
    alignas(32) float m[16];
    // Sam, the backpack and the weapons are built from parts and keep their mounts there. The other function finds only their joints.
    u8* resource = At<u8*>(model, 0x30);
    u8* parts = At<u8*>(resource, 0x60);
    u8* main = parts ? At<u8*>(parts, 0x20) : nullptr;
    if (!(main ? ResolveInParts(main, skeleton, &l, &joint, m) : ResolveLink(resource, &l, skeleton, &joint, m))) return false;
    out = FromColumns(m);
    return true;
}
// A joint of a chain in the rest pose, seen from the entity.
bool Resting(u8* e, i32 joint, Mat& out) {
    u8* model = ModelOf(e);
    u8* skeleton = model ? SkeletonOf(model) : nullptr;
    const pose::Joint* joints = skeleton ? At<const pose::Joint*>(skeleton, 0x28) : nullptr;
    if (!joints || joint < 0 || At<i32>(skeleton, 0x20) <= joint) return false;
    const pose::Joint at = pose::Chain(joints, joint);
    out = ToMat({at.pos, at.rot});
    return true;
}
struct Parts { i32 count = 0; const u32* names = nullptr; u8* controllers = nullptr; };
constexpr std::size_t kController = 0x30, kOwnFlag = 0x2C;
Parts PartsOf(u8* e) {
    u8* c = At<u8*>(e, 0xD8);
    u8* resource = c ? At<u8*>(c, 0x30) : nullptr;
    if (!resource) return {};
    const Parts p{At<i32>(resource, 0x88), At<const u32*>(resource, 0x90), At<u8*>(c, 0x58)};
    const bool ready = p.count > 0 && p.count <= kMostParts && p.names && p.controllers && At<i32>(c, 0x50) >= p.count;
    return ready ? p : Parts{};
}
std::vector<u8*> Components(u8* e) {
    const i32 n = At<i32>(e, 0xA0);
    u8** p = At<u8**>(e, 0xA8);
    return n > 0 && n < 1000 && p ? std::vector<u8*>(p, p + n) : std::vector<u8*>{};
}
// The looks put onto an entity: component and what it came from.
std::vector<std::pair<u8*, Guid>> Variations(u8* e) {
    std::vector<std::pair<u8*, Guid>> v;
    for (u8* c : Components(e)) if (c && TypeOf(c) == TVariationComponent.at) if (u8* r = At<u8*>(c, 0x30)) v.push_back({c, IdOf(r)});
    return v;
}
bool Vary(u8* e, const Guid& look) {
    u8* r = FindObject(nullptr, &look);
    return r && TypeOf(r) == TVariation.at && AddVariation(e, r);
}

// ---------------------------------------------------------------- passive copies
// One per kind of piece, shared by all bodies: an entity description of our own that names only the drawing components of the real one.
struct Copy { std::vector<u8*> components; u8* resource = nullptr; };
Guid NewId(u32 what) {
    static u32 count = 0;
    static const u64 run = [] { u64 v; Random(reinterpret_cast<u8*>(&v), 8); return v; }();
    return {static_cast<u64>(what) << 32 | ++count, run};    // never the same twice: the engine ends itself then
}

// ---------------------------------------------------------------- what hangs on a body here
struct Hung {
    Guid id;
    u8* entity = nullptr;           // only to be used after Alive
    Piece as;                       // as it was hung
    u32 rev = 0;                    // of the outfit: what was followed, or tried
    u32 joints_rev = 0;
    std::unique_ptr<bodies::PosedPiece> posed;
    float top = 0;                  // where it ends, in metres above the head joint
    u64 next = 0;                   // ms: when to look at it, or to try, again
    unsigned fails = 0;
    const char* why = "";
    bool settled = false;           // a headpiece hangs on the head
    bool Alive() const { return entity && FindEntity(nullptr, &id) == entity && Usable(entity); }
};
// A piece drawn from the shared cargo table, because no field tells about it.
struct Load {
    Hung hung;
    cargo::Model model;
    cargo::Held as;                 // as it was hung
    float height = 0;               // of what lay below it then
};
struct Dressed {
    float top = 0;                  // metres above the head joint, where the highest thing on this body ends
    std::map<u64, Load> load;       // by the piece's name in the table
    u32 serial = 0;
    u32 body_rev = 0;
    u64 body_next = 0;
    std::array<Hung, kFields> hung;
    bool helpers = false;           // the body has the mounts that follow the pose
    Hung skeleton;                  // the exoskeleton, on a body that has none of its own
    struct Lit { Guid on, resource; u8* component; };
    std::vector<Lit> lights;        // the light components we gave to the body and what hangs on it
    std::map<std::pair<Guid, u32>, lights::Glow> glow;   // by entity and part: as it was set
    u32 glow_rev = 0;
    u64 glow_next = 0;
};
// The values an entity's shaders have of its own, as the game's own setter 0x140347D30 keeps them: sorted by name and part.
struct ShaderValue {
    u32 part, name;                 // part 0: all of it
    u32 again;                      // the name once more
    float v[4];
    u8 count, pad[3];
    i32 index;                      // of the part
    u32 flags;
};
static_assert(sizeof(ShaderValue) == 0x28);
std::vector<ShaderValue> ShaderValues(u8* e) {
    const u8* parts = At<u8*>(e, 0xD8);
    const u8* own = parts ? At<u8*>(parts, 0xA0) : nullptr;
    const i32 n = own ? At<i32>(own, 0x50) : 0;
    const auto* v = own ? At<const ShaderValue*>(own, 0x58) : nullptr;
    return v && n > 0 && n < 4096 ? std::vector<ShaderValue>(v, v + n) : std::vector<ShaderValue>{};
}
// Of a light component: +0x54 is its switch, the rest is a colour of its own.
constexpr unsigned kLightOn = 0x54, kLightTinted = 0x55, kLightColour = 0x60;

class Gear : public Feature {
public:
    Gear() : Feature("gear", 11) {}
    void Types() override {
        on_ = g_set.on("gear.on", true);   // the type is known either way: the others may use it
        shines_ = g_set.on("gear.lights", true);         // lamps and what glows
        TypeInfo t;
        t.fields = kAllFields;
        t.players_create = t.dies_with_owner = true;
        t.interval_ms = 50;
        session::Define(kGear, "gear", t);
        t.fields = 2;                                    // the lights, and what glows
        session::Define(kLights, "lights", t);
    }
    void SessionStart() override {
        // After a reconnect the replica tells only what differs from its copy, so what it already has is read here.
        others_.clear();
        lights_.clear();
        glow_.clear();
        for (const auto& u : session::All(kGear)) Take(u);
        for (const auto& u : session::All(kLights)) TakeLights(u);
        if (on_) PublishAll();
    }

    void Before(float) override {
        for (const auto& u : session::Updates(kGear)) Take(u);
        for (const auto& u : session::Updates(kLights)) TakeLights(u);
        if (!session::Up()) { others_.clear(); lights_.clear(); glow_.clear(); }
        if (transfer::World()) brought_.World(transfer::World());
        if (!g_world.in || world_ != g_world.serial) {
            // Everything that hung in the old world went with it, and the copies name components that may be unloaded.
            // By identity all the same: a moment of darkness counts as a new world too, and takes nothing out of the old one.
            world_ = g_world.serial;
            for (auto& [id, b] : dressed_) Leave(b);
            dressed_.clear();
            copies_.clear();
            unfit_.clear();
            calm_since_ = NowMs();
        }
        if (!g_world.in || !on_ || !*Entities) return;
        // Once that feature has stopped, its list of bodies is never renewed and names entities that may be gone.
        static const Feature* const bodies_from = FindFeature("players");
        if (!bodies_from || bodies_from->state == FeatureState::failed) return;
        made_ = 0;
        ClearLeft();
        // Who carries what says the shared table alone. Without it (the feature is off or has failed) the fields are believed.
        static const Feature* const cargo_from = FindFeature("cargo");
        const FeatureState cargo_state = cargo_from ? cargo_from->state.load() : FeatureState::off;
        table_ = session::Up() && (cargo_state == FeatureState::ok || cargo_state == FeatureState::degraded);
        const auto& bodies = players::Bodies();
        std::erase_if(dressed_, [&](auto& x) {
            if (std::any_of(bodies.begin(), bodies.end(), [&](const Drawn& d) { return d.id == x.first; })) return false;
            Leave(x.second);
            return true;
        });
        i64 hung = 0, missing = 0, load = 0;
        std::vector<std::pair<double, const Drawn*>> nearest;  // only few pieces are made per frame: those that are seen best come first
        for (const Drawn& d : bodies) nearest.push_back({std::hypot(d.pos[0] - g_world.pos[0], d.pos[1] - g_world.pos[1], d.pos[2] - g_world.pos[2]), &d});
        std::sort(nearest.begin(), nearest.end());
        for (const auto& [away, drawn] : nearest) {
            const Drawn& d = *drawn;
            Dressed& b = dressed_[d.id];
            if (b.serial != d.serial) { Leave(b); b = {}; b.serial = d.serial; }
            if (!MountsLast(d, b)) continue;
            static const Outfit nothing;
            const auto it = others_.find(d.id);
            const Outfit& o = d.id == players::kEcho ? mine_ : it != others_.end() ? it->second : nothing;
            const auto held = table_ ? cargo::CarriedBy(d.id == players::kEcho ? session::Self() : d.id) : std::vector<cargo::Held>{};
            Dress(d, b, o, held, away);
            DressLoad(d, b, o, held, away);
            Exoskeleton(d, b, o, away);
            if (shines_) { Shine(d, b); GlowOn(d, b); }
            Top(b);
            load += static_cast<i64>(b.load.size());
            for (unsigned f = 1; f < kFields; ++f) { hung += b.hung[f].entity != nullptr; missing += o.piece[f] && b.hung[f].fails; }
        }
        counters["hung"] = hung;
        counters["missing"] = missing;
        counters["from_table"] = load;
    }
    static void LikeSam(u8* body, u8* sam) {
        BodyParts b = BodyOf(sam);
        b.known &= ~kExoskeletonParts;                   // that is his own, and stays in sight
        ShowBody(body, b);
    }
    unsigned PieceOf(const Guid& own) const {
        for (unsigned f = 1; own && f < kFirstCargo; ++f) if (slots_[f].entity == own) return f;
        return 0;
    }
    u8* Worn(PlayerId id, unsigned piece) const {
        const auto it = dressed_.find(id);
        return it != dressed_.end() && piece && piece < kFields && it->second.hung[piece].Alive() ? it->second.hung[piece].entity : nullptr;
    }
    // The host's hat or mask on a guest who picked another character.
    static bool HostsOwn(const Guid& resource) {
        return HeadUse(resource) && session::GuestRole() && g_set.model != kHostCharacter && brought_.Is(resource) && !(HeadUse(resource) & players::ChosenHead());
    }
    float TopOf(PlayerId id) const { const auto it = dressed_.find(id); return it == dressed_.end() ? 0 : it->second.top; }

    void After(float) override {
        const auto& bodies = players::Bodies();
        const bool echo = std::any_of(bodies.begin(), bodies.end(), [](const Drawn& d) { return d.id == players::kEcho; });
        if (!on_ || (!session::Up() && !echo)) return;
        // While Sam is hidden, in a scene or just being dressed, what he wore before still holds. A load that began in this very
        // update may have taken him already.
        const u64 now = NowMs();
        u8* sam = g_world.entity;
        if (!g_world.in || g_world.phase != Phase::world || game::LoadBusy() || !Shown(sam)) { calm_since_ = now; return; }
        if (now - calm_since_ < 2000) return;
        const auto tree = Tree(sam);
        const u64 sign = Sign(tree);
        if (sign == sign_ && now < next_scan_) return;
        sign_ = sign;
        next_scan_ = now + 200;
        Scan(sam, tree, now);
        if (session::Up() && !session::Mine(Key())) PublishAll();   // the object was taken away: a renewed session, another number
    }

    // ---- things that hang on nobody (props.cpp)
    static Bytes Describe(u8* e) {
        Piece p;
        const u8* r = ResourceOf(e);
        if (!r) return {};
        p.parent = 1;                                    // it hangs on no joint
        p.resource = p.mount = IdOf(r);
        TellParts(e, p);
        return Encode(p);
    }
    u8* StandAlone(const Bytes& told, const Transform& at, Guid& id, const char*& why) {
        Piece p;
        why = "not understood";
        if (!on_ || !*Entities || !Decode(told, p)) return nullptr;
        why = "this piece cannot be copied";
        if (unfit_.contains(p.resource)) return nullptr;
        id = NewId(0x50524F50);
        u8* e = nullptr;
        const bool whole = Guarded("a thing in flight", [&] {
            u8* copy = CopyOf(p.resource, why);
            if (!copy) return;
            why = "not made";
            e = Stand(copy, at, id);
            if (e) { Looks(e, p); why = ""; }
        });
        if (!whole) {
            unfit_.insert(p.resource);
            why = "fault";
            if (e) left_.push_back({id, NowMs()});
            return nullptr;
        }
        return e;
    }

    // gear list | bodies | components <player> <field> | only <name>|all | lights | light <n> 0|1 | glow      the test body is player 254
    std::string Command(const std::vector<std::string>& a) override {
        if (!g_world.in || !Usable(g_world.entity) || !*Entities) return Fail("no world");
        if (a.size() == 1 && a[0] == "list") return ListOwn();
        if (a.size() == 1 && a[0] == "bodies") return ListBodies();
        if (a.size() == 3 && a[0] == "components") return ListComponents(std::atoi(a[1].c_str()), std::atoi(a[2].c_str()));
        if (a.size() == 1 && a[0] == "lights") return ListLights();
        if (a.size() == 1 && a[0] == "glow") return ListGlow();
        if (a.size() == 3 && a[0] == "light") {          // one of the own, by its number in the list
            const auto all = OwnLights();
            const std::size_t n = static_cast<std::size_t>(std::atoi(a[1].c_str()));
            if (n >= all.size()) return Fail("no such light");
            At<u8>(all[n].second, kLightOn) = a[2] != "0";
            return Ok();
        }
        if (a.size() == 2 && a[0] == "only") {
            only_ = a[1] == "all" ? "" : a[1];
            for (auto& [id, b] : dressed_) for (Hung& h : b.hung) h.next = 0;
            return Ok();
        }
        return Fail("list, bodies, components <player> <field>, only <name>|all, lights, light <n> 0|1, glow");
    }

private:
    static ObjKey Key() { return MakeKey(kGear, MadeId(session::Self(), 0)); }
    static ObjKey LightsKey() { return MakeKey(kLights, MadeId(session::Self(), 0)); }
    void PublishAll() {
        session::Create(Key());                          // empty fields too: the object may still be there, with what he wore before the line was lost
        for (unsigned f = 0; f < kAllFields; ++f) session::Set(Key(), f, own_[f]);
        session::Create(LightsKey());
        session::Set(LightsKey(), 0, lights::Write(own_lights_));
        session::Set(LightsKey(), 1, lights::Write(own_glow_.parts));
    }
    // Whose it is says the key: a removed object has no owner any more.
    void Take(const session::Update& u) {
        const PlayerId who = MadeBy(u.key);
        if (who == session::Self() || u.id() != MadeId(who, 0)) return;
        if (u.removed) { others_.erase(who); return; }
        Outfit& o = others_[who];
        for (unsigned f = 0; f < kAllFields && f < u.data.size(); ++f)
            if ((u.added || u.has(f)) && !o.Take(f, u.data[f])) ++counters["bad_pieces"];
    }

    void TakeLights(const session::Update& u) {
        const PlayerId who = MadeBy(u.key);
        if (who == session::Self() || u.id() != MadeId(who, 0)) return;
        if (u.removed) { lights_.erase(who); glow_.erase(who); return; }
        if (!u.data.empty() && !lights::Read(u.data[0], lights_[who])) ++counters["bad_lights"];
        if (u.data.size() < 2 || !(u.added || u.has(1))) return;
        Glowing& g = glow_[who];
        if (!lights::Read(u.data[1], g.parts)) ++counters["bad_lights"];
        g.rev = ++glow_revs_;
    }

    // ------------------------------------------------------------ the own Sam
    struct Node { u8* e; int parent; };                 // parent: index, -1 = Sam
    static std::vector<Node> Tree(u8* sam) {
        std::vector<Node> v;
        const HoldSrw lock(&*TreeLock, HoldSrw::shared);
        const auto children = [&](u8* e, int parent) {
            for (u8* c = At<u8*>(e, 0x88); c && v.size() < 400; c = At<u8*>(c, 0x90)) v.push_back({c, parent});
        };
        children(sam, -1);
        std::size_t begin = 0;
        for (int depth = 0; depth < 2; ++depth) {       // cargo on the backpack, the BB in its pod
            const std::size_t end = v.size();
            for (; begin < end; ++begin) children(v[begin].e, static_cast<int>(begin));
        }
        return v;
    }
    // Changes when a piece comes, goes, is hidden or moves to another mount: that is sent at once.
    static u64 Sign(const std::vector<Node>& tree) {
        u64 h = 1469598103934665603ull;
        const auto mix = [&h](u64 v) { h = (h ^ v) * 1099511628211ull; h ^= h >> 29; };
        for (const Node& n : tree) {
            u8* mover = At<u8*>(n.e, 0xC0);
            mix(reinterpret_cast<u64>(n.e));
            mix(static_cast<u64>(n.parent) << 1 | (At<u64>(n.e, 0x98) >> 1 & 1));
            if (!mover || !Hangs(mover)) continue;
            mix(At<u64>(mover, 0xD0));
            mix(At<u64>(mover, 0xD8));
            if (TypeOf(mover) == TCustomMover.at) mix(At<u64>(mover, 0x280));
        }
        return h;
    }
    static bool Hangs(u8* mover) { return IsA(TypeOf(mover), TMover); }

    enum class Kind { none, gear, cargo };
    static Kind KindOf(u8* e, u8* resource) {
        if (Names().contains(IdOf(resource))) return Kind::gear;
        void* t = TypeOf(resource);
        if (IsA(t, TEquipment) || IsA(t, TThrowable)) return Kind::gear;
        return FindComponent(e + 0xA0, TCargo.at) ? Kind::cargo : Kind::none;
    }
    // The shared name of a piece of cargo. Weapons are pieces of cargo too.
    static u64 NetOf(u8* e) {
        u8* c = FindComponent(e + 0xA0, TCargo.at);
        u8* bag = c ? At<u8*>(c, 0x58) : nullptr;
        return bag && At<u8*>(bag, 0xF8) == e + 0x20 ? cargo::NetOf(At<u64>(bag, 0x18)) : 0;
    }
    // How a piece hangs. nullptr, or why it cannot be sent.
    static const char* Read(u8* e, u8* parent, bool on_body, Piece& p) {
        u8* mover = At<u8*>(e, 0xC0);
        if (!mover) return "no mover";
        if (!Hangs(mover)) return "another kind of mover";
        const Link link = At<Link>(mover, 0xD0);
        if (!link.name) return "no mount";
        Mat m = FromColumns(link.m);
        i32 joint = -1;
        if (TypeOf(mover) == TCustomMover.at) {         // a place of its own that has to meet the mount: a weapon's grip
            const Link own = At<Link>(mover, 0x280);
            Mat grip;
            if (Resolve(e, own, joint, grip)) m = m * Inverse(JointPlace(e, joint) * grip);
        }
        p.mount = link.name;
        p.place = ToRigid(m * FromColumns(&At<float>(mover, 0x60)));
        if (!Sane(p.place)) return "a place without sense";
        Mat f;
        if (!Resolve(parent, ToLink(p.mount, p.place), joint, f)) return "the parent has no such mount";
        p.joint = kNoJoint;
        p.from_joint = {};
        if (on_body && joint >= 0 && joint < kNoJoint) { p.joint = static_cast<u8>(joint); p.from_joint = ToRigid(f); }
        p.net = NetOf(e);
        TellParts(e, p);
        return nullptr;
    }
    static void TellParts(u8* e, Piece& p) {
        for (const auto& [c, look] : Variations(e)) if (p.variations.size() < kMostVariations) p.variations.push_back(look);
        const Parts parts = PartsOf(e);
        p.part_count = static_cast<u16>(parts.count);
        p.parts.assign((p.part_count + 7u) / 8, 0);
        for (i32 i = 0; i < parts.count; ++i)
            if (At<u8>(parts.controllers, static_cast<std::size_t>(i) * kController + kOwnFlag)) p.parts[static_cast<std::size_t>(i) / 8] |= static_cast<u8>(1 << i % 8);
    }

    struct Slot {
        Guid entity;                 // the piece in this field; empty = free
        bool there = false, used = false;   // in this scan: the entity still exists; it was read
        Piece sent;
        Rigid last;
        u64 still_since = 0;
        bodies::JointWatch bend;
    };
    void Scan(u8* sam, const std::vector<Node>& tree, u64 now) {
        for (Slot& s : slots_) s.there = s.used = false;
        std::set<Guid> on_head;
        for (const Node& n : tree)
            if (const u8* r = Shown(n.e) ? ResourceOf(n.e) : nullptr; r && HeadUse(IdOf(r))) on_head.insert(IdOf(r));
        brought_.Look(on_head, now);
        const auto field_of = [&](const Guid& id) {
            for (unsigned f = 1; f < kFields; ++f) if (slots_[f].entity == id) return f;
            return 0u;
        };
        for (const Node& n : tree) if (Shown(n.e)) if (const unsigned f = field_of(IdOf(n.e))) slots_[f].there = true;
        std::vector<unsigned> fields(tree.size(), 0);
        i64 own = 0, left_out = 0;
        bool joints = false;
        const auto take = [&](std::size_t i, Kind kind, const Guid& resource) {
            const Node& n = tree[i];
            const unsigned parent = n.parent < 0 ? 0 : fields[static_cast<std::size_t>(n.parent)];
            unsigned f = field_of(IdOf(n.e));
            if (!f) {
                // The field of a piece of the same kind that has just gone, if there is one: after a load that is the same piece again.
                const unsigned begin = kind == Kind::cargo ? kFirstCargo : 1, end = kind == Kind::cargo ? kFields : kFirstCargo;
                for (unsigned k = begin; k < end; ++k) {
                    if (slots_[k].there || slots_[k].used) continue;
                    if (slots_[k].entity && slots_[k].sent.resource == resource) { f = k; break; }
                    if (!f) f = k;
                }
                if (!f) { ++left_out; return; }
            }
            Piece p;
            p.parent = static_cast<u8>(parent);
            p.resource = resource;
            if (Read(n.e, n.parent < 0 ? sam : tree[static_cast<std::size_t>(n.parent)].e, !parent, p)) return;
            slots_[f].entity = IdOf(n.e);
            slots_[f].used = true;
            fields[i] = f;
            ++own;
            Offer(f, p, now);
            // A headpiece on the root gets its joints from the body, and hangs elsewhere for the others.
            if (kind == Kind::gear && (p.parent || p.joint != 0)) joints |= slots_[f].bend.Look(ModelOf(n.e), now);
        };
        std::vector<std::pair<double, std::size_t>> cargo;
        std::vector<std::size_t> in_cargo;              // weapons in a case: they come after it
        for (std::size_t i = 0; i < tree.size(); ++i) {
            u8* e = tree[i].e;
            u8* resource = Shown(e) ? ResourceOf(e) : nullptr;
            if (!resource) continue;
            Kind kind = KindOf(e, resource);
            if (tree[i].parent >= 0) {
                u8* parent = tree[static_cast<std::size_t>(tree[i].parent)].e;
                u8* on = ResourceOf(parent);
                // Its pads, covers and straps have many names; whatever has a mount and a model there belongs to it.
                if (kind == Kind::none && on && IdOf(on) == Backpack() && ModelOf(e) && At<u8*>(e, 0xC0) && Hangs(At<u8*>(e, 0xC0))) kind = Kind::gear;
                if (kind == Kind::gear && on && KindOf(parent, on) == Kind::cargo) in_cargo.push_back(i);
                if (!fields[static_cast<std::size_t>(tree[i].parent)]) continue;
            }
            if (kind == Kind::gear && HostsOwn(IdOf(resource))) continue;
            if (kind == Kind::gear) take(i, kind, IdOf(resource));
            else if (kind == Kind::cargo) cargo.push_back({At<Transform>(e, 0xE8).pos[2], i});
        }
        std::sort(cargo.begin(), cargo.end());          // when there is more than can be shown: the lowest rows
        for (const auto& [z, i] : cargo) take(i, Kind::cargo, IdOf(ResourceOf(tree[i].e)));
        for (const std::size_t i : in_cargo) if (fields[static_cast<std::size_t>(tree[i].parent)]) take(i, Kind::gear, IdOf(ResourceOf(tree[i].e)));
        for (unsigned f = 1; f < kFields; ++f)
            if (!slots_[f].used && slots_[f].entity) { joints |= !slots_[f].bend.posed.empty(); slots_[f] = {}; Publish(f, {}); }
        if (joints) PublishJoints();
        if (shines_) {
            std::vector<lights::Light> lit;
            std::vector<lights::Glow> glow;
            GlowOf(sam, 0, glow);
            for (std::size_t i = 0; i < tree.size(); ++i) if (fields[i]) { LitOn(tree[i].e, fields[i], lit); GlowOf(tree[i].e, fields[i], glow); }
            PublishLights(std::move(lit), now);
            PublishGlow(std::move(glow), now);
        }
        ScanBody(sam);
        counters["own"] = own;
        counters["left_out"] = left_out;
    }
    // The lamp of the Odradek, the glow of the pod, the lamp under a weapon: all are the same component on a piece. The Odradek has its only while it
    // shines. Sam's own body has four too, for scenes and effects: they always read as on and show nothing, so nobody is told of them.
    static void LitOn(u8* e, unsigned field, std::vector<lights::Light>& all) {
        for (u8* c : Components(e)) {
            if (!c || TypeOf(c) != TLights.at || !At<u8>(c, kLightOn) || all.size() >= lights::kMost) continue;
            const u8* r = At<u8*>(c, 0x30);
            if (!r) continue;
            lights::Light l;
            l.field = static_cast<u8>(field);
            l.resource = IdOf(r);
            l.tinted = At<u8>(c, kLightTinted) != 0;
            for (unsigned k = 0; k < 4 && l.tinted; ++k) l.colour[k] = lights::Pack(At<float>(c, kLightColour + k * 4));
            all.push_back(l);
        }
    }
    void PublishLights(std::vector<lights::Light> lit, u64 now) {
        std::sort(lit.begin(), lit.end(), [](const auto& a, const auto& b) { return a.field != b.field ? a.field < b.field : a.resource < b.resource; });
        counters["lights"] = static_cast<i64>(lit.size());
        if (!lights::Tell(lit, own_lights_, static_cast<double>(now - lights_ms_))) return;
        own_lights_ = std::move(lit);
        lights_ms_ = now;
        ++counters["lights_sent"];
        if (session::Up()) session::Set(LightsKey(), 0, lights::Write(own_lights_));
    }
    // What the game gave a brightness or a colour of its own: the lines of the suit and the exoskeleton, the Odradek, a load, the Dollman.
    static void GlowOf(u8* e, unsigned field, std::vector<lights::Glow>& all) {
        std::map<u32, lights::Glow> parts;
        for (const ShaderValue& v : ShaderValues(e))
            for (unsigned n = 0; n < std::size(lights::kGlowNames); ++n) if (v.name == lights::kGlowNames[n] && v.count == lights::kGlowCounts[n]) parts[v.part].Put(n, v.v);
        for (auto& [part, g] : parts) {
            g.part = part;
            g.field = static_cast<u8>(field);
            all.push_back(g);
        }
    }
    void PublishGlow(std::vector<lights::Glow> glow, u64 now) {
        std::sort(glow.begin(), glow.end());
        counters["glow"] = static_cast<i64>(glow.size());
        if (!lights::Tell(glow, own_glow_.parts, static_cast<double>(now - glow_ms_))) return;
        own_glow_ = {std::move(glow), ++glow_revs_};
        glow_ms_ = now;
        ++counters["glow_sent"];
        if (session::Up()) session::Set(LightsKey(), 1, lights::Write(own_glow_.parts));
    }
    void PublishJoints() {
        std::vector<std::pair<u8, const pose::PiecePose*>> all;
        for (unsigned f = 1; f < kFirstCargo; ++f) if (!slots_[f].bend.posed.empty()) all.push_back({static_cast<u8>(f), &slots_[f].bend.posed});
        const auto fields = pose::Write(all);
        for (unsigned i = 0; i < kAllFields - kFields; ++i) Publish(kFields + i, i < fields.size() ? fields[i] : Bytes{});
        counters["joints_fields"] = static_cast<i64>(fields.size());
    }
    // Loads sway while Sam walks: only a real move is sent, and where it came to rest.
    void Offer(unsigned f, const Piece& p, u64 now) {
        Slot& s = slots_[f];
        if (Way(p.place, s.last) > 0.002f || Turn(p.place, s.last) > 0.01f) { s.last = p.place; s.still_since = now; }
        const float way = Way(p.place, s.sent.place), turn = Turn(p.place, s.sent.place);
        const bool moved = way > 0.03f || turn > 0.1f;
        const bool rested = (way > 0.002f || turn > 0.01f) && now - s.still_since >= 500;
        if (!own_[f].empty() && p.SameButPlace(s.sent) && !moved && !rested) return;
        s.sent = p;
        Publish(f, Encode(p));
    }
    static BodyParts BodyOf(u8* sam) {
        BodyParts b;
        const Parts p = PartsOf(sam);
        for (i32 i = 0; i < p.count; ++i)
            for (unsigned k = 0; k < std::size(kBodyParts); ++k)
                if (p.names[i] == kBodyParts[k]) {
                    b.known |= 1u << k;
                    if (At<u8>(p.controllers, static_cast<std::size_t>(i) * kController + kOwnFlag)) b.shown |= 1u << k;
                }
        for (const auto& [c, look] : Variations(sam)) {
            const auto it = std::find(SkeletonLooks().begin(), SkeletonLooks().end(), look);
            if (it != SkeletonLooks().end()) b.look = static_cast<u8>(it - SkeletonLooks().begin());
        }
        return b;
    }
    void ScanBody(u8* sam) {
        const BodyParts b = BodyOf(sam);
        Bytes out;
        Writer w(out);
        w.U32(b.known); w.U32(b.shown); w.U8(b.look);
        Publish(0, out);
    }
    void Publish(unsigned f, const Bytes& b) {
        if (own_[f] == b) return;
        own_[f] = b;
        mine_.Take(f, b);
        ++counters["sent"];
        if (session::Up()) session::Set(Key(), f, b);
    }

    // ------------------------------------------------------------ the others' bodies
    static bool Holds(const std::vector<cargo::Held>& held, u64 net) { return std::any_of(held.begin(), held.end(), [&](const cargo::Held& h) { return h.net == net; }); }
    void Dress(const Drawn& d, Dressed& b, const Outfit& o, const std::vector<cargo::Held>& held, double away) {
        const u64 now = NowMs();
        if (!b.helpers && !(b.helpers = GiveHelpers(d))) return;
        // The body's own parts first: a look put onto the body also reaches what hangs on it.
        if (b.body_rev != o.rev[0] && now >= b.body_next) {
            if (ShowBody(d.entity, o.body)) b.body_rev = o.rev[0];
            else b.body_next = now + 5000;
        }
        const bodies::Kind* kind = bodies::FindKind(d.model);
        const u8 covers = kind ? kind->covers : 0;
        for (unsigned f = 1; f < kFields; ++f) {
            Hung& h = b.hung[f];
            const Piece* p = o.piece[f] ? &*o.piece[f] : nullptr;
            // The table is quicker than the fields and has the last word: put down, given away, delivered or lost is gone from the back at once.
            if (p && table_ && p->net && !Holds(held, p->net)) p = nullptr;
            if (p && (!Wanted(*p, f, away, h.entity != nullptr) || HeadUse(p->resource) & covers)) p = nullptr;
            if (h.rev != o.rev[f] && !h.entity) {
                if (!p || !p->SameButPlace(h.as)) { h.fails = 0; h.next = 0; h.why = ""; }   // a piece that only moved is no new chance
                h.rev = o.rev[f];
            }
            if (!p) { if (h.entity) Drop(b, f); continue; }
            if (h.entity) {
                if (h.rev == o.rev[f] && h.joints_rev == o.joints_rev && now < h.next) continue;
                h.next = now + 1000;
                if (!h.Alive()) { ++counters["lost"]; Forget(b, f); Later(h, now, "it vanished"); continue; }
                if (h.rev != o.rev[f]) {
                    if (h.as.resource != p->resource || h.as.variations != p->variations) { Drop(b, f); continue; }
                    u8* parent = ParentOf(d, b, *p, f);
                    if (!parent || !Attach(parent, h.entity, *p, h.as.parent != p->parent)) { Drop(b, f); Later(h, now, "no mount"); continue; }
                    h.settled = false;
                    h.as = *p;
                    h.rev = o.rev[f];
                }
                if (!h.settled) {
                    u8* parent = ParentOf(d, b, *p, f);
                    if (parent && !(h.settled = OnHead(parent, h.entity, *p))) h.next = now + 50;
                }
                Bend(h, o, f);
                Tend(d, h, HatTop(p->resource), f >= kFirstCargo);
                ShowParts(h.entity, *p);
                continue;
            }
            if (now < h.next || made_ >= kNewPerFrame) continue;
            u8* parent = ParentOf(d, b, *p, f);
            if (!parent) continue;                       // its turn comes when that is there
            ++made_;
            Hang(d, h, parent, *p, now);
            Bend(h, o, f);
        }
    }
    // Its joints as they are on the one who wears it.
    static void Bend(Hung& h, const Outfit& o, unsigned f) {
        if (!h.entity || h.joints_rev == o.joints_rev) return;
        h.joints_rev = o.joints_rev;
        pose::PiecePose p = o.PoseOf(f);
        if (p.empty() && !h.posed) return;
        if (!h.posed) h.posed = std::make_unique<bodies::PosedPiece>(ModelOf(h.entity));
        h.posed->Set(std::move(p));
    }
    // The bodies come without the mounts that follow the pose; the component is the local Sam's kind and needs nothing but the joints.
    // False: not yet.
    bool GiveHelpers(const Drawn& d) {
        if (FindComponent(d.entity + 0xA0, THelpers.at)) return true;
        u8* resource = SamsMounts();
        if (!resource) return false;
        if (!CreateComponent(d.entity, resource, 0)) { LogError("gear: a body gets no moving mounts"); return true; }
        const Guid id = IdOf(resource);
        if (FindObject(nullptr, &id) == resource) given_[d.id] = {IdOf(d.entity), id, resource};    // else nobody could tell when it goes
        return true;
    }
    static u8* SamsMounts() {
        u8* sam = Usable(g_world.entity) ? FindComponent(g_world.entity + 0xA0, THelpers.at) : nullptr;
        return sam ? At<u8*>(sam, 0x30) : nullptr;
    }
    // False: his mounts went with their table, and nothing may hang on him until he has new ones. The game reads the table too, when something is hung on him
    // and when he goes: the component gets the local Sam's before anything else is done with it. The old one is gone and is not counted down.
    bool MountsLast(const Drawn& d, Dressed& b) {
        const auto it = given_.find(d.id);
        if (it == given_.end()) return true;
        Given& g = it->second;
        if (g.body != IdOf(d.entity)) { given_.erase(it); return true; }
        u8* spare = SamsMounts();
        const u64 now = NowMs();
        const auto act = g.table.Step(now, FindObject(nullptr, &g.id) == g.resource, spare != nullptr);
        if (act == players::MountTable::fine) return true;
        if (act == players::MountTable::let_go) {
            ++counters["mounts_gone"];
            Log("gear: the mounts of a player were unloaded: he gets new ones");
            Leave(b);
            b = {};
            b.serial = d.serial;
        }
        u8* c = FindComponent(d.entity + 0xA0, THelpers.at);
        const auto take = [&] {
            if (!c || g.taken == spare) return;          // asked by what was counted: another one can come to lie where the old one was
            InterlockedIncrement(reinterpret_cast<long*>(spare + 8));
            At<u8*>(c, 0x30) = g.taken = spare;
        };
        if (spare && IdOf(spare) == g.id) take();         // the same one, loaded again: what the component worked out from it still fits
        if (act != players::MountTable::renew) return false;
        take();
        if (c) RemoveComponent(d.entity, c, 1);
        given_.erase(it);
        return true;
    }
    static void Tend(const Drawn& d, Hung& h, float hat, bool cargo) {
        h.top = cargo ? static_cast<float>(At<Transform>(h.entity, 0xE8).pos[2] - d.head[2]) + 0.2f : hat;   // a case and a little more
        if (At<u64>(h.entity, 0x98) >> 9 & 1) Wake(h.entity, true, true);
    }
    static void Top(Dressed& b) {
        float top = 0;
        for (const Hung& h : b.hung) if (h.entity) top = std::max(top, h.top);
        for (const auto& [net, l] : b.load) if (l.hung.entity) top = std::max(top, l.hung.top);
        b.top += (top - b.top) * 0.1f;                   // a name does not jump
    }

    // What he carries stands a hand's breadth from the lamp, and his copy moves a little differently: nothing within a metre casts a shadow in its light.
    static void ClearOfHimself(u8* c) {
        u8* rep = At<u8*>(c, 0x40);
        const i32 n = rep ? At<i32>(rep, 0x30) : 0;
        u8* rows = n > 0 && n < 16 ? At<u8*>(rep, 0x38) : nullptr;
        for (i32 i = 0; rows && i < n; ++i) {
            u8* light = At<u8*>(rows, static_cast<std::size_t>(i) * 0x150 + 0xB0);
            if (light && TypeName(light) == "SpotLight" && At<float>(light, 0x460) < 1) At<float>(light, 0x460) = 1;      // as SpotLight.SetShadowNearPlane, 0x1403cdb80
        }
    }
    // The passive copies come without lights. One that is on at his gets made here, of the same resource; after that it is only switched.
    void Shine(const Drawn& d, Dressed& b) {
        static const std::vector<lights::Light> dark;
        const auto it = lights_.find(d.id);
        const auto& want = d.id == players::kEcho ? own_lights_ : it != lights_.end() ? it->second : dark;
        if (want.empty() && b.lights.empty()) return;
        const auto on = [&](unsigned field) -> u8* {
            return field && field < kFields && b.hung[field].Alive() ? b.hung[field].entity : nullptr;
        };
        std::erase_if(b.lights, [](const Dressed::Lit& l) { return !Usable(FindEntity(nullptr, &l.on)); });   // it went with what it was on
        std::vector<const u8*> lit;
        for (const lights::Light& l : want) {
            u8* e = on(l.field);
            if (!e) continue;
            const Guid id = IdOf(e);
            auto has = std::find_if(b.lights.begin(), b.lights.end(), [&](const Dressed::Lit& x) { return x.on == id && x.resource == l.resource; });
            if (has == b.lights.end()) {
                u8* r = FindObject(nullptr, &l.resource);
                if (!r || TypeOf(r) != TLightsResource.at) { ++counters["lights_missing"]; continue; }
                u8* c = nullptr;
                for (u8* x : Components(e)) if (x && TypeOf(x) == TLights.at && At<u8*>(x, 0x30) == r) c = x;
                if (!c) { c = CreateComponent(e, r, 0); ++counters["lights_made"]; }
                has = b.lights.insert(b.lights.end(), {id, l.resource, c});   // also when it could not be made: it is not tried in every frame
            }
            u8* c = has->component;
            if (!c) continue;
            At<u8>(c, kLightTinted) = l.tinted;
            for (unsigned k = 0; k < 4 && l.tinted; ++k) At<float>(c, kLightColour + k * 4) = lights::Unpack(l.colour[k]);
            At<u8>(c, kLightOn) = 1;
            ClearOfHimself(c);
            lit.push_back(c);
        }
        for (const Dressed::Lit& l : b.lights) if (l.component && std::find(lit.begin(), lit.end(), l.component) == lit.end()) At<u8>(l.component, kLightOn) = 0;
    }

    // The same values for the copies. What his body has is for Sam's suit: another character has it on the exoskeleton that hangs on him.
    void GlowOn(const Drawn& d, Dressed& b) {
        static const Glowing nothing;
        const auto it = glow_.find(d.id);
        const Glowing& want = d.id == players::kEcho ? own_glow_ : it != glow_.end() ? it->second : nothing;
        const u64 now = NowMs();
        if (b.glow_rev == want.rev && now < b.glow_next) return;
        b.glow_rev = want.rev;
        b.glow_next = now + 200;                         // a piece that was hung in the meantime
        const auto set = [](u8* e, const lights::Glow& g) {
            for (unsigned n = 0; n < std::size(lights::kGlowNames); ++n) {
                if (!(g.has >> n & 1)) continue;
                float v[4]{};
                g.Get(n, v);
                SetVariable(At<u8*>(e, 0xD8), &lights::kGlowNames[n], v, lights::kGlowCounts[n], &g.part);
            }
        };
        auto before = std::move(b.glow);
        b.glow.clear();
        for (const lights::Glow& g : want.parts) {
            u8* e = !g.field ? (d.model == kHostCharacter ? d.entity : b.skeleton.Alive() ? b.skeleton.entity : nullptr)
                             : g.field < kFields && b.hung[g.field].Alive() ? b.hung[g.field].entity : nullptr;
            if (!Usable(e) || !At<u8*>(e, 0xD8)) continue;
            const auto key = std::make_pair(IdOf(e), g.part);
            const auto was = before.find(key);
            if (was == before.end() || !(was->second == g)) set(e, g);
            if (was != before.end()) before.erase(was);
            b.glow[key] = g;
        }
        for (auto& [key, g] : before) {                  // he told of it, and does no more
            u8* e = FindEntity(nullptr, &key.first);
            if (!Usable(e) || !At<u8*>(e, 0xD8)) continue;
            const u8 has = g.has;
            g = {};
            g.has = has & 3;
            g.part = key.second;
            set(e, g);
        }
    }

    // Only Sam's porter suit has the exoskeletons, as parts of it. On everybody else a second one hangs with nothing else to be seen, and
    // takes over the joints of the body.
    void Exoskeleton(const Drawn& d, Dressed& b, const Outfit& o, double away) {
        const u64 now = NowMs();
        Hung& h = b.skeleton;
        BodyParts look = o.body;
        look.known = kExoskeletonParts;                  // or a hood would come up with it
        look.shown &= o.body.known & kExoskeletonParts;
        static const bodies::Kind* const suit = bodies::FindKind(kHostCharacter);
        const bool wanted = look.shown && d.model != kHostCharacter && away < kGearDistance * (h.entity ? 1.1 : 1) && only_.empty();
        if (!wanted || (h.entity && now >= h.next && !h.Alive())) { Drop(h); h.posed.reset(); }   // it is not in the world in the very frame it was made
        if (!wanted || bodies::Want(*suit) != bodies::Load::ready) return;
        if (!h.entity) {
            if (now < h.next || made_ >= kNewPerFrame) return;
            Piece p;
            p.resource = suit->resource;
            p.mount = JointName(d.entity, 0);
            ++made_;
            Hang(d, h, d.entity, p, now);
            if (!h.entity) return;
            SetVisible(h.entity, 0);                     // until it is only the exoskeleton
            static const std::vector<bodies::JointPair> all;
            h.posed = std::make_unique<bodies::PosedPiece>(ModelOf(h.entity), &all);
            h.next = now + 200;
            h.rev = 0;
        }
        if (h.rev == o.rev[0] && now < h.next) return;
        const bool first = !h.rev && now < h.next;
        h.rev = o.rev[0];
        if (!first) h.next = now + 1000;
        if (At<u64>(h.entity, 0x98) >> 9 & 1) Wake(h.entity, true, true);
        ShowBody(h.entity, look);
        const Parts parts = PartsOf(h.entity);
        for (i32 i = 0; i < parts.count; ++i) {
            u8* c = parts.controllers + static_cast<std::size_t>(i) * kController;
            const u32* const end = kBodyParts + 6;
            if (std::find(kBodyParts, end, parts.names[i]) != end) continue;
            if (const bool on = parts.names[i] == kSuitGroup; (At<u8>(c, kOwnFlag) != 0) != on) ShowPart(c, on);
        }
        std::array<u8*, 8> kids{};                       // his face is an entity of its own
        std::size_t n = 0;
        {
            const HoldSrw lock(&*TreeLock, HoldSrw::shared);
            for (u8* c = At<u8*>(h.entity, 0x88); c && n < kids.size(); c = At<u8*>(c, 0x90)) kids[n++] = c;
        }
        for (std::size_t i = 0; i < n; ++i) if (Shown(kids[i])) SetVisible(kids[i], 0);
        if (!first && !Shown(h.entity)) SetVisible(h.entity, 1);
    }

    // What the table says this player carries and no field shows: more than there are fields for, or a player whose own game does not tell.
    void DressLoad(const Drawn& d, Dressed& b, const Outfit& o, const std::vector<cargo::Held>& held, double away) {
        const u64 now = NowMs();
        std::erase_if(b.load, [&](auto& x) {
            if (Holds(held, x.first)) return false;
            Drop(x.second.hung);
            return true;
        });
        if (!b.load.empty()) away /= 1.1;                // or it comes and goes at the edge
        const int most = away < kNear ? kMostLoad : away < kCargoDistance ? static_cast<int>(kFields - kFirstCargo) : 0;
        // On a vehicle the game hides what hangs on his hips and what he held. The table still has it, his fields say what is to be seen.
        const bool rides = VehicleOf(d.id) != nullptr;
        int drawn = 0;
        std::map<u8, float> height;                      // by slot, of what has no place of its own
        for (const cargo::Held& h : held) {
            const Guid* mount = CargoMount(h.slot);
            if (!mount) continue;
            const bool field = std::any_of(o.piece.begin(), o.piece.end(), [&](const auto& p) { return p && p->net == h.net; });
            const auto it = b.load.find(h.net);
            const bool wanted = !field && !rides && drawn < most && (only_.empty() || only_ == "cargo");
            ++drawn;
            if (!wanted) {
                if (it != b.load.end()) { Drop(it->second.hung); b.load.erase(it); }
                continue;
            }
            Load& l = it != b.load.end() ? it->second : b.load[h.net];
            if (it == b.load.end()) l.hung.next = now + kFieldLate;
            const bool due = now >= l.hung.next;
            if (due && !l.model.resource) l.model = cargo::ModelOf(h);
            const float below = height[h.slot];
            height[h.slot] += 0.06f * static_cast<float>(std::max<u8>(l.model.volume, 2));
            if (!due) continue;
            // A piece that came as gear without a name in the table is this one.
            if (std::any_of(o.piece.begin(), o.piece.end(), [&](const auto& p) { return p && !p->net && p->resource == l.model.resource; })) { Drop(l.hung); l.hung.next = now + 1000; continue; }
            if (l.hung.entity) {
                l.hung.next = now + 1000;
                if (!l.hung.Alive()) { ++counters["lost"]; Leave(l.hung); Later(l.hung, now, "it vanished"); continue; }
                // Not by its revision: that also counts every bit of damage.
                const bool moved = l.as.slot != h.slot || (Placed(h) ? std::hypot(l.as.offset[0] - h.offset[0], l.as.offset[1] - h.offset[1], l.as.offset[2] - h.offset[2]) > 0.03f : l.height != below);
                // Its colour may come later than its model: with the record, or with the table's row.
                if (!l.model.colour) l.model.colour = cargo::ModelOf(h).colour;
                if (moved || (l.model.colour && l.hung.as.variations.empty())) { Drop(l.hung); continue; }
                Tend(d, l.hung, 0, true);
                continue;
            }
            if (made_ >= kNewPerFrame) continue;
            if (!l.model.resource) { Later(l.hung, now, "its model is not loaded"); continue; }
            Piece p;
            p.resource = l.model.resource;
            p.mount = *mount;
            p.net = h.net;
            if (l.model.colour) p.variations.push_back(l.model.colour);
            u8* parent = d.entity;
            if (h.slot == 1) {
                parent = nullptr;
                for (unsigned f = 1; f < kFirstCargo; ++f)
                    if (o.piece[f] && o.piece[f]->resource == Backpack() && b.hung[f].Alive()) { parent = b.hung[f].entity; PlaceOnBack(d.entity, parent, *o.piece[f], h, below, p); }
                if (!parent) continue;                   // its turn comes when the backpack is there
            } else {
                p.place.pos.z = below;
                PlaceBySam(p);
            }
            ++made_;
            l.as = h;
            l.height = below;
            Hang(d, l.hung, parent, p, now);
        }
    }
    static bool Placed(const cargo::Held& h) { return h.offset[0] != 0 || h.offset[1] != 0 || h.offset[2] != 0; }
    // The table has the place as it was seen from an upright Sam; without one the pieces lie on each other. Backpack and body are both
    // taken in their rest pose, so a bent back now does not get into it.
    static void PlaceOnBack(u8* body, u8* backpack, const Piece& worn, const cargo::Held& h, float below, Piece& p) {
        i32 joint;
        Mat mount;
        if (!Resolve(backpack, ToLink(p.mount, {}), joint, mount)) return;
        mount = JointPlace(backpack, joint) * mount;
        Mat place, rest;
        if (Placed(h) && !worn.parent && worn.joint <= pose::kSpineEnd && Resting(body, worn.joint, rest)) {
            for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) place.r[i * 3 + j] = h.rot[j * 3 + i]; place.t[i] = h.offset[i]; }
            place = Inverse(rest * ToMat(worn.from_joint)) * place;
        } else {
            std::copy(mount.t, mount.t + 3, place.t);
            place.t[2] += below;
        }
        const Rigid seen = ToRigid(Inverse(mount) * place);
        if (Sane(seen)) p.place = seen;
    }
    // Not every body has the mounts of Sam's arms and hips: the local Sam tells which joint they belong to.
    static void PlaceBySam(Piece& p) {
        i32 joint;
        Mat f;
        if (!Usable(g_world.entity) || !Resolve(g_world.entity, ToLink(p.mount, p.place), joint, f) || joint < 0 || joint >= pose::kJoints) return;
        p.joint = static_cast<u8>(joint);
        p.from_joint = ToRigid(f);
    }

    bool Wanted(const Piece& p, unsigned f, double away, bool there) const {
        if (!only_.empty() && only_ != NameOf(p.resource, f)) return false;
        const double slack = there ? 1.1 : 1;            // or it comes and goes at the edge
        return p.resource == Backpack() || away < (f >= kFirstCargo ? kCargoDistance : kGearDistance) * slack;
    }
    // Never the piece itself or something that hangs on it, whatever was sent: the engine ends itself, or goes round in circles.
    static u8* ParentOf(const Drawn& d, const Dressed& b, const Piece& p, unsigned f) {
        if (!p.parent) return d.entity;
        unsigned steps = 0;
        for (unsigned k = p.parent; k; k = b.hung[k].as.parent) if (k == f || ++steps > kFields) return nullptr;
        const Hung& h = b.hung[p.parent];
        return h.Alive() ? h.entity : nullptr;
    }
    static void Later(Hung& h, u64 now, const char* why) {
        h.why = why;
        h.next = now + std::min<u64>(1000ull << std::min(h.fails, 6u), 60000);
        ++h.fails;
    }
    // Let go, but not known to be out of the world: the engine may still be making it, or the body it hangs on lives on.
    // Nobody else would take it out, and a weapon put away long ago would stay in the hand. An identity is never used twice.
    struct Left { Guid id; u64 since; };
    static inline std::vector<Left> left_;
    static void Leave(Hung& h) {
        if (h.entity) left_.push_back({h.id, NowMs()});
        h.entity = nullptr;
    }
    static void Leave(Dressed& b) {
        for (Hung& h : b.hung) Leave(h);
        for (auto& [net, l] : b.load) Leave(l.hung);
        Leave(b.skeleton);
    }
    void ClearLeft() {
        const u64 now = NowMs();
        std::erase_if(left_, [&](const Left& l) {
            if (now - l.since < 100) return false;       // what goes together with its body is given the time to
            u8* e = FindEntity(nullptr, &l.id);
            if (Usable(e)) { RemoveEntity(e); ++counters["left_behind"]; return true; }
            return now - l.since > 20000;                // what the engine has not made by then does not come any more
        });
    }
    // The entity is gone or going, and with it whatever hangs on it.
    static void Forget(Dressed& b, unsigned f) {
        Leave(b.hung[f]);
        b.hung[f].posed.reset();
        b.hung[f].joints_rev = 0;
        b.hung[f].next = 0;
        for (unsigned k = 1; k < kFields; ++k) if (b.hung[k].entity && b.hung[k].as.parent == f) Forget(b, k);
    }
    static void Drop(Hung& h) {
        if (h.Alive()) { RemoveEntity(h.entity); h.entity = nullptr; }
        else Leave(h);
        h.next = 0;
    }
    static void Drop(Dressed& b, unsigned f) {
        Drop(b.hung[f]);
        Forget(b, f);
    }

    static u8* Stand(u8* copy, const Transform& at, const Guid& id) {
        u8* e = CreateEntity(copy, &at, &id);
        if (!e) return nullptr;
        InitEntity(e, nullptr, 0, 2, 0xFF);
        AddEntity(nullptr, e, 0);
        SetCollision(e, 0, 0);
        SetVisible(e, 1);
        return e;
    }
    void Looks(u8* e, const Piece& p) {
        const auto has = Variations(e);
        for (const Guid& look : p.variations)
            if (std::none_of(has.begin(), has.end(), [&](const auto& x) { return x.second == look; }) && !Vary(e, look)) ++counters["looks_missing"];
        ShowParts(e, p);
    }
    void Hang(const Drawn& d, Hung& h, u8* parent, const Piece& p, u64 now) {
        h.as = p;
        if (unfit_.contains(p.resource)) { Later(h, now, "this piece cannot be copied"); return; }
        const char* why = "";
        h.id = NewId(0x47454152);
        const bool whole = Guarded("gear piece", [&] {
            u8* copy = CopyOf(p.resource, why);
            Link l;
            if (!copy) return;
            why = "no mount";
            if (!Mount(parent, p, l)) return;
            why = "not made";
            if (FindEntity(nullptr, &h.id)) return;
            u8* e = Stand(copy, At<Transform>(d.entity, 0xE8), h.id);
            if (!e) return;
            h.entity = e;
            SetRate(e, 6);                               // the body's, or it trails behind
            why = "came without a model";
            if (!ModelOf(e)) return;
            why = "not attached";
            if (!Attach(parent, e, p, true)) return;
            Looks(e, p);
            why = nullptr;
        });
        if (whole && !why) {
            h.fails = 0;
            h.why = "";
            h.settled = false;
            h.next = now + 50;
            ++counters["made"];
            return;
        }
        // Half a piece is worse than none. One that faulted is not tried again in this world.
        // Three of them and it is not the piece: the framework's rule, which does not see faults caught here.
        if (!whole) {
            unfit_.insert(p.resource);
            why = "fault";
            if (moments_.Another(now)) ++faults;
            state = faults >= 3 ? FeatureState::failed : FeatureState::degraded;
            if (faults >= 3) Note("stopped after three faults");
        }
        if (h.entity) Guarded("gear removal", [&] { Drop(h); });
        else if (!whole) left_.push_back({h.id, now});
        h.entity = nullptr;
        ++counters["failed"];
        Later(h, now, why);
    }

    u8* CopyOf(const Guid& id, const char*& why) {
        why = "not loaded here";
        u8* source = FindObject(nullptr, &id);
        if (!source) return nullptr;
        why = "no entity";
        if (!IsA(TypeOf(source), TEntityResource)) return nullptr;
        why = "nothing to draw";
        const i32 n = At<i32>(source, 0x48);
        u8** list = At<u8**>(source, 0x50);
        if (n <= 0 || n > 1000 || !list) return nullptr;
        std::vector<u8*> keep;
        // A ladder is a chain of 147 joints which at rest lies there at its full length. Its own animation folds it for the backpack.
        const bool cargo = std::any_of(list, list + n, [](u8* c) { return c && TypeName(c) == "DSRealizedBaggageComponentResource"; });
        bool model = false;
        for (i32 i = 0; i < n; ++i) {
            if (!list[i]) continue;
            const void* t = TypeOf(list[i]);
            model |= t == TModel.at;
            if (t == TModel.at || t == TParts.at || t == TVariation.at || t == TStencil.at || t == TAnimation.at || t == TEffects.at ||
                (cargo && TypeName(list[i]) == "DSSimpleAnimationComponentResource")) keep.push_back(list[i]);
        }
        if (!model) return nullptr;
        Copy& c = copies_[id];
        if (c.resource && c.components == keep) return c.resource;
        // Its methods come from a description of the plain kind: weapons have a kind of their own, with more to it than we fill in.
        why = "no plain description loaded";
        u8* plain = TypeOf(source) == TEntityResource.at ? source : FindObject(nullptr, &Backpack());
        if (!plain || TypeOf(plain) != TEntityResource.at) return nullptr;
        // Anew also when the original was unloaded and came back elsewhere. Never freed: the engine may still name the old one.
        why = "no memory";
        u8* r = bodies::Describe(plain, NewId(0x47434F50), keep);
        if (!r) return nullptr;
        c = {std::move(keep), r};
        ++counters["copies"];
        return r;
    }
    // The body's own mount of that name, or else the same place seen from the joint: all humans have the same joints.
    static bool Mount(u8* parent, const Piece& p, Link& l) {
        i32 joint;
        Mat out;
        l = ToLink(p.mount, p.place);
        if (Resolve(parent, l, joint, out)) return true;
        if (p.parent || p.joint == kNoJoint) return false;
        const Guid name = JointName(parent, p.joint);
        if (!name) return false;
        l = ToLink(name, p.from_joint);
        return true;
    }
    static bool Attach(u8* parent, u8* e, const Piece& p, bool anew) {
        Link l;
        if (!Mount(parent, p, l)) return false;
        u8* mover = At<u8*>(e, 0xC0);
        if (anew || !mover || !Hangs(mover)) {
            AttachTo(e, parent, &l.name, 1);
            mover = At<u8*>(e, 0xC0);
            if (!mover || !Hangs(mover)) return false;
        }
        OnTheirs(parent, l, p);
        SetLink(mover, &l);
        OnHead(parent, e, p);
        return true;
    }
    // The game hangs some headpieces on the root and copies the joints of the spine, neck and head into them in every update. A copy has
    // nobody to do that and would stay where a head is when one stands upright: it hangs on the head instead, as in the rest pose.
    // False: a skeleton without a rest pose of its own (the knitted hat) has one only once the model was updated.
    static bool OnHead(u8* parent, u8* e, const Piece& p) {
        if (p.parent || p.joint != 0) return true;
        const Guid head = JointName(parent, pose::kHead);
        u8* model = head ? ModelOf(e) : nullptr;
        u8* skeleton = model ? SkeletonOf(model) : nullptr;
        const i32 joint = skeleton ? JointOf(e, head) : -1;
        if (joint < 1) return true;
        Mat rest;
        if (At<i32>(skeleton, 0x20) == joint + 1) {               // the head is the last joint of a chain
            if (!Resting(e, joint, rest)) return true;
        } else {
            if (HatTop(p.resource) == 0) return true;
            rest = JointPlace(e, joint);
            if (rest.t[2] < 1) return false;
        }
        Link l = ToLink(head, ToRigid(Inverse(rest)));
        OnTheirs(parent, l, p);
        SetLink(At<u8*>(e, 0xC0), &l);
        return true;
    }
    // Caps, masks and glasses are made for Sam's head. On some of the others they have to sit a little elsewhere.
    static void OnTheirs(u8* body, Link& l, const Piece& p) {
        if (p.parent || !HeadUse(p.resource)) return;
        const auto& all = players::Bodies();
        const auto it = std::find_if(all.begin(), all.end(), [&](const Drawn& d) { return d.entity == body; });
        const bodies::Kind* k = it == all.end() ? nullptr : bodies::FindKind(it->model);
        u8* model = k && (k->head.x || k->head.y || k->head.z) ? ModelOf(body) : nullptr;
        u8* skeleton = model ? SkeletonOf(model) : nullptr;
        i32 joint = -1;
        Mat at;
        if (!skeleton || At<i32>(skeleton, 0x20) < pose::kJoints || !Resolve(body, l, joint, at) || joint != pose::kHead) return;
        const pose::Vec way = pose::FromHead(At<const pose::Joint*>(skeleton, 0x28), {k->head.x, k->head.y, k->head.z + HatLift(p.resource)});
        at.t[0] += way.x; at.t[1] += way.y; at.t[2] += way.z;
        l = ToLink(JointName(body, joint), ToRigid(at));
    }
    // By number: both games have the same build, so the same piece has the same list.
    static void ShowParts(u8* e, const Piece& p) {
        const Parts parts = PartsOf(e);
        if (parts.count != p.part_count) return;
        for (i32 i = 0; i < parts.count; ++i) {
            u8* c = parts.controllers + static_cast<std::size_t>(i) * kController;
            const u8 on = p.parts[static_cast<std::size_t>(i) / 8] >> i % 8 & 1;
            if ((At<u8>(c, kOwnFlag) != 0) != (on != 0)) ShowPart(c, on);
        }
    }
    // By name: bodies differ. False: the look is not loaded yet.
    static bool ShowBody(u8* e, BodyParts b) {
        const Parts parts = PartsOf(e);
        u32 has = 0;
        for (i32 i = 0; i < parts.count; ++i)
            for (unsigned k = 0; k < std::size(kBodyParts); ++k)
                if (parts.names[i] == kBodyParts[k]) has |= 1u << k;
        // Tomorrow has one hood, up or down. Whatever Sam has on his head, hers is one of the two.
        if ((has & kHoodUp) && (has & kHoodDown) && !(has & kSamsHood) && (b.known & kHoodDown))
            b.shown = (b.shown & ~(kHoodUp | kHoodDown)) | (b.shown & kAnyHoodUp ? kHoodUp : kHoodDown);
        bool done = true;
        if ((has & kExoskeletonParts) && b.look < SkeletonLooks().size()) {
            const Guid& look = SkeletonLooks()[b.look];
            bool there = false;
            for (const auto& [c, id] : Variations(e)) {
                if (id == look) there = true;
                else if (std::find(SkeletonLooks().begin(), SkeletonLooks().end(), id) != SkeletonLooks().end()) RemoveComponent(e, c, 1);
            }
            done = there || Vary(e, look);
        }
        const Parts now = PartsOf(e);                    // a look may switch parts itself, so these come last
        for (i32 i = 0; i < now.count; ++i)
            for (unsigned k = 0; k < std::size(kBodyParts); ++k) {
                if (now.names[i] != kBodyParts[k] || !(b.known >> k & 1)) continue;
                u8* c = now.controllers + static_cast<std::size_t>(i) * kController;
                const u8 on = b.shown >> k & 1;
                if ((At<u8>(c, kOwnFlag) != 0) != (on != 0)) ShowPart(c, on);
            }
        return done;
    }

    // ------------------------------------------------------------ looking at it
    // How far a piece stands from where its link says it is.
    static void Error(Json& j, u8* e, u8* parent, const Link& l) {
        i32 joint;
        Mat m;
        if (!Resolve(parent, l, joint, m)) { j.Bool("mount_found", false); return; }
        const Rigid is = ToRigid(Between(At<Transform>(parent, 0xE8), At<Transform>(e, 0xE8)));
        const Rigid should = ToRigid(JointPlace(parent, joint) * m);
        j.Int("joint", joint).Num("off_mm", Way(is, should) * 1000.0, 1).Num("off_deg", Turn(is, should) * 57.29578, 1);
    }
    static std::string Triple(const pose::Vec& v) { return Fmt("[%.3f,%.3f,%.3f]", v.x, v.y, v.z); }
    std::string ListOwn() {
        u8* sam = g_world.entity;
        const auto tree = Tree(sam);
        std::string s;
        for (std::size_t i = 0; i < tree.size(); ++i) {
            u8* e = tree[i].e;
            u8* resource = ResourceOf(e);
            u8* mover = At<u8*>(e, 0xC0);
            Json j;
            j.Int("n", static_cast<i64>(i)).Int("on", tree[i].parent);
            unsigned field = 0;
            for (unsigned f = 1; f < kFields; ++f) if (slots_[f].entity == IdOf(e)) field = f;
            j.Int("field", field).Str("flags", Fmt("%llx", At<u64>(e, 0x98)));
            if (resource) {
                const Kind kind = KindOf(e, resource);
                j.Str("name", kind == Kind::none ? "unknown" : NameOf(IdOf(resource), kind == Kind::cargo ? kFirstCargo : 1));
                j.Str("resource", Str(IdOf(resource))).Str("type", TypeName(resource));
            }
            if (mover) j.Str("mover", TypeName(mover));
            Piece p;
            u8* parent = tree[i].parent < 0 ? sam : tree[static_cast<std::size_t>(tree[i].parent)].e;
            const char* why = Usable(e) ? Read(e, parent, tree[i].parent < 0, p) : "not in the world";
            if (why) j.Str("why", why);
            else {
                j.Str("mount", Str(p.mount)).Raw("place", Triple(p.place.pos)).Int("parts", p.part_count);
                if (p.net) j.Str("net", Fmt("%llx", p.net));
                if (!p.variations.empty()) j.Raw("looks", JsonList(p.variations, [](const Guid& g) { return Quote(Str(g)); }));
                Error(j, e, parent, ToLink(p.mount, p.place));
            }
            s += (s.empty() ? "" : ",") + j.Object();
        }
        return Ok(Json().Str("sam_flags", Fmt("%llx", At<u64>(sam, 0x98))).Raw("body", Body(mine_.body)).Raw("pieces", "[" + s + "]").Fields());
    }
    static std::string Body(const BodyParts& b) {
        return Json().Str("known", Fmt("%05x", b.known)).Str("shown", Fmt("%05x", b.shown)).Int("look", b.look == 0xFF ? -1 : b.look).Object();
    }
    std::string ListBodies() {
        std::string s;
        for (const auto& [id, b] : dressed_) {
            const auto it = others_.find(id);
            const Outfit* o = id == players::kEcho ? &mine_ : it != others_.end() ? &it->second : nullptr;
            std::string pieces;
            for (unsigned f = 1; o && f < kFields; ++f) {
                const Hung& h = b.hung[f];
                if (!o->piece[f] && !h.entity) continue;
                Json j;
                const Piece& as = o->piece[f] ? *o->piece[f] : h.as;
                j.Int("field", f).Str("name", NameOf(as.resource, f)).Int("on", as.parent);
                if (as.net) j.Str("net", Fmt("%llx", as.net));
                if (!h.Alive()) j.Str("state", h.fails ? "missing" : "waiting").Str("why", h.why).Int("tries", h.fails);
                else {
                    j.Str("state", "hung").Str("flags", Fmt("%llx", At<u64>(h.entity, 0x98))).Int("parts", PartsOf(h.entity).count);
                    u8 *mover = At<u8*>(h.entity, 0xC0), *parent = At<u8*>(h.entity, 0x80);
                    if (mover && parent) Error(j, h.entity, parent, At<Link>(mover, 0xD0));
                }
                pieces += (pieces.empty() ? "" : ",") + j.Object();
            }
            const std::string load = JsonList(b.load, [](const auto& x) {
                const Hung& h = x.second.hung;
                Json j;
                j.Str("net", Fmt("%llx", x.first)).Str("state", h.Alive() ? "hung" : h.fails ? "missing" : "waiting").Str("why", h.why);
                u8* parent = h.Alive() ? At<u8*>(h.entity, 0x80) : nullptr;
                if (parent) j.Raw("from_parent", Triple(ToRigid(Between(At<Transform>(parent, 0xE8), At<Transform>(h.entity, 0xE8))).pos));
                return j.Object();
            });
            s += (s.empty() ? "" : ",") + Json().Int("player", id).Num("top", b.top, 2).Raw("from_table", load).Str("skeleton", b.skeleton.Alive() ? Fmt("hung, flags %llx at %p", At<u64>(b.skeleton.entity, 0x98), static_cast<void*>(b.skeleton.entity)) : b.skeleton.why).Int("serial", b.serial).Raw("body", Body(o ? o->body : BodyParts{})).Raw("pieces", "[" + pieces + "]").Object();
        }
        return Ok(Json().Str("only", only_).Int("copies", static_cast<i64>(copies_.size())).Raw("bodies", "[" + s + "]").Fields());
    }
    // Every light there is on what is told of the own gear, lit or not: field and component.
    std::vector<std::pair<unsigned, u8*>> OwnLights() const {
        std::vector<std::pair<unsigned, u8*>> all;
        const auto add = [&](u8* e, unsigned f) { for (u8* c : Components(e)) if (c && TypeOf(c) == TLights.at) all.push_back({f, c}); };
        for (unsigned f = 1; f < kFields; ++f) if (slots_[f].entity) if (u8* e = FindEntity(nullptr, &slots_[f].entity); Usable(e)) add(e, f);
        return all;
    }
    static std::string Light(const u8* c, unsigned field) {
        const u8* r = At<u8*>(c, 0x30);
        return Json().Int("field", field).Str("light", r ? Str(IdOf(r)) : "").Bool("on", At<u8>(c, kLightOn) != 0).Bool("tinted", At<u8>(c, kLightTinted) != 0)
            .Raw("colour", Fmt("[%.2f,%.2f,%.2f,%.2f]", At<float>(c, kLightColour), At<float>(c, kLightColour + 4), At<float>(c, kLightColour + 8), At<float>(c, kLightColour + 12))).Object();
    }
    // What glows on the own Sam (player -1) and on the bodies, as it is in the engine; field -1: the exoskeleton that hangs on another character.
    std::string ListGlow() {
        std::string all;
        const auto add = [&](int who, int field, u8* e) {
            if (!Usable(e)) return;
            std::vector<lights::Glow> glow;
            GlowOf(e, 0, glow);
            for (const lights::Glow& g : glow)
                all += (all.empty() ? "" : ",") + Json().Int("player", who).Int("field", field).Str("part", Fmt("%08x", g.part)).Raw("v", Fmt("[%d,%d,%d,%d,%d]", g.v[0], g.v[1], g.v[2], g.v[3], g.v[4])).Object();
        };
        add(-1, 0, g_world.entity);
        for (unsigned f = 1; f < kFields; ++f) if (slots_[f].entity) add(-1, static_cast<int>(f), FindEntity(nullptr, &slots_[f].entity));
        for (const Drawn& d : players::Bodies()) {
            add(d.id, 0, d.entity);
            const auto it = dressed_.find(d.id);
            if (it == dressed_.end()) continue;
            for (unsigned f = 1; f < kFields; ++f) if (it->second.hung[f].Alive()) add(d.id, static_cast<int>(f), it->second.hung[f].entity);
            if (it->second.skeleton.Alive()) add(d.id, -1, it->second.skeleton.entity);
        }
        return Ok(Json().Raw("parts", "[" + all + "]").Fields());
    }
    std::string ListLights() {
        const std::string bodies = JsonList(dressed_, [&](const auto& x) {
            const Dressed& b = x.second;
            std::string all;
            for (const Dressed::Lit& l : b.lights) {
                unsigned field = 0;
                for (unsigned f = 1; f < kFields; ++f) if (b.hung[f].Alive() && b.hung[f].id == l.on) field = f;
                all += (all.empty() ? "" : ",") + (l.component ? Light(l.component, field) : Json().Int("field", field).Str("light", Str(l.resource)).Str("why", "not made").Object());
            }
            return Json().Int("player", x.first).Raw("lights", "[" + all + "]").Object();
        });
        return Ok(Json().Raw("own", JsonList(OwnLights(), [](const auto& l) { return Light(l.second, l.first); })).Raw("bodies", bodies).Fields());
    }
    std::string ListComponents(int player, int field) {
        const auto it = dressed_.find(static_cast<PlayerId>(player));
        if (it == dressed_.end() || field < 0 || field >= static_cast<int>(kFields)) return Fail("no such player or field");
        u8* e = nullptr;                                 // field 0: the body itself
        if (!field) { for (const Drawn& d : players::Bodies()) if (d.id == it->first) e = d.entity; }
        else if (const Hung& h = it->second.hung[static_cast<std::size_t>(field)]; h.Alive()) e = h.entity;
        if (!e) return Fail("nothing hangs there");
        return Ok(Json().Raw("components", JsonList(Components(e), [](u8* c) { return Quote(c ? TypeName(c) : "?"); })).Fields());
    }

    bool on_ = true, shines_ = false;
    std::map<PlayerId, Outfit> others_;
    std::map<PlayerId, std::vector<lights::Light>> lights_;
    std::vector<lights::Light> own_lights_;     // as published
    struct Glowing { std::vector<lights::Glow> parts; u32 rev = 0; };
    std::map<PlayerId, Glowing> glow_;
    Glowing own_glow_;                          // as published
    u32 glow_revs_ = 0;
    u64 glow_ms_ = 0;
    u64 lights_ms_ = 0;
    std::array<Bytes, kAllFields> own_; // as published
    Outfit mine_;                       // the same, for the test body
    std::array<Slot, kFields> slots_;
    std::map<PlayerId, Dressed> dressed_;
    struct Given { Guid body, id; u8* resource = nullptr; u8* taken = nullptr; players::MountTable table; };
    std::map<PlayerId, Given> given_;   // the mounts that a body has from us. They stay when the world changes, as the body does
    players::FaultMoments moments_;
    std::map<Guid, Copy> copies_;
    std::set<Guid> unfit_;              // faulted while being made
    inline static players::Brought brought_;
    std::string only_;                  // tests: nothing but this
    int made_ = 0;
    bool table_ = false;                // the cargo table can be asked
    u32 world_ = 0;
    u64 sign_ = 0, next_scan_ = 0, calm_since_ = 0;
} g_gear;
}  // namespace

float players::Top(PlayerId id) { return g_gear.TopOf(id); }
unsigned players::PieceOf(const Guid& own) { return g_gear.PieceOf(own); }
u8* players::Worn(PlayerId id, unsigned piece) { return g_gear.Worn(id, piece); }
bool players::Covered(const Guid& resource, u8 covers, u8 chosen) { return (HeadUse(resource) & covers) || (Gear::HostsOwn(resource) && !(HeadUse(resource) & chosen)); }
Bytes players::DescribePiece(u8* e) { return Gear::Describe(e); }
u8* players::StandPiece(const u8* told, std::size_t n, const bodies::Transform& at, Guid& id, const char*& why) { return g_gear.StandAlone(Bytes(told, told + n), at, id, why); }
void players::LikeSam(u8* body) { Gear::LikeSam(body, g_world.entity); OwnSuit(body); }
void players::LikeMenuSam(u8* body, u8* sam) { Gear::LikeSam(body, sam); MenuSuit(body, sam); }
} // namespace st2
