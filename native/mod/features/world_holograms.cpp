// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Who speaks to a player at a terminal stands there all the time, in every game: a person like any other, unseen and asleep until a scene wakes
// him. That scene is for the player at the terminal alone. It takes his camera, and in another game it would wait for a delivery that is not made
// there. So it is not played for the others: they are told how the hologram stands and what it says, and their own one does the same. Whoever
// looks on keeps his camera and walks about as he likes.
#include <array>
#include <deque>
#include <map>
#include <memory>

#include "../hook.hpp"
#include "../json.hpp"
#include "../world.hpp"
#include "players_bodies.hpp"
#include "players_voice_tap.hpp"
#include "world_common.hpp"
#include "world_holograms.hpp"
#include "world_holograms_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;
constexpr u8 kHologram = 98;                   // made(player, 0 to 2)
constexpr u16 kEvHologram = 232;
constexpr double kLate = 150;                  // ms: as far behind as a friend's body
constexpr double kMouth = 1.6;                 // metres above where it stands

bind::Var<u8*> Entities{"holograms", "EntityManagerPtr"};
bind::Fn<u8*(void* unused, const Guid* id)> FindEntity{"holograms", "FindEntityByGuid"};
bind::Fn<u8*(void* unused, const Guid* id)> FindObject{"holograms", "FindObjectByUUID"};
bind::Fn<u8*(void* container, const void* type)> FindComponent{"holograms", "EntityFindComponent"};
bind::Fn<void(u8* e, u8 on)> SetVisible{"holograms", "Entity_SetVisible"};
bind::Fn<void(u8* e, u8 rate)> SetRate{"holograms", "Entity_SetUpdateFrequency"};
bind::Fn<void(u8* e, bool a, bool b)> Wake{"holograms", "EntityRequestWake"};
bind::Fn<void(u8* e, const bodies::Transform* t)> SetTransform{"holograms", "EntitySetWorldTransform"};
bind::Fn<void(u8* e)> Propagate{"holograms", "EntityPropagateTransform"};
bind::Fn<u8*(void* sound, const double* at)> SoundAt{"holograms", "Sound_At"};
bind::Fn<u64(u8* system, u8** sound)> SoundSubmit{"holograms", "Sound_Submit"};
bind::Fn<void(u8* sound, const double* at)> SetPosition{"holograms", "SoundInstance_SetPosition"};
bind::Fn<void(void* object)> Release{"holograms", "RefObject_Release"};
bind::Var<u8*> SoundSystem{"holograms", "SoundSystemPtr"};
bind::Var<SRWLOCK> TreeLock{"holograms", "g_EntityTreeLock"};
bind::Var<u8> ModelTable{"holograms", "SkinnedModel_vt"}, TTalk{"holograms", "RTTI_DSTalkComponent"};

