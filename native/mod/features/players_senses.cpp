// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// What a friend's body does to the world and the world to it. Research: docs/re/senses.md.
//
// Steps: when a foot touches the ground is read from the pose that arrives anyway, the same for every character, and nothing is sent. The
// game's own player of impacts then makes print, dust, splash and sound of the shoe and what lies under it.
// Dirt: the game knows how much of the local Sam each kind covers. That is told, and painted on his body in the other games.
// Faces: every character's head has the game's own rig. It blinks and looks about when it is told to, and the mouth goes with the voice.
// Plants: bent by the same component as Sam has.
// Hits, splashes, breath: on Sam they are components that come and go. The others are told which, and it is made on his body there.
#include <map>

#include "../feature.hpp"
#include "players.hpp"
#include "players_bodies.hpp"
#include "players_pose.hpp"
#include "players_senses_rules.hpp"
#include "vehicle_lock.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using namespace senses;
using shared_world::Dist;

bind::Fn<u8*(u8* system, void* desc)> ImpactPlay{"senses", "Impact_Play"};
bind::Fn<void(u8* impact, void* desc)> ImpactUpdate{"senses", "Impact_Update"};
bind::Fn<void(u8* impact, u8 zero)> ImpactEnd{"senses", "Impact_End"};
bind::Fn<void(const float* pos, const float* normal, const float* dir, u8* ground, i32 part, void* desc)> ImpactPlace{"senses", "Impact_Place"};
bind::Fn<void(void* unused, const double* pos, u8** material, u8* npc, u8* instead)> ImpactGround{"senses", "Impact_Ground"};
bind::Var<u8*> ImpactSystem{"senses", "ImpactSystemPtr"};
bind::Fn<void(char** text, const char* from, i32 length)> MakeString{"senses", "String_Make"};
bind::Var<char> EmptyString{"senses", "EmptyString"};
bind::Fn<bool(u64* out, const void* const* value_and_type)> Box{"senses", "Value_Box"};
bind::Var<u8> TInt{"senses", "Type_int"};
bind::Fn<bool(const double* from, const double* to, u32 layer, u8* without, u8 and_its_children, u8, u64, double* hit, float* normal, void** solid, u8** entity,
              u8** material, i32* part, u32* more)>
    IntersectLine{"senses", "Script_IntersectLine"};
bind::Fn<u8*(void* unused, const Guid* id)> FindObject{"senses", "FindObjectByUUID"};
bind::Fn<u8*(void* container, const void* type)> FindComponent{"senses", "EntityFindComponent"};
bind::Fn<u8*(u8* e, u8* resource, u8 replace)> CreateComponent{"senses", "Entity_CreateComponent"};
bind::Var<u8> TMeshPaint{"senses", "RTTI_DynamicMeshPaintComponent"};
bind::Fn<bool(u8* paint)> PaintReady{"senses", "MeshPaint_Ready"};
bind::Fn<void(u8* paint, const void* brush)> PaintAll{"senses", "MeshPaint_Fill"};
bind::Fn<float(u8 kind)> DirtRate{"senses", "Player_DirtRate"};

bind::Var<u8> TEffect{"senses", "RTTI_EffectComponent"}, TEffectResource{"senses", "RTTI_EffectComponentResource"};
bind::Fn<void(u8* effect)> EndEffect{"senses", "Effect_End"};
bind::Fn<void(u8* effect, const float* matrix, u8 late)> PlaceEffect{"senses", "Effect_Place"};

bind::Fn<void(u8* rep, u8* face, float dt)> FaceBlink{"senses", "Face_Blink"};
bind::Var<SRWLOCK> TreeLock{"senses", "g_EntityTreeLock"};
bind::Var<u8> TFace{"senses", "RTTI_FacialRigModelComponent"};

