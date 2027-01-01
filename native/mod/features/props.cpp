// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// What a player lets fly that does not go off: his Dollman, a blood boomerang, what the bola gun and the sticky gun shoot. Its own game moves it; the others see
// a passive copy of it (players_gear.cpp) that goes the same way a little later. It can hit nothing and be picked up by nobody.
// docs/re/throws.md
#include <array>

#include "../feature.hpp"
#include "../json.hpp"
#include "../world.hpp"
#include "players.hpp"
#include "players_bodies.hpp"
#include "players_joints.hpp"
#include "prop_rules.hpp"
#include "props.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using namespace shared_world;
using bodies::Transform;
using bodies::Usable;

bind::Fn<u8*(void* unused, const Guid* id)> FindEntity{"props", "FindEntityByGuid"};
bind::Fn<void(u8* e, const Transform* t)> SetTransform{"props", "EntitySetWorldTransform"};
bind::Fn<void(u8* e)> Propagate{"props", "EntityPropagateTransform"};
bind::Fn<void(u8* e)> RemoveEntity{"props", "EntityRemoveAsync"};
bind::Var<SRWLOCK> TreeLock{"props", "g_EntityTreeLock"};
bind::Var<u8> ModelTable{"props", "SkinnedModel_vt"};
bind::Var<u8> TSticky{"props", "RTTI_DSStickyGunBulletEntity"};
bind::Var<u8> TBola{"props", "RTTI_DSBolaGunRopeEntity"};

constexpr double kOffTheWeapon = 1.2;       // metres: up to there it is still on the gun, and that is a piece of his gear
constexpr unsigned kWhat = 0, kWhere = 1, kJoints = 2, kFields = 4;