template <class R, class... A> R Call(u8* o, std::size_t slot, A... a) { return reinterpret_cast<R (*)(u8*, A...)>(At<u8**>(o, 0)[slot / 8])(o, a...); }
const char* TypeName(u8* o) {
    u8* type = o && At<void*>(o, 0) ? Call<u8*>(o, 0) : nullptr;
    const char* n = type ? At<const char*>(type, 0x40) : nullptr;
    return n ? n : "";
}
bool Visible(u8* e) { return At<u64>(e, 0x98) >> 1 & 1; }
bool Asleep(u8* e) { return At<u64>(e, 0x98) >> 9 & 1; }
u8* ModelOf(u8* e) { u8* m = At<u8*>(e, 0xC8); return m && At<u8*>(m, 0) == ModelTable.at ? m : nullptr; }
u8* TalkOf(u8* e) { return FindComponent(e + 0xA0, TTalk.at); }
Guid SpeakerOf(u8* e) {
    u8* talk = TalkOf(e);
    u8* shown = talk && At<u8*>(talk, 0x48) == e ? At<u8*>(talk, 0x40) : nullptr;
    return shown ? At<Guid>(shown, 0x48) : Guid{};
}
// What it is made of: the same file in every game.
Guid LooksOf(u8* e) {
    u8* parts = At<u8*>(e, 0xD8);
    u8* resource = parts ? At<u8*>(parts, 0x30) : nullptr;
    return resource ? At<Guid>(resource, 0x10) : Guid{};
}
// A person of a place, who can talk: not a player, nobody's body, no enemy.
bool IsOne(u8* e) {
    if (!e || e == g_world.entity || !bodies::Usable(e) || std::strcmp(TypeName(e), "Entity") != 0) return false;
    u8* model = ModelOf(e);
    std::vector<pose::Joint> now;
    const pose::Joint* rest = nullptr;
    if (!model || !LooksOf(e) || !bodies::JointsOf(model, now, rest) || now.size() != static_cast<std::size_t>(pose::kJoints)) return false;
    const i32 n = At<i32>(e, 0xA0);
    u8** c = At<u8**>(e, 0xA8);
    bool linked = false, talks = false;
    for (i32 i = 0; c && i < n && i < 200; ++i) {
        const char* t = TypeName(c[i]);
        linked |= !std::strcmp(t, "DSEntityVariableLinkComponent");      // how a place's scenes find it
        talks |= !std::strcmp(t, "DSTalkComponent");
    }
    return linked && talks;
}
// Those near a spot. The game's own table of all there is: {name, entity, hash}, 0x20 each.
std::vector<Guid> Near(const double* at, double metres) {
    std::vector<Guid> v;
    u8* m = Entities ? *Entities : nullptr;
    if (!m) return v;
    {
        const HoldSrw hold(m + 0x3A8, HoldSrw::try_shared);
        if (!hold) return v;
        const u8* row = At<const u8*>(m, 0x398);
        const i32 room = At<i32>(m, 0x3A4);
        for (i32 i = 0; row && i < room && i < 1 << 20; ++i, row += 0x20) {
            const u8* e = At<u32>(row, 0x18) ? At<const u8*>(row, 0x10) : nullptr;
            if (e && At<void*>(e, 0xC8) && At<void*>(e, 0xD8) && std::hypot(At<double>(e, 0xE8) - at[0], At<double>(e, 0xF0) - at[1], At<double>(e, 0xF8) - at[2]) < metres) v.push_back(At<Guid>(e, 0x10));
        }
    }
    std::erase_if(v, [](const Guid& g) { return !IsOne(FindEntity(nullptr, &g)); });
    return v;
}
std::size_t Children(u8* e, std::array<u8*, 8>& out) {
    const HoldSrw tree(&*TreeLock, HoldSrw::shared);
    std::size_t n = 0;
    for (u8* c = At<u8*>(e, 0x88); c && n < out.size(); c = At<u8*>(c, 0x90)) out[n++] = c;
    return n;
}
// The face is a child of its own.
void Display(u8* e, bool on) {
    if (Visible(e) != on) SetVisible(e, on);
    std::array<u8*, 8> kids{};
    for (std::size_t i = 0, n = Children(e, kids); i < n; ++i) if (Visible(kids[i]) != on) SetVisible(kids[i], on);
}
// At a terminal, or in any scene: what stands there is the game's own business.
bool Busy() { return g_world.bit(0) || g_world.bit(83) || g_world.bit(6); }