constexpr u32 kPlayerLayer = 8;
constexpr Guid kShoes{0xc6492cd97a5b2dadull, 0xb85193454c7abfbfull};        // DSPlayerFootstepImpactComponentResource: a material for each way to step
constexpr Guid kSkin{0xd24cc2670728f9d0ull, 0x3dc658e1f86d46b2ull};         // Sam's own DynamicMeshPaintComponentResource
constexpr Guid kPlants{0x49431c5cc06feff5ull, 0xd453348448b822a7ull};      // Sam's VegetationCollisionComponentResource: what grows here gives way to him
constexpr double kHeard = 40;           // metres: how far a step is worth its ray
constexpr double kSeen = 80;            // metres: blood and sparks
constexpr float kWide = 0.5f;           // of the jaw's way, for the loudest syllable
constexpr int kDirty = 11;              // the game's kinds: water, sand, soot, mud, bruise, blood, tar, snow, hand marks, fire, burnt

#pragma pack(push, 1)
struct EffectWire {
    Guid what;                          // the resource
    double ms = 0;                      // session time
    u32 n = 0;                          // the sender's number for it
    u8 on = 1;
    float at[12]{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};       // where on the body, seen from its root: three axes and the place
    bool fine() const { return std::isfinite(ms) && std::ranges::all_of(at, [](float f) { return std::abs(f) < 100; }); }
};
#pragma pack(pop)

struct Param { char* name; u64 value; };
// What the game's player of impacts reads. Its own defaults.
struct Impact {
    u8* shoe = nullptr;
    u8* ground = nullptr;
    u64 zero10 = 0;
    u32 lasting = 0, zero1c = 0;
    float turn[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float place[8]{};
    float hit[4]{};                     // [1] speed of a landing, [2] a slide's
    u64 zero90 = 0, zero98 = 0;
    u32 all = 0xFFFFFFFF;
    u8 a4 = 0xFF, print = 0, depth = 0xFF, a7 = 0xFF;    // print: which sole; 0x40 the left one
    u8 no_print = 0, a9 = 1, aa = 0, ab = 0;
    u32 zeroac = 0;
    u64 zerob0 = 0, zerob8 = 0;
    i32 params = 0, room = 0;
    Param* param = nullptr;
    u8 d0[16]{};
};
static_assert(offsetof(Impact, place) == 0x60 && offsetof(Impact, hit) == 0x80 && offsetof(Impact, all) == 0xA0 && offsetof(Impact, no_print) == 0xA8 &&
              offsetof(Impact, params) == 0xC0 && offsetof(Impact, param) == 0xC8);

// Three textures of four kinds each. op: 0 adds, 1 subtracts, 2 multiplies (EPAINT_Operation).
struct Brush { float layer[3][4]{}; u32 op = 0; float zero = 0; u64 pad = 0; };

bool JointAt(const u8* entity, int joint, double* at, float* axes) {
    const u8* model = At<const u8*>(entity, 0xC8);
    if (!model) return false;
    const u8* p = model + 0xD0 + (At<u32>(model, 0x230) & 1) * 0xB0;
    const float* m = At<const float*>(p, 0x40);
    if (!m || At<const u8*>(p, 0x48) - At<const u8*>(p, 0x40) < (joint + 1) * 0x30) return false;
    pose::OnJoint(m + joint * 12, &At<double>(entity, 0xE8), &At<float>(entity, 0x100), at, axes);
    return true;
}

bool IsA(u8* object, const void* base) {
    void* type = reinterpret_cast<void* (*)(u8*)>(At<void**>(object, 0)[0])(object);
    for (int i = 0; type && i < 32; ++i) {
        if (type == base) return true;
        if (At<u8>(type, 4) != 4 || !At<u8>(type, 6)) return false;
        type = *At<void**>(type, 0x58);
    }
    return false;
}

// ---- faces. The channels of a face are written by its animation and then made into joints, in jobs of the game: what is to be added goes between.
struct Mouth { std::atomic<u8*> face{nullptr}; std::atomic<float> open{0}; };
std::array<Mouth, 16> g_mouths;
constexpr int kJaw = 142;               // CTRL_C_jaw.ty of the 173 channels that every face has
decltype(FaceBlink)::Ptr o_blink = nullptr;
void OnBlink(u8* rep, u8* face, float dt) {
    o_blink(rep, face, dt);
    for (const Mouth& m : g_mouths) {
        if (m.face != face) continue;
        u8* state = At<u8*>(rep, 0x30);
        float *channels = At<float*>(state, 0x118), *end = At<float*>(state, 0x120);
        const float open = m.open;
        if (channels && end - channels > kJaw && open > 0) channels[kJaw] = open;
        return;
    }
}

class Senses : public Feature {
public:
    Senses() : Feature("senses", 14) {}