Guid IdOf(const u8* e) { return At<Guid>(e, 0x10); }
void* TypeOf(u8* o) { return reinterpret_cast<void* (*)(void*)>((*reinterpret_cast<void***>(o))[0])(o); }
u8* ModelOf(u8* e) { u8* m = At<u8*>(e, 0xC8); return m && At<u8*>(m, 0) == ModelTable.at ? m : nullptr; }
double Away(const double* a, const double* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

class Props : public Feature {
public:
    Props() : Feature("props", 33) {}
    void Types() override {
        on_ = g_set.on("props.on", true);
        shot_ = g_set.on("props.shot", false);            // what bola gun and sticky gun shoot: its copies were never seen
        TypeInfo t;
        t.fields = kFields;
        t.players_create = t.dies_with_owner = true;
        t.interval_ms = 40;
        session::Define(kProp, "things in flight", t);
    }
    void SessionStart() override {
        // What came while the line was down is told as a difference only: the rest is read here.
        std::map<ObjKey, Theirs> now;
        for (const auto& u : session::All(kProp)) if (const auto it = theirs_.find(u.key); it != theirs_.end()) now.emplace(u.key, std::move(it->second));
        for (auto& [key, t] : theirs_) if (!now.contains(key)) Gone(t);
        theirs_ = std::move(now);
        for (const auto& u : session::All(kProp)) Take(u, true);
        for (Own& o : own_) o.told = false;
    }

    void Before(float) override {
        for (const auto& u : session::Updates(kProp)) Take(u, false);
        if (!session::Up() && !echo_) { for (auto& [key, t] : theirs_) Gone(t); theirs_.clear(); }
        if (!g_world.in || !on_) return;
        const double now = Clock();
        i64 seen = 0;
        std::erase_if(theirs_, [&](auto& x) { return !Lead(x.second, now) && x.second.ended; });
        for (const auto& [key, t] : theirs_) seen += t.entity != nullptr;
        counters["seen"] = seen;
    }

    void After(float) override {
        if (!on_ || !g_world.in || !Usable(g_world.entity)) return;
        if (shot_) FindShot();
        const bool acting = Acting() || echo_;
        const double now = Clock();
        std::erase_if(own_, [&](Own& o) {
            u8* e = FindEntity(nullptr, &o.id);
            const bool there = Usable(e) && (At<u64>(e, 0x98) >> 1 & 1);
            if (there && acting) Tell(o, e, now);
            if (there || Usable(e)) return false;          // hidden for a moment, as the Dollman is on his way back into the hand
            if (o.told) End(o);
            return true;
        });
        counters["own"] = static_cast<i64>(own_.size());
    }

    void Thrown(const Guid& id, bool shot) {
        if (std::any_of(own_.begin(), own_.end(), [&](const Own& o) { return o.id == id; })) return;
        if (own_.size() >= props::kMost) { ++counters["too_many"]; return; }
        own_.push_back({id, ++n_, shot});
        ++counters["thrown"];
    }

    // state | echo 0|1: the own ones are seen once more, two metres beside
    std::string Command(const std::vector<std::string>& a) override {
        if (a.size() == 2 && a[0] == "echo") { echo_ = a[1] != "0"; return Ok(); }
        if (!a.empty() && a[0] != "state") return Fail("state | echo 0|1");
        return Ok(Json().Raw("own", JsonList(own_, [](const Own& o) { return Json().Int("n", o.n).Bool("told", o.told).Bool("shot", o.shot).Raw("at", Spot(o.last.pos)).Object(); }))
            .Raw("theirs", JsonList(theirs_, [](const auto& x) {
                const Theirs& t = x.second;
                return Json().Int("from", MadeBy(x.first)).Bool("seen", t.entity != nullptr).Str("why", t.why).Raw("at", Spot(t.shown.pos)).Object();
            })).Fields());
    }

private:
    struct Own { Guid id; u32 n = 0; bool shot = false, told = false; double ms = 0; cargo::Moment last; bodies::JointWatch bend; };
    struct Theirs {
        Bytes what;
        std::array<Bytes, kFields - kJoints> joints;
        props::Track way;
        Guid id;
        u8* entity = nullptr;                              // only while FindEntity still tells the same
        std::unique_ptr<bodies::PosedPiece> posed;
        bool bent = false, ended = false;
        u64 next = 0;
        const char* why = "";
        cargo::Moment shown;
    };

    static double Clock() { return session::Up() ? session::Ms() : static_cast<double>(NowMs()); }
    static std::string Spot(const double* p) { return Fmt("[%.2f,%.2f,%.2f]", p[0], p[1], p[2]); }
    static ObjKey Key(u32 n) { return MakeKey(kProp, MadeId(session::Self(), n)); }

    // The bola and the sticky bullet hang on their gun from the moment they are loaded, and leave it when they are shot.
    void FindShot() {
        if (NowMs() < look_) return;
        look_ = NowMs() + 100;
        std::array<Guid, 8> found{};
        std::size_t n = 0;
        {
            const HoldSrw lock(&*TreeLock, HoldSrw::shared);
            int left = 400;
            for (u8* c = At<u8*>(g_world.entity, 0x88); c && left--; c = At<u8*>(c, 0x90))
                for (u8* k = At<u8*>(c, 0x88); k && left--; k = At<u8*>(k, 0x90)) {
                    void* t = TypeOf(k);
                    if ((t == TSticky.at || t == TBola.at) && n < found.size()) found[n++] = IdOf(k);
                }
        }
        for (std::size_t i = 0; i < n; ++i) Thrown(found[i], true);
    }
    void Tell(Own& o, u8* e, double now) {
        if (!o.told && o.shot && Away(&At<double>(e, 0xE8), g_world.pos) < kOffTheWeapon + 1) return;      // from the ground at his feet
        if (now - o.ms < 45 && now >= o.ms) return;
        cargo::Moment m;
        m.ms = now;
        std::memcpy(m.pos, &At<double>(e, 0xE8), sizeof m.pos);
        std::memcpy(m.rot, &At<float>(e, 0x100), sizeof m.rot);
        const bool fresh = !o.told || (session::Up() && !session::Mine(Key(o.n)));
        if (fresh) {
            Bytes what;
            Writer w(what);
            w.U16(g_world.area);
            const Bytes piece = players::DescribePiece(e);
            if (piece.empty()) return;
            w.Raw(piece.data(), piece.size());
            if (session::Up()) session::Create(Key(o.n));
            Put(o, kWhat, what);
        }
        o.ms = now;
        if (o.bend.Look(ModelOf(e), NowMs()) || (fresh && !o.bend.posed.empty())) {
            const auto fields = pose::Write({{u8{1}, &o.bend.posed}});
            for (unsigned i = 0; i < kFields - kJoints; ++i) Put(o, kJoints + i, i < fields.size() ? fields[i] : Bytes{});
        }
        if (!fresh && Away(m.pos, o.last.pos) < 0.005 && cargo::Turned(m.rot, o.last.rot) < 0.01f) return;
        o.last = m;
        o.told = true;
        props::PlaceWire p;
        p.ms = now;
        std::copy(m.pos, m.pos + 3, p.pos);
        p.turn = cargo::PackTurn(m.rot);
        Bytes b(sizeof p);
        std::memcpy(b.data(), &p, sizeof p);
        Put(o, kWhere, b);
    }
    void Put(const Own& o, unsigned field, const Bytes& b) {
        if (session::Up()) session::Set(Key(o.n), field, b);
        if (echo_) Field(theirs_[EchoKey(o.n)], field, b, 2);
    }
    static ObjKey EchoKey(u32 n) { return MakeKey(kProp, MadeId(players::kEcho, n)); }
    void End(const Own& o) {
        if (session::Up()) session::Remove(Key(o.n));
        if (const auto it = theirs_.find(EchoKey(o.n)); it != theirs_.end()) it->second.ended = true;
    }

    // ------------------------------------------------------------ the others'
    void Take(const session::Update& u, bool all) {
        const PlayerId who = MadeBy(u.key);
        if (who == session::Self()) return;
        if (u.removed) { if (const auto it = theirs_.find(u.key); it != theirs_.end()) it->second.ended = true; return; }
        const bool fresh = !theirs_.contains(u.key);
        if (fresh && std::count_if(theirs_.begin(), theirs_.end(), [&](const auto& x) { return MadeBy(x.first) == who; }) >= static_cast<std::ptrdiff_t>(2 * props::kMost)) { ++counters["too_many_of_his"]; return; }
        Theirs& t = theirs_[u.key];
        for (unsigned f = 0; f < kFields && f < u.data.size(); ++f) if (all || fresh || u.added || u.has(f)) Field(t, f, u.data[f], 0);
        if (!t.way.empty() && u.has(kWhere)) lag_[who].Heard(Clock() - t.way.last(), 50);
    }
    void Field(Theirs& t, unsigned f, const Bytes& b, double aside) {
        if (f == kWhat) { if (t.what != b) { t.what = b; Gone(t); } return; }
        if (f >= kJoints) { t.joints[f - kJoints] = b; t.bent = true; return; }
        props::PlaceWire p;
        if (!props::Read(b, p)) { counters["bad"] += !b.empty(); return; }
        p.pos[0] += aside;
        t.way.Add(props::ToMoment(p));
    }
    void Gone(Theirs& t) {
        t.posed.reset();
        if (t.entity) if (u8* e = FindEntity(nullptr, &t.id); Usable(e)) RemoveEntity(e);
        t.entity = nullptr;
    }
    // False: it is not to be seen, now or any more.
    bool Lead(Theirs& t, double now) {
        const PlayerId who = Whose(t);
        const auto lag = lag_.find(who);
        const double late = lag == lag_.end() ? 100 : lag->second.ms(), ms = now - late;
        cargo::Moment m;
        Reader r(t.what);
        const u16 area = r.U16();
        const bool over = t.ended && ms > t.way.last();
        if (over || !r.ok() || area != g_world.area || !t.way.At(ms, m) || Away(m.pos, g_world.pos) > props::kSight) { Gone(t); return false; }
        t.shown = m;
        Transform at;
        std::copy(m.pos, m.pos + 3, at.pos);
        std::copy(m.rot, m.rot + 9, at.rot);
        if (t.entity && FindEntity(nullptr, &t.id) != t.entity) { t.posed.reset(); t.entity = nullptr; }      // the world went, and it with it
        if (!t.entity) {
            if (NowMs() < t.next) return true;
            t.next = NowMs() + 1000;
            t.entity = players::StandPiece(t.what.data() + 2, t.what.size() - 2, at, t.id, t.why);
            if (!t.entity) { ++counters["failed"]; return true; }
            ++counters["made"];
            t.bent = true;
        }
        if (t.bent && ModelOf(t.entity)) {
            t.bent = false;
            pose::PiecePose p;
            bool fine = true;
            for (const Bytes& b : t.joints) if (!b.empty()) fine = fine && pose::Read(b, 1, p);
            if (fine && (!p.empty() || t.posed)) {
                if (!t.posed) t.posed = std::make_unique<bodies::PosedPiece>(ModelOf(t.entity));
                t.posed->Set(std::move(p));
            }
        }
        SetTransform(t.entity, &at);
        Propagate(t.entity);
        return true;
    }
    PlayerId Whose(const Theirs& t) const { for (const auto& [key, x] : theirs_) if (&x == &t) return MadeBy(key); return kNobody; }

    bool on_ = true, shot_ = false, echo_ = false;
    std::vector<Own> own_;
    std::map<ObjKey, Theirs> theirs_;
    std::map<PlayerId, cargo::Lag> lag_;
    u32 n_ = static_cast<u32>(GetTickCount64());           // not the numbers of before the game was started again
    u64 look_ = 0;
} g_props;
}  // namespace

void props::Thrown(const Guid& entity) { g_props.Thrown(entity, false); }
} // namespace st2