class Holograms : public Feature {
public:
    Holograms() : Feature("holograms", 36) {}
    bool Talking() const { return std::any_of(own_.begin(), own_.end(), [](const auto& x) { return x.second.key != 0; }); }
    void Types() override {
        TypeInfo t;
        t.fields = holo::kFields;
        t.players_create = t.dies_with_owner = true;
        t.interval_ms = 50;
        session::Define(kHologram, "hologram", t);
        session::OnEvent(kEvHologram, false, [this](PlayerId, Reader& r) {
            const holo::Line l = r.Pod<holo::Line>();
            if (!r.done() || !holo::Sane(l.who) || !std::isfinite(l.ms) || lines_.size() >= 64) { ++counters["bad"]; return; }
            lines_.push_back(l);
        });
    }
    void Setup() override { on_ = g_set.on("holograms.on", true); if (!on_) state = FeatureState::off; }
    void Stopped() override {                          // each step by itself: one of them may be what faulted
        voice_tap::on = false;
        for (auto& [key, r] : rows_) r.posed.reset();
        Guarded("holograms end", [&] { Silence(); });
        for (auto& [key, r] : rows_) Guarded("hologram leaves", [&, &r = r] { Leave(r); });
        for (const auto& [key, v] : std::exchange(speaking_, {})) Guarded("hologram is silent", [&, &v = v] { Hush(v.sound); });
        rows_.clear();
        lines_.clear();
    }
    void SessionStart() override {
        own_.clear();
        lines_.clear();
        for (auto& [key, r] : rows_) r.over = true;
        for (const session::Update& u : session::All(kHologram)) Learn(u);
    }
    void Before(float) override {
        for (const session::Update& u : session::Updates(kHologram)) Learn(u);
        voice_tap::on = on_ && g_world.in && Acting();
        if (!on_ || !g_world.in || !Acting()) {
            for (auto& [key, r] : rows_) Leave(r);
            Voices();
            if (!g_world.in || !on_) { Silence(); lines_.clear(); voice_tap::Take(); }
            return;
        }
        for (auto i = rows_.begin(); i != rows_.end();) {
            Row& r = i->second;
            if (r.over) { Leave(r); i = rows_.erase(i); continue; }
            Show(r);
            ++i;
        }
        for (auto i = lines_.begin(); i != lines_.end();) {
            const double age = session::Ms() - i->ms;
            if (age < kLate && age > -5000) { ++i; continue; }
            // It may take a moment until it stands here. The first words wait for that.
            const bool there = std::any_of(rows_.begin(), rows_.end(), [&](const auto& x) { return x.second.shown && x.second.who.id == i->who.id; });
            if (!there && age < 1500 && age > -5000) { ++i; continue; }
            if (age < 2000) Say(*i); else ++counters["lines_too_late"];
            i = lines_.erase(i);
        }
        Voices();
    }
    void After(float) override {
        if (!on_ || !g_world.in || !Acting()) { Silence(); return; }
        const u64 now = NowMs();
        if (!Busy()) Silence();
        else if (now >= look_ms_) {
            look_ms_ = now + 250;
            for (const Guid& g : Near(g_world.pos, holo::kNear)) Own(g);
        }
        for (const voice_tap::Said& s : voice_tap::Take()) for (const auto& [id, o] : own_) if (o.speaker == s.speaker) {
            const holo::Line l{s.sentence, o.who, session::Ms() - static_cast<double>(NowMs() - s.t)};
            Bytes b(sizeof l);
            std::memcpy(b.data(), &l, sizeof l);
            session::Send(kEverybody, kEvHologram, b);
            ++counters[s.sentence ? "lines_told" : "cuts_told"];
        }
        std::erase_if(own_, [&](auto& x) { return !Tell(x.first, x.second, now); });
    }
    std::string Command(const std::vector<std::string>& a) override {
        if (!g_world.in) return Fail("no world");
        if (!a.empty() && a[0] == "near") return Ok(Json().Raw("near", JsonList(Near(g_world.pos, 60), [](const Guid& g) {
            u8* e = FindEntity(nullptr, &g);
            return Json().Str("id", Str(g)).Str("looks", Str(LooksOf(e))).Bool("visible", Visible(e)).Bool("asleep", Asleep(e)).Object();
        })).Fields());
        return Ok(Json().Bool("busy", Busy()).Int("own", static_cast<i64>(own_.size())).Raw("others", JsonList(rows_, [](const auto& x) {
            return Json().Str("id", Str(x.second.who.id)).Bool("here", static_cast<bool>(x.second.here)).Bool("shown", x.second.shown).Object();
        })).Fields());
    }

private:
    struct Mine { holo::Who who; holo::At at; Guid speaker; ObjKey key = 0, told_at = 0; u64 seen_ms = 0, told_ms = 0; };
    struct Row {
        holo::Who who;
        std::array<Bytes, 2> joints;
        holo::At at;
        bodies::Transform home;                        // where it stood before
        bool has_at = false, fresh = false, over = false, shown = false;
        Guid here;                                     // its name in this game
        std::unique_ptr<bodies::PosedPiece> posed;
        u64 look_ms = 0;
    };