    void Setup() override { faces_ = hook::Install(FaceBlink, &OnBlink, &o_blink); }

    void Types() override {
        TypeInfo t;
        t.fields = 1;
        session::Define(kDirt, "dirt", t);
        session::OnEvent(kEvEffect, false, [this](PlayerId from, Reader& r) {
            const EffectWire w = r.Pod<EffectWire>();
            if (!r.done() || !w.fine() || std::count_if(due_.begin(), due_.end(), [&](const auto& x) { return x.first == from; }) >= 32) { ++counters["refused"]; return; }
            due_.push_back({from, w});
        });
    }
    void SessionStart() override {
        told_.fill(0);
        told_once_ = false;
        wants_.clear();
        due_.clear();
        for (const auto& u : session::All(kDirt)) Hear(u);
    }
    void Stopped() override {
        others_.clear();
        for (Mouth& m : g_mouths) m.face = nullptr;
    }

    void Before(float dt) override {
        for (const auto& u : session::Updates(kDirt)) Hear(u);
        if (!g_world.in || serial_ != g_world.serial) { others_.clear(); serial_ = g_world.serial; }   // their impacts went with the world
        if (!g_world.in) return;
        const auto& bodies = players::Bodies();
        for (auto& [id, o] : others_) if (std::none_of(bodies.begin(), bodies.end(), [&](const players::Drawn& d) { return d.id == id; })) Leave(o);
        std::erase_if(others_, [](const auto& o) { return o.second.serial == 0; });
        for (const players::Drawn& d : bodies) {
            Other& o = others_[d.id];
            if (o.serial != d.serial) {
                Leave(o);
                o.serial = d.serial;
                u8* plants = FindObject(nullptr, &kPlants);
                if (plants && CreateComponent(d.entity, plants, 0)) ++counters["bends_plants"];
            }
            Feet(o, d, dt);
            Dirt(o, d);
            Face(o, d);
        }
        Mouths(dt);
        Effects();
        state = FeatureState::ok;
    }
    void After(float) override {
        TellDirt();
        TellEffects();
    }

    // senses state | off|on | dirt <kind> <0..255>|off | effects | effect <resource, two numbers of 16 hex digits>
    std::string Command(const std::vector<std::string>& a) override {
        const std::string what = a.empty() ? "" : a[0];
        if (what == "off" || what == "on") { off_ = what == "off"; return Ok(); }
        if (what == "dirt" && a.size() == 2 && a[1] == "off") { forced_.fill(-1); return Ok(); }
        if (what == "dirt" && a.size() == 3) {
            const int kind = std::atoi(a[1].c_str());
            if (kind < 0 || kind >= kDirty) return Fail("kinds 0 to 10");
            forced_[static_cast<std::size_t>(kind)] = std::clamp(std::atoi(a[2].c_str()), 0, 255);
            return Ok();
        }
        if (what == "state") {
            std::string s = "\"own_dirt\":" + List(told_) + ",\"others\":[";
            const char* comma = "";
            for (const auto& [id, o] : others_) {
                s += Fmt("%s{\"player\":%d,\"speed\":%.2f,\"sliding\":%s,\"mouth\":%s,\"face\":\"%p\",\"paint\":%s,\"dirt\":%s,\"steps\":[", comma, id, o.walk.speed(), o.slide ? "true" : "false",
                         o.speaks > 0 ? "true" : "false", static_cast<void*>(o.face), o.paint ? "true" : "false", List(o.dirt).c_str());
                comma = ",";
                const char* c = "";
                for (const Told& t : o.last) { s += Fmt("%s[%llu,%d,%d,%d,%d,%.2f]", c, static_cast<unsigned long long>(t.ms), t.what, t.side, t.gait, t.ground, t.z); c = ","; }
                s += "]}";
            }
            return Ok(s + "]");
        }
        if (what == "mouth" && a.size() == 2) {             // every friend's mouth held open so far, for a look at it
            open_ = std::clamp(static_cast<float>(std::atof(a[1].c_str())), 0.0f, 1.0f);
            return Ok();
        }
        if (what == "effects") {
            std::string s;
            for (const Seen& e : seen_) s += Fmt("%s{\"n\":%u,\"what\":\"%s\",\"now\":%s,\"seconds\":%.2f}", s.empty() ? "" : ",", e.n, Str(e.what).c_str(), e.gone ? "false" : "true",
                                                 static_cast<double>((e.gone ? e.gone : NowMs()) - e.since) / 1000);
            return Ok("\"effects\":[" + s + "]");
        }
        if (what == "effect" && a.size() == 3) {
            EffectWire w;
            w.what = {std::strtoull(a[1].c_str(), nullptr, 16), std::strtoull(a[2].c_str(), nullptr, 16)};
            w.ms = session::Ms();
            w.at[11] = 1.2f;                                // as high as the chest
            if (!FindObject(nullptr, &w.what)) return Fail("not loaded");
            for (const players::Drawn& d : players::Bodies()) due_.push_back({d.id, w});
            return Ok();
        }
        return Fail("state, on|off, dirt <kind> <0..255>, dirt off, effects, effect <a> <b>, mouth <0..1>");
    }

private:
    using Levels = std::array<u8, kDirty>;
    struct Told { u64 ms; int what, side, gait, ground; double z; };
    struct Other {
        u32 serial = 0;
        Walk walk;
        u8* slide = nullptr;            // the impact that lasts as long as he slides
        double slide_ray = 0;
        u8* paint = nullptr;            // goes with the body
        bool no_paint = false;
        u8* face = nullptr;
        u64 face_asked = 0;
        double speaks = 0;              // seconds
        Levels dirt{};                  // as painted
        std::vector<Told> last;
        struct Shown { u32 n; u8* effect; void* resource; };
        std::vector<Shown> shown;       // those that may have to be ended
    };
    struct Seen { u32 n; u8* effect; Guid what; u64 since, gone; bool told; };
    struct Under { double at[3]; float normal[4]{0, 0, 1, 0}; u8 *entity = nullptr, *material = nullptr; i32 part = -1; };

    static std::string List(const Levels& l) {
        std::string s = "[";
        for (std::size_t i = 0; i < l.size(); ++i) s += Fmt(i ? ",%d" : "%d", l[i]);
        return s + "]";
    }
    void Leave(Other& o) {
        EndSlide(o);
        for (Mouth& m : g_mouths) if (o.face && m.face == o.face) m.face = nullptr;
        o = {};
    }
    void EndSlide(Other& o) {
        if (!o.slide) return;
        ImpactEnd(o.slide, 0);
        At<u8>(o.slide, 0x241) = 1;
        o.slide = nullptr;
    }