    // ---- this player talks to them
    void Own(const Guid& g) {
        if (own_.contains(g) || own_.size() >= 16) return;
        u8* e = FindEntity(nullptr, &g);
        if (!e) return;
        for (const auto& [key, r] : rows_) if (r.shown && r.here == g) return;      // it is seen only because somebody else talks to it
        Mine o;
        o.who = {g, LooksOf(e), {}, g_world.area};
        std::copy_n(&At<double>(e, 0xE8), 3, o.who.pos);
        o.speaker = SpeakerOf(e);
        if (holo::Sane(o.who)) own_[g] = o;
    }
    // False: no more to be told of it.
    bool Tell(const Guid& g, Mine& o, u64 now) {
        u8* e = FindEntity(nullptr, &g);
        if (!e || !bodies::Usable(e)) { End(o); return false; }
        if (Visible(e) && !Asleep(e)) o.seen_ms = now;
        else if (o.key && now - o.seen_ms > 300) End(o);
        if (!o.seen_ms || now - o.seen_ms > 300 || now - o.told_ms < 45) return true;
        if (!o.key) {
            std::array<bool, holo::kMostEach> used{};
            for (const auto& [id, x] : own_) if (x.key) used[x.key & 3] = true;
            const auto free = std::find(used.begin(), used.end(), false);
            if (free == used.end()) return true;
            const ObjKey key = MakeKey(kHologram, MadeId(session::Self(), static_cast<u32>(free - used.begin())));
            if (!session::Create(key)) return true;
            o.key = key;
            session::Put(key, 0, o.who);
            ++counters["own"];
            Log("holograms: %s speaks here, the others are told", Str(g).c_str());
        }
        std::vector<pose::Joint> joints;
        const pose::Joint* rest = nullptr;
        u8* model = ModelOf(e);
        if (!model || !bodies::JointsOf(model, joints, rest) || joints.size() != static_cast<std::size_t>(pose::kJoints)) return true;
        o.told_ms = now;
        const pose::PiecePose p = holo::PoseOf(joints.data(), rest, pose::kJoints);
        auto parts = pose::Write({{u8{1}, &p}});
        if (parts.size() > 2) { ++counters["too_big"]; return true; }
        parts.resize(2);
        for (unsigned f = 1; f < 3; ++f) session::Set(o.key, f, parts[f - 1]);
        holo::At at;
        const bodies::Transform& t = At<bodies::Transform>(e, 0xE8);
        std::copy_n(t.pos, 3, at.pos);
        std::copy_n(t.rot, 9, at.rot);
        if (at != o.at || o.told_at != o.key) { session::Put(o.key, 3, at); o.at = at; o.told_at = o.key; }
        return true;
    }
    static void End(Mine& o) { if (o.key) session::Remove(o.key); o.key = 0; }
    void Silence() { for (auto& [g, o] : own_) End(o); own_.clear(); }