    // ---- steps
    void Feet(Other& o, const players::Drawn& d, float dt) {
        double ankle[2][3], knee[3], hip[3];
        float axes[9];
        if (off_ || !d.foot || Dist(d.pos, g_world.pos) > kHeard || !JointAt(d.entity, 65, ankle[0], axes) || !JointAt(d.entity, 70, ankle[1], axes) ||
            !JointAt(d.entity, 63, hip, axes) || !JointAt(d.entity, 64, knee, axes)) {
            EndSlide(o);
            o.walk.Reset();
            return;
        }
        Stance s;
        std::copy(d.pos, d.pos + 3, s.body.begin());
        for (std::size_t i = 0; i < 2; ++i) std::copy(ankle[i], ankle[i] + 3, s.ankle[i].begin());
        const double leg = Dist(hip, knee) + Dist(knee, ankle[0]);
        s.bent = leg > 0.1 ? static_cast<float>((hip[2] - std::min(ankle[0][2], ankle[1][2])) / leg) : 1;
        for (const Step& step : o.walk.See(dt, s)) {
            Under u;
            const double* at = ankle[step.side];
            if (!Below(at, d.entity, u, step.what == What::up ? 0.7 : 0.35)) {         // one that lifts is on its way up already
                if (step.what == What::down) o.walk.Missed(step.side);
                ++counters[step.what == What::down ? "steps_over_nothing" : "lifts_over_nothing"];
                continue;
            }
            u8* shoe = Shoe(step);
            const int ground = u.material ? At<u16>(u.material, 0x20) : -1;
            o.last.push_back({NowMs(), static_cast<int>(step.what), step.side, static_cast<int>(step.gait), ground, u.at[2]});
            if (o.last.size() > 24) o.last.erase(o.last.begin());
            if (!shoe || !u.material) { ++counters["no_material"]; continue; }
            Impact i;
            Fill(i, d, step.side, shoe, u);
            i.hit[1] = step.fall;
            Param params[2];
            Name(i, params, ground, step.side);
            if (u8* made = ImpactPlay(*ImpactSystem, &i)) {
                At<u16>(made, 2) = 0x0101;
                At<u8>(made, 0x241) = 1;
                ++counters[step.what == What::down ? "steps" : "lifts"];
                if (step.gait == Gait::land) ++counters["landings"];
            } else {
                ++counters["nothing_for_that_ground"];     // a foot that lifts does something on few grounds
            }
        }
        Slide(o, d, ankle[0][2] < ankle[1][2] ? 0 : 1, ankle);
    }
    void Slide(Other& o, const players::Drawn& d, int side, const double (*ankle)[3]) {
        Under u;
        if (!o.walk.Sliding() || !Below(ankle[side], d.entity, u, 0.35) || !u.material) { EndSlide(o); return; }
        Impact i;
        u8* shoes = Shoes();
        Fill(i, d, side, shoes ? At<u8*>(shoes, 0x28) : nullptr, u);
        i.lasting = 2;
        i.hit[2] = 1000;
        if (!i.shoe) return;
        if (o.slide) { ImpactUpdate(o.slide, &i); return; }
        Param params[1];
        static char* type = Text("SlideType");
        params[0] = {type, Number(2)};
        i.params = i.room = 1;
        i.param = params;
        o.slide = ImpactPlay(*ImpactSystem, &i);
        counters["slides"] += o.slide != nullptr;
    }
    // What the foot stands on, or stood on: from above the ankle to so many metres below it.
    bool Below(const double* ankle, u8* body, Under& u, double deep) {
        const double from[3]{ankle[0], ankle[1], ankle[2] + 0.4}, to[3]{ankle[0], ankle[1], ankle[2] - deep};
        void* solid = nullptr;
        u32 more = 0;
        ++counters["rays"];
        if (!IntersectLine(from, to, kPlayerLayer, body, 1, 0, 0, u.at, u.normal, &solid, &u.entity, &u.material, &u.part, &more)) return false;
        ImpactGround(nullptr, u.at, &u.material, nullptr, nullptr);
        return true;
    }
    static void Fill(Impact& i, const players::Drawn& d, int side, u8* shoe, const Under& u) {
        i.shoe = shoe;
        i.ground = u.material;
        i.print = side ? 0x40 : 0;
        i.depth = 0xC8;
        double heel[3], toe[3];
        float axes[9], dir[4]{0, 1, 0, 0};
        const int ankle = side ? 70 : 65;
        if (JointAt(d.entity, ankle, heel, axes) && JointAt(d.entity, ankle + 1, toe, axes)) {
            const double x = toe[0] - heel[0], y = toe[1] - heel[1], n = std::hypot(x, y);
            if (n > 0.02) { dir[0] = static_cast<float>(x / n); dir[1] = static_cast<float>(y / n); }
        }
        const float pos[4]{static_cast<float>(u.at[0]), static_cast<float>(u.at[1]), static_cast<float>(u.at[2]), 1};
        ImpactPlace(pos, u.normal, dir, nullptr, -1, &i);
    }
    static u8* Shoes() { return FindObject(nullptr, &kShoes); }
    static u8* Shoe(const Step& s) {
        u8* shoes = Shoes();
        if (!shoes) return nullptr;
        std::size_t at = 0x28;
        switch (s.gait) {
            case Gait::silent: return At<u8*>(shoes, s.what == What::up ? 0x168 : 0x170);
            case Gait::crouch: at = 0x58; break;
            case Gait::slow: at = 0x38; break;
            case Gait::walk: at = 0x28; break;
            case Gait::sprint: at = 0x48; break;
            case Gait::jump: return At<u8*>(shoes, 0x68);
            case Gait::land: return At<u8*>(shoes, 0x70);
        }
        return At<u8*>(shoes, at + (s.what == What::up ? 8 : 0));
    }
    // The sound goes by these.
    static char* Text(const char* s) {
        char* t = EmptyString.at ? reinterpret_cast<char*>(EmptyString.at) : nullptr;
        MakeString(&t, s, static_cast<i32>(std::strlen(s)));
        return t;
    }
    static u64 Number(i32 n) {
        u64 v = 0;
        const void* in[2]{&n, TInt.at};
        Box(&v, in);
        return v;
    }
    static void Name(Impact& i, Param (&p)[2], int ground, int side) {
        static char *material = Text("SdParamFootMaterial"), *part = Text("SdParamPlayerFootImpact_PartsType");
        p[0] = {material, Number(ground)};
        p[1] = {part, Number(side ? 1 : 2)};
        i.params = i.room = 2;
        i.param = p;
    }

    // ---- dirt
    void Hear(const session::Update& u) {
        const PlayerId who = MadeBy(u.key);
        if (who == session::Self()) return;
        if (u.removed) { wants_.erase(who); return; }
        if (!u.data.empty() && u.data[0].size() == sizeof(Levels)) std::memcpy(wants_[who].data(), u.data[0].data(), sizeof(Levels));
    }
    void TellDirt() {
        if (!Acting() || off_ || !g_world.in || NowMs() - asked_ < 500) return;
        asked_ = NowMs();
        Levels l{};
        for (std::size_t k = 0; k < l.size(); ++k) {
            if (forced_[k] >= 0) { l[k] = static_cast<u8>(forced_[k]); continue; }
            const float rate = DirtRate(static_cast<u8>(k));
            if (rate < 0) return;                          // no Sam to ask at the moment
            l[k] = static_cast<u8>(std::lround(std::clamp(rate, 0.f, 1.f) * 255));
        }
        bool news = !told_once_;
        for (std::size_t k = 0; k < l.size(); ++k) news |= std::abs(l[k] - told_[k]) > 3 || (!l[k] && told_[k]);
        if (!news) return;
        const ObjKey key = MakeKey(kDirt, MadeId(session::Self(), 0));
        if (!told_once_) session::Create(key, session::Self());
        session::Put(key, 0, l);
        told_ = l;
        told_once_ = true;
        ++counters["dirt_told"];
    }
    void Dirt(Other& o, const players::Drawn& d) {
        if (off_ || o.no_paint) return;
        const auto w = wants_.find(d.id);
        const Levels want = d.id == players::kEcho ? told_ : w == wants_.end() ? Levels{} : w->second;
        if (want == o.dirt) return;
        if (!o.paint) {
            u8* skin = FindObject(nullptr, &kSkin);
            o.paint = FindComponent(d.entity + 0xA0, TMeshPaint.at);
            if (!o.paint && skin) o.paint = CreateComponent(d.entity, skin, 0);
            if (!o.paint) { o.no_paint = true; ++counters["no_paint"]; return; }
        }
        if (!PaintReady(o.paint)) { ++counters["paint_waits"]; return; }
        Brush add, take;
        take.op = 2;
        bool adds = false, takes = false;
        for (std::size_t k = 0; k < want.size(); ++k) {
            const float from = o.dirt[k], to = want[k];
            add.layer[k / 4][k % 4] = std::max(0.f, to - from) / 255;
            take.layer[k / 4][k % 4] = to < from ? to / from : 1;
            adds |= to > from;
            takes |= to < from;
        }
        take.layer[2][3] = 1;
        if (takes) PaintAll(o.paint, &take);
        if (adds) PaintAll(o.paint, &add);
        o.dirt = want;
        ++counters["painted"];
    }