    // ---- somebody else does
    void Learn(const session::Update& u) {
        if (MadeBy(u.key) == session::Self()) return;
        const auto i = rows_.find(u.key);
        if (u.removed) { if (i != rows_.end()) i->second.over = true; return; }
        if (i == rows_.end() && std::count_if(rows_.begin(), rows_.end(), [&](const auto& x) { return MadeBy(x.first) == MadeBy(u.key); }) >= holo::kMostEach) { ++counters["too_many"]; return; }
        Row& r = rows_[u.key];
        r.over = false;
        holo::Who w;
        if (!u.data.empty() && Load(u.data[0], w) && holo::Sane(w) && w != r.who) { Leave(r); r.who = w; r.here = {}; }
        for (unsigned f = 1; f < 3 && f < u.data.size(); ++f) if (r.joints[f - 1] != u.data[f]) { r.joints[f - 1] = u.data[f]; r.fresh = true; }
        if (holo::At at; u.data.size() > 3 && Load(u.data[3], at) && holo::Sane(at, r.who)) { r.at = at; r.has_at = true; }
    }
    // The one that is meant, in this game.
    Guid Find(const holo::Who& w) {
        u8* e = FindEntity(nullptr, &w.id);
        if (IsOne(e) && LooksOf(e) == w.looks && holo::SameSpot(&At<double>(e, 0xE8), w.pos)) return w.id;
        for (const Guid& g : Near(w.pos, holo::kSameSpot)) if (LooksOf(FindEntity(nullptr, &g)) == w.looks) { ++counters["found_by_place"]; return g; }
        return {};
    }
    void Show(Row& r) {
        const double metres = r.who.area == g_world.area ? Dist(r.who.pos, g_world.pos) : 1e9;
        if (Busy() || !r.who.id || metres > (r.shown ? holo::kKept : holo::kShown)) { Leave(r); return; }
        u8* e = r.here ? FindEntity(nullptr, &r.here) : nullptr;
        if (r.here && !(e && bodies::Usable(e))) { r.posed.reset(); r.shown = false; r.here = {}; e = nullptr; }      // the place was unloaded
        if (!e) {
            if (NowMs() < r.look_ms) return;
            r.look_ms = NowMs() + 500;
            r.here = Find(r.who);
            e = r.here ? FindEntity(nullptr, &r.here) : nullptr;
            if (!e) { ++counters["not_here"]; return; }
        }
        if (!r.shown && Visible(e)) { ++counters["seen_already"]; return; }        // this game shows it itself
        if (std::exchange(r.fresh, false)) {
            pose::PiecePose p;
            bool fine = true;
            for (const Bytes& b : r.joints) if (!b.empty()) fine = fine && pose::Read(b, 1, p);
            if (!fine || p.joints != pose::kJoints) ++counters["bad"];
            else {
                if (!r.posed) r.posed = std::make_unique<bodies::PosedPiece>(ModelOf(e));
                r.posed->Set(std::move(p));
            }
        }
        if (!r.posed || !r.has_at) return;
        if (Asleep(e)) Wake(e, true, true);
        if (!r.shown) {
            r.shown = true;
            r.home = At<bodies::Transform>(e, 0xE8);
            SetRate(e, 6);
            ++counters["shown"];
            Log("holograms: %s is shown, %.0f m away", Str(r.here).c_str(), metres);
        }
        bodies::Transform t = r.home;
        std::copy_n(r.at.pos, 3, t.pos);
        std::copy_n(r.at.rot, 9, t.rot);
        if (std::memcmp(&At<bodies::Transform>(e, 0xE8), &t, offsetof(bodies::Transform, pad)) != 0) { SetTransform(e, &t); Propagate(e); }
        Display(e, true);
    }
    void Leave(Row& r) {
        r.posed.reset();
        r.fresh = true;
        u8* e = r.shown && g_world.in ? FindEntity(nullptr, &r.here) : nullptr;
        r.shown = false;
        if (e && bodies::Usable(e)) {
            Display(e, false);
            SetTransform(e, &r.home);
            Propagate(e);
        }
    }
    // Its own talk component turns a line down that no scene gave it (seen in the game). So the line is played where its mouth is.
    void Say(const holo::Line& l) {
        for (const auto& [key, r] : rows_) {
            if (!r.shown || r.who.id != l.who.id) continue;
            Hush(key);                                  // it has one mouth
            if (!l.sentence) return;
            u8* s = FindObject(nullptr, &l.sentence);
            u8* resource = s && !std::strcmp(TypeName(s), "SentenceResource") ? At<u8*>(s, 0x38) : nullptr;
            if (!resource) { ++counters["line_not_here"]; return; }
            double at[3];
            Mouth(r, at);
            u8* sound = SoundAt(resource, at);
            if (!sound) { ++counters["no_sound"]; return; }
            InterlockedIncrement(&At<volatile LONG>(sound, 8));
            Call<void>(sound, 0x90);
            u8* given = sound;
            SoundSubmit(*SoundSystem, &given);
            speaking_[key] = {sound, NowMs()};
            ++counters["lines_said"];
            return;
        }
        ++counters["lines_of_nobody"];
    }
    static void Mouth(const Row& r, double* at) { std::copy_n(r.at.pos, 3, at); at[2] += kMouth; }
    void Hush(ObjKey key) {
        const auto i = speaking_.find(key);
        if (i == speaking_.end()) return;
        Hush(i->second.sound);
        speaking_.erase(i);
    }
    static void Hush(u8* sound) {
        Call<void>(sound, 0x138, 50);
        Release(sound);
    }
    void Voices() {
        for (auto i = speaking_.begin(); i != speaking_.end();) {
            const auto [key, v] = *i++;
            const auto r = rows_.find(key);
            const bool over = NowMs() - v.t > 500 && !Call<bool>(v.sound, 0x38) && !Call<bool>(v.sound, 0x48);
            if (over || r == rows_.end() || !r->second.shown) { Hush(key); continue; }
            double at[3];
            Mouth(r->second, at);
            SetPosition(v.sound, at);
        }
    }
    struct Speaking { u8* sound; u64 t; };
    std::map<ObjKey, Speaking> speaking_;

    bool on_ = false;
    u64 look_ms_ = 0;
    std::map<Guid, Mine> own_;
    std::map<ObjKey, Row> rows_;
    std::deque<holo::Line> lines_;
} g_holograms;
}  // namespace
bool holograms::Talking() { return g_holograms.Talking(); }
bool holograms::Runs() { const FeatureState s = g_holograms.state; return s == FeatureState::ok || s == FeatureState::degraded; }
bool holograms::PlaceOf(const double* pos) { return g_world.in && !Near(pos, 10).empty(); }
} // namespace st2