    // ---- the face
    static std::vector<u8*> Kids(u8* entity) {
        const HoldSrw tree(&*TreeLock, HoldSrw::shared);
        std::vector<u8*> kids;
        for (u8* c = At<u8*>(entity, 0x88); c && kids.size() < 16; c = At<u8*>(c, 0x90)) kids.push_back(c);
        return kids;
    }
    void Face(Other& o, const players::Drawn& d) {
        if (o.face || NowMs() - o.face_asked < 1000) return;
        o.face_asked = NowMs();                             // it comes a little later than the body
        for (u8* kid : Kids(d.entity)) if (!o.face && bodies::Usable(kid)) o.face = FindComponent(kid + 0xA0, TFace.at);
        if (!o.face) o.face = FindComponent(d.entity + 0xA0, TFace.at);
        if (!o.face) return;
        At<u8>(o.face, 0x25C) = At<u8>(o.face, 0x265) = 1;
        ++counters["faces"];
        for (Mouth& m : g_mouths) if (!m.face) { m.open = 0; m.face = o.face; break; }
    }

    // Open while his voice is heard. The voices are another feature's, which tells who speaks.
    void Mouths(float dt) {
        if (NowMs() - voices_asked_ >= 100) {
            voices_asked_ = NowMs();
            Feature* voice = FindFeature("voice");
            voices_ = voice && voice->state == FeatureState::ok ? voice->Command({"state"}) : "";
        }
        for (auto& [id, o] : others_) {
            const bool now = !off_ && voices_.find(Fmt("{\"who\":%d,", id)) != std::string::npos;
            o.speaks = now ? o.speaks + dt : 0;
            for (Mouth& m : g_mouths) if (o.face && m.face == o.face) m.open = open_ > 0 ? open_ : now ? kWide * MouthOpen(o.speaks) : 0;
        }
    }

    // ---- effects
    template <class F> static void EachEffect(u8* entity, F&& f) {
        LockedVehicle(entity, [&] {                         // every entity has that lock
            for (i32 i = 0; i < At<i32>(entity, 0xA0); ++i)
                if (u8* c = At<u8**>(entity, 0xA8)[i]; c && At<u8*>(c, 0x30) && !At<u8>(c, 0x50) && IsA(c, TEffect.at)) f(c);
        });
    }
    void TellEffects() {
        if (!g_world.in || off_ || !bodies::Usable(g_world.entity)) { seen_.clear(); first_ = true; return; }
        std::vector<std::pair<u8*, Guid>> now;
        EachEffect(g_world.entity, [&](u8* c) { now.emplace_back(c, At<Guid>(At<u8*>(c, 0x30), 0x10)); });
        for (Seen& s : seen_) {
            if (s.gone) continue;
            const auto it = std::find(now.begin(), now.end(), std::pair{s.effect, s.what});
            if (it != now.end()) { now.erase(it); continue; }
            s.gone = NowMs();
            if (s.told) Tell(s, false);
        }
        for (const auto& [c, what] : now) {
            Seen s{++number_, c, what, NowMs(), 0, !first_};     // what he has on him from the start is no news
            if (s.told) Tell(s, true);
            seen_.push_back(s);
        }
        first_ = false;
        while (seen_.size() > 64) {
            const auto old = std::find_if(seen_.begin(), seen_.end(), [](const Seen& s) { return s.gone != 0; });
            if (old == seen_.end()) break;
            seen_.erase(old);
        }
    }
    void Tell(const Seen& s, bool on) {
        EffectWire w{s.what, session::Ms(), s.n, on};
        if (on) for (int i = 0; i < 12; ++i) w.at[i] = At<float>(s.effect, 0x70 + i / 3 * 16 + i % 3 * 4);
        if (!w.fine()) return;
        for (const players::Drawn& d : players::Bodies()) if (d.id == players::kEcho) due_.push_back({d.id, w});
        if (!Acting()) return;
        Bytes b(sizeof w);
        std::memcpy(b.data(), &w, sizeof w);
        session::Send(kEverybody, kEvEffect, b);
        ++counters["effects_told"];
    }
    void Effects() {
        const double now = session::Ms();
        std::erase_if(due_, [&](const auto& x) {
            const auto& [from, w] = x;
            const auto& all = players::Bodies();
            const auto d = std::find_if(all.begin(), all.end(), [&](const players::Drawn& b) { return b.id == from; });
            if (d == all.end()) return true;
            const double age = now - w.ms - d->late;
            if (age < 0 && age > -3000) return false;
            Other& o = others_[from];
            if (w.on) {
                u8* resource = age < 1000 && !off_ && Dist(d->pos, g_world.pos) < kSeen ? FindObject(nullptr, &w.what) : nullptr;
                // The name came from another PC, and everything that is loaded has one. Only an effect may be made and placed as one.
                if (!resource || !IsA(resource, TEffectResource.at)) { ++counters["effects_not_shown"]; return true; }
                if (u8* made = CreateComponent(d->entity, resource, 0)) {
                    alignas(16) float m[16]{};
                    for (int i = 0; i < 12; ++i) m[i / 3 * 4 + i % 3] = w.at[i];
                    m[15] = 1;
                    PlaceEffect(made, m, 0);
                    o.shown.push_back({w.n, made, resource});
                    ++counters["effects"];
                }
                if (o.shown.size() > 32) {
                    const auto old = o.shown.front();
                    bool there = false;
                    EachEffect(d->entity, [&](u8* c) { there |= c == old.effect && At<void*>(c, 0x30) == old.resource; });
                    if (there) EndEffect(old.effect);           // forgotten, it would stay on him for good
                    o.shown.erase(o.shown.begin());
                }
                return true;
            }
            const auto s = std::find_if(o.shown.begin(), o.shown.end(), [&](const auto& e) { return e.n == w.n; });
            if (s == o.shown.end()) return true;
            bool there = false;                             // most end by themselves
            EachEffect(d->entity, [&](u8* c) { there |= c == s->effect && At<void*>(c, 0x30) == s->resource; });
            if (there) EndEffect(s->effect);
            o.shown.erase(s);
            return true;
        });
    }

    std::map<PlayerId, Other> others_;
    std::vector<std::pair<PlayerId, EffectWire>> due_;
    std::vector<Seen> seen_;
    u32 number_ = 0;
    bool faces_ = false;
    float open_ = 0;
    u64 voices_asked_ = 0;
    std::string voices_;
    bool first_ = true;
    std::map<PlayerId, Levels> wants_;
    u32 serial_ = 0;
    bool off_ = false, told_once_ = false;
    Levels told_{};
    std::array<int, kDirty> forced_ = [] { std::array<int, kDirty> a; a.fill(-1); return a; }();
    u64 asked_ = 0;
} g_senses;

}  // namespace
}  // namespace st2
