// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Structures: ladders, ropes, bridges, generators, postboxes, zip-lines, auto-pavers, monorail rebuilders, mines ... docs/re/world.md 3, 4.
//
// The game keeps every structure of the save as an object, near or far, under a number. Structures of the level have the same number in
// every game; a player's own get "11000 + a counter", and each player's counter runs in a range of its own, so nobody has to wait for a
// number and two builders never get the same one. The table holds only what became different since the host's save was loaded: whoever
// joins loads that save and then brings it to the table. Nothing is ever removed because it is missing from the table: a removed
// structure stays in it, marked as gone.
//   host:   writes the table: its own builds and what the others tell. A structure is copied the way the game's save does it.
//   guests: tell what their player built, paid, repaired and took down; time and disasters wear structures down only on the host.
//           Each word but "built", which the table answers, is kept until the host confirms it, and said again after a lost line.
#include <array>
#include <deque>
#include <unordered_map>

#include "../transfer.hpp"
#include "rate.hpp"
#include "world_common.hpp"
#include "world_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;

constexpr u32 kFirstMade = 11000, kRange = 8000000;     // numbers per player
constexpr std::size_t kRecord = 400, kRope = 0x1E8;
constexpr unsigned kCategories = 35;
constexpr u8 kLadder = 10, kRopeCat = 11, kPaver = 13, kShell = 14, kMine = 17, kMineStation = 18, kMonorail = 25;
constexpr const char* kNames[kCategories] = {"base", "prepper", "safehouse", "postbox", "watchtower", "catapult", "generator", "shelter", "enemypost", "zipline", "ladder", "rope",
    "bridge", "paver", "shell", "chiralbridge", "jumpramp", "mine", "minestation", "jammer", "transponder", "electricwall", "shield", "gun", "turretterminal", "monorail", "hotspring",
    "miningshelf", "searchlight", "weaponfactory", "mechfactory", "factoryterminal", "watergun", "shockcannon", "light"};

bind::Var<u8*> Mgr{"structures", "ConstructionManagerPtr"};
bind::Var<u8*> Roads{"structures", "RoadManagerPtr"};
bind::Var<u8*> Rails{"structures", "MonorailManagerPtr"};
bind::Fn<u8*(u8* mgr, u32 id)> FindById{"structures", "Construction_FindObjectById"};
bind::Fn<u8*(u8* mgr, u8 category)> CreateDescriptor{"structures", "Construction_CreateDescriptor"};
bind::Fn<void(u8* desc, const u8* transform, u8 net, i32 id)> InitDescriptor{"structures", "Construction_InitDescriptor"};
bind::Fn<u8*(u8* mgr, const u8* record)> FromRecord{"structures", "Construction_DescriptorFromRecord"};
bind::Fn<void(u8* mgr, u8* desc)> RequestCreate{"structures", "Construction_RequestCreate"};
bind::Fn<void(void* array)> FreeUsers{"structures", "Construction_FreeUserArray"};
bind::Fn<u64(u8* mgr, u8* reader)> LoadSave{"structures", "Construction_LoadSave"};
bind::Fn<void(u8* o, const i32* m, u8 silent)> AddMaterials{"structures", "ConstructionObject_AddOwnMaterials"};
bind::Fn<i32(u8* o)> LevelByMaterials{"structures", "ConstructionObject_LevelByMaterials"};
bind::Fn<void(u8* o)> MarkMaterials{"structures", "ConstructionObject_MarkMaterials"};
bind::Fn<void(u8* o, float delta, u8 reason)> AddDamage{"structures", "ConstructionObject_AddDamage"};
bind::Fn<void(u8* o, u8 reason, u8 b, u8 c)> RemoveInternal{"structures", "ConstructionObject_RemoveInternal"};
bind::Fn<u8*(u8* mgr, u32 hash, u32 area)> FindRoad{"structures", "Road_FindSection"};
bind::Fn<void(void* unused, u32 id, float delta)> AddRailCondition{"structures", "Monorail_AddCondition"};
bind::Fn<void(u8* rope, u8 in_hand, u8 a, u8 other_users, u8 of_level)> LayCourse{"rope_course", "RopeSimulate_LayCourse"};      // only for the look of it: without it all else goes on
bind::Fn<void(u32 from, u32 to, u8 wait, u8 hotspring)> RequestTravel{"structures", "FastTravel_Request"};

#pragma pack(push, 1)
struct StateWire {
    u8 gone = 0, level = 0, category = 0, reason = 0, creator = kNobody;
    u8 worn = 0;                     // nothing but its durability changed since the load: transfer.cpp does not save for that
    u8 growing = 0;                  // its builder's game still builds it, or his ladder still falls: a copy made now does the same
    u8 pad = 0;
    i32 materials[6]{};
    float durability = 0;
    float pos[3]{};
};
struct RoadWire { u8 done = 0; float condition = 0; };
#pragma pack(pop)
enum Field : unsigned { kRecordField, kStateField, kRopeField, kFields };
enum Ask : u8 { kBuilt = 1, kPaid, kRepaired, kRemoved, kHeard, kRoadDone, kLaid, kMended };
struct AskHead { u64 world = 0; u32 run = 0, seq = 0; };   // the world it was done in; which game says it, and its how manieth word: 0 needs no answer

struct Thing {                       // one row of the table, as known here
    bool has_state = false;
    StateWire st;
    Bytes record, rope;
    Bytes told_rope;                 // host: the course its builder named when he said that he built it
    u64 next_ms = 0;                 // not before: the next attempt to create or remove it
    u8 tries = 0;
    u64 wear_ms = 0;
    bool laid = false;               // a rope whose course in the table may be another than here
    u64 lay_ms = 0;                  // not before: he laid it himself, and the table is about to say so
    bool comes_back = false;         // taken away here only to be made again
    bool begun = false;              // the game was told to build that copy: it says of a new one that it is being built, and waits for the word
    u64 growing_ms = 0;              // host: since when there was no more word of one that is being built
    u64 grown_ms = 0;                // the copy here was made while it was being built: then; it is looked at once when both are done
};
struct Seen { StateWire st; u64 first_ms = 0, asked_ms = 0, paid_ms = 0, repaired_ms = 0, moved_ms = 0; u8 place[60]{}; bool held = false, early = false; u64 rope_ms = 0; Bytes rope_told; u32 level_checked = 0; };
struct Open { u32 seq, id; u8 what; Bytes data; };        // a guest's word the host has not confirmed
struct Note1 { u32 id; u8 what, category, reason, net; i32 m[6]; double pos[3]; u16 area; };

// ---- the detours
std::atomic<int> g_mode{0};          // 0 not in a session's world, 1 host, 2 guest
std::atomic<u32> g_mine_lo{0};       // this player's numbers start here
std::atomic<u32> g_loaded{0};        // saves loaded
std::atomic<i32> g_saved_count{0};   // the save's own counter: lower numbers are from the save
thread_local bool g_applying = false;
std::mutex g_mutex;
std::vector<Note1> g_notes;
std::vector<u32> g_saved_guest_ids;  // numbers of guests' ranges in the save just loaded: their objects come some frames later
u64 (*o_load)(u8*, u8*) = nullptr;
void (*o_add)(u8*, const i32*, u8) = nullptr;
void (*o_damage)(u8*, float, u8) = nullptr;
void (*o_remove)(u8*, u8, u8, u8) = nullptr;

u32 IdOf(const u8* o) { return At<u32>(o, 0x70); }
u8 CatOf(const u8* o) { return At<u8>(o, 0x28); }
u8 NetOf(const u8* o) { return At<u8>(o, 0x30); }
const double* PosOf(const u8* o) { return &At<double>(o, 0x130); }
bool Made(u32 id) { return id >= kFirstMade; }
u32 RangeOf(u32 id) { return (id - kFirstMade) / kRange; }
bool InMyRange(u32 id) { return Made(id) && RangeOf(id) == g_mine_lo / kRange; }
constexpr u8 kByCrater = 17;
// 1 dismantled, 2 decayed, 3 and 13 disasters, 6 and 19 destroyed, 17 a crater opened under it. Others are the game tidying up.
bool Meant(u8 reason, u8 net) { return reason == 1 || reason == 2 || reason == 3 || reason == 6 || reason == 13 || reason == kByCrater || reason == 19 || (reason == 0x12 && net == 1); }

// Host: a crater of the table reaches there, and none that does is open yet.
bool HeldClosed(u16 area, const double* pos) {
    std::vector<CraterWire> craters;
    CraterWire c;
    for (const session::Update& u : session::All(kCrater)) if (!u.data.empty() && Load(u.data[0], c)) craters.push_back(c);
    return TakenTooEarly(craters, area, pos);
}

void Push(const Note1& n) {
    std::lock_guard l(g_mutex);
    if (g_notes.size() < 4096) g_notes.push_back(n);
}
u64 OnLoad(u8* unset, u8* reader) {      // the game calls it without its first argument
    const u64 r = o_load(unset, reader);
    u8* mgr = Mgr ? *Mgr : nullptr;
    if (!mgr) return r;
    std::vector<u32> ids;
    {
        Srw l(mgr + 0x60, false);          // what the save holds waits here to be built
        u8** p = At<u8**>(mgr, 0x378);
        for (i32 i = 0; p && i < At<i32>(mgr, 0x370) && i < 20000; ++i)
            if (p[i]) if (const u32 id = At<u32>(p[i], 0x6C); id >= kFirstMade + kRange && id < 0x7FFFFFFF) ids.push_back(id);
    }
    { std::lock_guard l(g_mutex); g_saved_guest_ids.swap(ids); }
    g_saved_count = At<i32>(mgr, 0xB0);
    ++g_loaded;
    return r;
}
void OnAdd(u8* o, const i32* m, u8 silent) {
    if (g_mode == 2 && !g_applying && !silent) {      // silent: a mission's gift, every game gives it
        Note1 n{IdOf(o), kPaid, CatOf(o), 0, NetOf(o), {}, {}, At<u16>(o, 0x32)};
        std::memcpy(n.m, m, sizeof n.m);
        Push(n);
    }
    o_add(o, m, silent);
}
void OnDamage(u8* o, float delta, u8 reason) {
    if (g_mode == 2 && !g_applying && reason != 4 && (!Made(IdOf(o)) || NetOf(o) != 0)) return;    // 4: it destroys itself
    o_damage(o, delta, reason);
}
void OnRemove(u8* o, u8 reason, u8 b, u8 c) {
    if (g_mode && !g_applying) {
        const u32 id = IdOf(o);
        // A full list throws out the oldest own build. The save's builds are the host's: on a guest they stay.
        if (g_mode == 2 && reason == 0x12 && !InMyRange(id)) return;
        const double* p = PosOf(o);        // the object is gone when the note is read
        Push({id, kRemoved, CatOf(o), reason, NetOf(o), {}, {p[0], p[1], p[2]}, At<u16>(o, 0x32)});
    }
    o_remove(o, reason, b, c);
}

template <class R, class... A> R Virt(u8* o, unsigned off, A... a) { return reinterpret_cast<R (*)(u8*, A...)>(At<u8*>(At<u8*>(o, 0), off))(o, a...); }

// The course of a rope: how many points, whether this player has its end in his hand or it still falls, then 16 bytes for each point.
Bytes ReadRope(u8* o) {
    alignas(16) u8 b[1024]{};
    if (Virt<i32>(o, 0x138) != static_cast<i32>(kRope)) return {};
    Virt<void>(o, 0x128, static_cast<u8*>(b), static_cast<i32>(kRope));
    return Bytes(b, b + kRope);
}
bool Held(const Bytes& rope) { return !rope.empty() && At<float>(rope.data(), 4) != 0; }
bool SaneRope(const Bytes& rope) {
    if (rope.size() != kRope) return false;
    const float points = At<float>(rope.data(), 0);
    if (!(points >= 0 && points <= 30)) return false;
    for (std::size_t i = 0; i < static_cast<std::size_t>(points) * 4; ++i) { const float v = At<float>(rope.data(), 8 + i * 4); if (!std::isfinite(v) || std::fabs(v) > 1e6f) return false; }
    return true;
}
bool SameCourse(const Bytes& a, const Bytes& b) {
    if (a.size() != kRope || b.size() != kRope || At<float>(a.data(), 0) != At<float>(b.data(), 0)) return false;
    for (std::size_t i = 0; i < static_cast<std::size_t>(At<float>(a.data(), 0)); ++i) {
        for (std::size_t k = 0; k < 3; ++k) if (std::fabs(At<float>(a.data(), 8 + i * 16 + k * 4) - At<float>(b.data(), 8 + i * 16 + k * 4)) > 0.05f) return false;
    }
    return true;
}
// Everything the game's save keeps of it, without what is only true on this machine.
bool ReadRecord(u8* o, Bytes& rec, Bytes& rope) {
    alignas(16) u8 r[kRecord + 64]{};
    struct { i32 n = 0, cap = 0; void* p = nullptr; } users;
    Virt<void>(o, 0x118, static_cast<u8*>(r), static_cast<void*>(&users));
    FreeUsers(&users);
    std::memset(r + 0x50, 0, 24);                     // ContentID, locator
    std::memset(r + 0xA4, 0, 18);                     // the online service's id
    r[5] &= static_cast<u8>(~0x10);                   // "was visible": the other games find out by themselves
    r[2] = 2;                                         // somebody else's, for everybody but its builder
    rec.assign(r, r + kRecord);
    rope.clear();
    if (CatOf(o) == kRopeCat) rope = ReadRope(o);
    return true;
}
bool SaneRecord(const Bytes& rec, const Bytes& rope, u32 id) {
    if (rec.size() != kRecord || At<u32>(rec.data(), 12) != id || !Made(id)) return false;
    const u8 cat = rec[0];
    if (cat >= kCategories || cat == kShell || rec[1] > 10 || rec[2] != 2) return false;
    for (int i = 0; i < 3; ++i) { const double v = At<double>(rec.data(), 0x10 + i * 8u); if (!std::isfinite(v) || std::fabs(v) > 1e6) return false; }
    for (int i = 0; i < 9; ++i) { const float v = At<float>(rec.data(), 0x28 + i * 4u); if (!std::isfinite(v) || std::fabs(v) > 1000) return false; }
    return cat != kRopeCat || SaneRope(rope);
}
StateWire ReadState(u8* o) {
    StateWire s;
    s.level = At<u8>(o, 0x3F5);
    s.category = CatOf(o);
    std::memcpy(s.materials, o + 0x280, sizeof s.materials);
    s.durability = At<float>(o, 0x218);
    for (int i = 0; i < 3; ++i) s.pos[i] = static_cast<float>(PosOf(o)[i]);
    return s;
}
bool Wears(u8 cat) { return cat != kPaver && cat != kMonorail && cat != kMine && cat != kMineStation; }   // those count wear in their own way
bool DurabilityMoved(float a, float b) { return std::fabs(a - b) >= std::max(1.f, 0.02f * std::fabs(b)) || (a <= 0) != (b <= 0); }
bool SameThing(const u8* o, const StateWire& s) {
    const double p[3] = {s.pos[0], s.pos[1], s.pos[2]};
    return CatOf(o) == s.category && Dist(PosOf(o), p) < 3;
}

// A record of something that is still being built carries the flag that says nothing in another game ("was visible").
constexpr u8 kGrowing = 0x10;
// The game's own signs of it: a structure is printed, a ladder that was put down stands upright and falls over. A rope has an end in a hand: not here.
// A game that does not know of it would take what is half done for done, and never hear the end. So it is told only when all others have said that they do.
constexpr u16 kEvGrows = 235;
bool g_all_know = false;                       // game thread
bool Growing(const u8* o) {
    return CatOf(o) != kRopeCat && (At<u8>(o, 0x3B7) || (CatOf(o) == kLadder && !At<u8>(o, 0x4FC)));
}

class Structures : public Feature {
public:
    Structures() : Feature("structures", 41) {}
    void Types() override {
        TypeInfo t;
        t.fields = kFields;
        t.interval_ms = 250;
        t.priority = 0.8f;
        session::Define(kStructure, "structures", t);
        TypeInfo r;
        r.fields = 1;
        r.interval_ms = 1000;
        r.priority = 0.5f;
        session::Define(kRoad, "roads", r);
        session::OnEvent(kEvGrows, false, [this](PlayerId from, Reader& r) { r.U8(); if (r.ok()) knows_[from] = NowMs(); });
        session::OnEvent(kEvStructure, false, [this](PlayerId from, Reader& rd) {
            const std::size_t n = rd.left();
            const u8* p = rd.Take(n);
            if (session::Host()) { if (n && n <= 4096 && inbox_.size() < 4096) inbox_.push_back({from, Bytes(p, p + n)}); }
            else if (from == kHost && n) Heard(Bytes(p, p + n));
        });
    }
    void Setup() override {
        other_map_ = g_set.on("structures.other_map", false);
        const bool all = hook::Install(LoadSave, &OnLoad, &o_load) & hook::Install(AddMaterials, &OnAdd, &o_add) & hook::Install(AddDamage, &OnDamage, &o_damage) &
                         hook::Install(RemoveInternal, &OnRemove, &o_remove);
        ready_ = all;
        if (!all) { state = FeatureState::failed; Note("a hook is missing: structures stay as each game has them"); }
        else if (!LayCourse) Note("a rope that somebody lays is seen once it lies: " + bind::Missing("rope_course").front() + " was not found in this game version");
    }
    void Stopped() override { g_mode = 0; }
    void SessionStart() override {
        inbox_.clear();
        if (session::Host()) {     // the table is this game's: a new session gets it again
            seen_.clear();
            for (auto& [id, t] : table_) Write(id, t);
            for (auto& [k, r] : roads_) WriteRoad(k, r);
            return;
        }
        table_.clear();
        order_.clear();
        roads_.clear();
        for (const session::Update& u : session::All(kStructure)) Take(u);
        for (const session::Update& u : session::All(kRoad)) TakeRoad(u);
        for (const Open& o : open_) session::Send(kHost, kEvStructure, o.data);
    }

    void Before(float) override {
        if (!ready_) return;
        if (loaded_ != g_loaded) Loaded();
        if (const u64 t = NowMs(); t >= knows_ms_) {
            knows_ms_ = t + 5000;
            static const bool wanted = g_set.on("structures.grow", true);
            if (wanted && Acting()) session::Send(kEverybody, kEvGrows, Bytes{1});
            g_all_know = wanted && Acting();
            for (const PlayerId p : session::Players()) if (const auto i = knows_.find(p); p != session::Self() && (i == knows_.end() || t - i->second > 20000)) g_all_know = false;
        }
        if (!session::Host()) {
            for (const session::Update& u : session::Updates(kStructure)) Take(u);
            for (const session::Update& u : session::Updates(kRoad)) TakeRoad(u);
        }
        u8* m = Mgr ? *Mgr : nullptr;
        if (!Acting() || !m) {
            // A guest whose line is down still stands in the session's world: what is done there now is told when it is back.
            if (GuestSide() && m && g_world.in && transfer::World() && g_mine_lo) { g_mode = 2; return; }
            g_mode = 0;
            settled_since_ = 0;
            settled_ = false;
            return;
        }
        g_mode = session::Host() ? 1 : 2;
        g_mine_lo = session::Self() * kRange;
        const u64 now = NowMs();
        if (session::Guest()) KeepNumbers(m);              // before this player can build anything
        if (serial_ != g_world.serial) {                   // another area, or the same one again: what failed before may work now
            serial_ = g_world.serial;
            for (auto& [id, t] : table_) t.tries = 0, t.next_ms = 0;
        }
        if (!settled_) {                                   // until what the save holds is built; later builds do not stop the others
            if (Pending(m)) settled_since_ = 0;
            else if (!settled_since_) settled_since_ = now;
            if (!settled_since_ || now - settled_since_ < 2000) return;
            settled_ = true;
        }
        for (auto& [from, b] : inbox_) Guarded("structure request", [&] { Hear(m, from, b); });
        inbox_.clear();
        Reconcile(m, now);
    }

    void After(float) override {
        if (!ready_) return;
        std::vector<Note1> notes;
        { std::lock_guard l(g_mutex); notes.swap(g_notes); }
        u8* m = Mgr ? *Mgr : nullptr;
        if (!m || !g_mode) return;
        const u64 now = NowMs();
        for (const Note1& n : notes) Local(n, now);
        if (!Acting() || !settled_) return;
        Census(m, now);
        if (now >= next_roads_) { next_roads_ = now + 2000; CensusRoads(now); }
    }

    std::string Command(const std::vector<std::string>& a) override {
        const std::string c = a.empty() ? "state" : a[0];
        u8* m = Mgr ? *Mgr : nullptr;
        if (!m || !g_world.in) return Fail("no world");
        const u32 id = a.size() > 1 ? static_cast<u32>(std::strtoul(a[1].c_str(), nullptr, 10)) : 0;
        if (c == "state" || c == "hash") return Ok(State(m, c == "state"));
        if (c == "near" || c == "list") return Ok("\"near\":" + Near(m, a.size() > 1 ? std::strtoul(a[1].c_str(), nullptr, 10) : 20));
        if (c == "table") {
            std::string s;
            for (const u32 k : order_) {
                const Thing& t = table_[k];
                s += (s.empty() ? "" : ",") + Json().Int("id", k).Str("kind", Name(t.st.category)).Bool("gone", t.st.gone).Int("level", t.st.level).Num("durability", t.st.durability, 0)
                    .Int("by", t.st.creator == kNobody ? -1 : t.st.creator).Bool("record", !t.record.empty()).Bool("here", FindById(m, k) != nullptr).Int("tries", t.tries).Object();
            }
            return Ok("\"table\":[" + s + "]");
        }
        if (c == "roads") return Ok(RoadState());
        if (c == "road") return RoadCommand(a, id);
        if (c == "pavers") {                      // pavers [n]: the nearest ones of this area, for finished sections and others
            std::vector<u8*> v = Objects(m, 0, ~0u);
            std::erase_if(v, [](const u8* o) { return CatOf(o) != kPaver && CatOf(o) != kMonorail; });
            std::sort(v.begin(), v.end(), [](u8* x, u8* y) { return Way(x) < Way(y); });
            if (v.size() > (id ? id : 20)) v.resize(id ? id : 20);
            return Ok("\"pavers\":" + JsonList(v, [&](u8* o) { return '{' + Show(o) + '}'; }));
        }
        if (c == "build") {                       // build <kind|number> [metres ahead]: what the game does for a finished build
            int cat = -1;
            for (unsigned i = 0; a.size() > 1 && i < kCategories; ++i) if (a[1] == kNames[i] || a[1] == std::to_string(i)) cat = static_cast<int>(i);
            if (cat < 0 || cat == kShell || cat == kRopeCat) return Fail("build <kind> [metres]; not shell or rope: those need more than a place");
            alignas(16) u8 at[64];
            std::memcpy(at, g_world.entity + 0xE8, 64);
            const double d = a.size() > 2 ? std::atof(a[2].c_str()) : 6;
            for (int i = 0; i < 3; ++i) At<double>(at, i * 8u) += d * At<float>(at, 24 + 12 + i * 4u);
            u8* desc = CreateDescriptor(m, static_cast<u8>(cat));
            if (!desc) return Fail("the game makes no descriptor for it");
            InitDescriptor(desc, at, 1, -1);
            const u32 made = At<u32>(desc, 0x6C);
            RequestCreate(m, desc);
            return Ok(Json().Int("id", made).Str("kind", Name(static_cast<u8>(cat))).Fields());
        }
        if (c == "stations") {                    // stations [area]: where one can travel to
            std::vector<u8*> v = Stations(m);
            if (id) std::erase_if(v, [id](const u8* o) { return At<u16>(o, 0x32) != id; });
            if (v.size() > 40) v.resize(40);
            return Ok("\"stations\":" + JsonList(v, [&](u8* o) { return '{' + Show(o) + '}'; }));
        }
        u8* o = id ? FindById(m, id) : nullptr;
        if (c == "travel") return Travel(m, o);
        if (c == "pay" || c == "repair" || c == "damage" || c == "remove" || c == "show" || c == "copy") {
            if (!o) return Fail("no structure with this number here");
            if (c == "copy") {                    // copy <id> [metres east]: one of this player's own like it, a rope or a ladder with its length and course
                Thing t;
                if (!ReadRecord(o, t.record, t.rope)) return Fail("cannot be copied");
                t.st = ReadState(o);
                t.st.creator = session::Self();
                const u32 made = static_cast<u32>(At<i32>(m, 0xB0)++) + kFirstMade;
                At<u32>(t.record.data(), 12) = made;
                At<double>(t.record.data(), 0x10) += a.size() > 2 ? std::atof(a[2].c_str()) : 3;
                t.record[2] = 1;
                Make(m, made, t);
                return Ok(Json().Int("id", made).Str("kind", Name(t.st.category)).Fields());
            }
            if (c == "pay") {                     // pay <id> <six amounts>: what the terminal does
                i32 v[6]{};
                for (std::size_t i = 0; i < 6; ++i) v[i] = a.size() > 2 + i ? std::clamp(std::atoi(a[2 + i].c_str()), 0, 100000) : 0;
                AddMaterials(o, v, 0);
                MarkMaterials(o);
            } else if (c == "repair") Virt<void>(o, 0xA0, a.size() > 2 ? std::strtof(a[2].c_str(), nullptr) : 1e6f);
            else if (c == "damage") AddDamage(o, -std::fabs(a.size() > 2 ? std::strtof(a[2].c_str(), nullptr) : 100.f), 1);
            else if (c == "remove") Virt<void>(o, 0x20, u8{1}, u8{1}, u8{1});
            return Ok(Show(o));
        }
        return Fail("state | hash | near [n] | table | roads | road <id> [wear <n> | mend <n> | destroy | done] | pavers [n] | show <id> | build <kind> [metres] | pay <id> <6 amounts> | repair <id> [amount] | damage <id> [amount] | remove <id> | copy <id> [metres] | stations [area] | travel <id>");
    }

private:
    // Waiting to be built: requests, and entities whose spawn is ready. (Not +0x380, the online service's: those may wait for their cell.)
    static i32 Pending(u8* m) { return At<i32>(m, 0x370) + At<i32>(m, 0x740); }
    static const char* Name(u8 cat) { return cat < kCategories ? kNames[cat] : "?"; }

    // ---- the table
    void Take(const session::Update& u) {
        const u32 id = static_cast<u32>(u.id());
        if (u.removed) { table_.erase(id); std::erase(order_, id); return; }
        if (u.data.size() != kFields) return;
        const auto [it, fresh] = table_.try_emplace(id);
        if (fresh) order_.push_back(id);
        Thing& t = it->second;
        StateWire s;
        if (Load(u.data[kStateField], s) && std::isfinite(s.durability)) { if (s.gone != t.st.gone) t.next_ms = 0; t.st = s; t.has_state = true; }
        if (!u.data[kRecordField].empty() && SaneRecord(u.data[kRecordField], u.data[kRopeField], id)) {
            if (t.rope != u.data[kRopeField]) t.laid = true, t.lay_ms = 0;
            t.record = u.data[kRecordField];
            t.rope = u.data[kRopeField];
        }
    }
    void Write(u32 id, Thing& t) {
        const ObjKey key = MakeKey(kStructure, id);
        session::Create(key);
        if (!t.record.empty()) session::Set(key, kRecordField, t.record);
        if (!t.rope.empty()) session::Set(key, kRopeField, t.rope);
        session::Put(key, kStateField, t.st);
        t.has_state = true;
    }
    Thing& Row(u32 id) {
        const auto [it, fresh] = table_.try_emplace(id);
        if (fresh) order_.push_back(id);
        return it->second;
    }
    void Loaded() {
        loaded_ = g_loaded;
        { std::lock_guard l(g_mutex); g_notes.clear(); }
        inbox_.clear();
        open_.clear();
        seen_.clear();
        road_seen_.clear();
        road_wrong_.clear();
        road_told_.clear();
        settled_since_ = 0;
        settled_ = false;
        cursor_ = 0;
        if (GuestSide()) { for (auto& [id, t] : table_) t.tries = 0, t.next_ms = 0; return; }
        // The host's own save came in: it is the new truth, and everybody gets it as a whole.
        for (const u32 id : order_) session::Remove(MakeKey(kStructure, id));
        for (auto& [k, r] : roads_) session::Remove(MakeKey(kRoad, k));
        table_.clear();
        order_.clear();
        roads_.clear();
    }
    static bool GuestSide() { return session::GuestRole(); }

    // A guest's new numbers come from its own range, above everything that is there already.
    void KeepNumbers(u8* m) {
        const i32 lo = static_cast<i32>(g_mine_lo.load()), n = At<i32>(m, 0xB0);
        if (n >= lo && n < lo + static_cast<i32>(kRange)) return;
        i32 next = lo;
        auto see = [&](u32 id) { if (InMyRange(id)) next = std::max(next, static_cast<i32>(id - kFirstMade) + 1); };
        for (const u32 id : order_) see(id);
        for (u8* o : Objects(m, 0, ~0u)) see(IdOf(o));
        { std::lock_guard l(g_mutex); for (const u32 id : g_saved_guest_ids) see(id); }
        At<i32>(m, 0xB0) = next;
        Log("structures: new numbers from %d", next + static_cast<i32>(kFirstMade));
    }
    static std::vector<u8*> Objects(u8* m, u32 from, u32 count) {
        Srw l(m + 0x60, false);
        const u32 n = At<u32>(m, 0xB8);
        u8** p = At<u8**>(m, 0xC0);
        std::vector<u8*> v;
        if (p && n < 20000) for (u32 i = from; i < n && i - from < count; ++i) if (p[i]) v.push_back(p[i]);
        return v;
    }

    // ---- others' changes to this game
    void Reconcile(u8* m, u64 now) {
        const std::size_t n = std::min<std::size_t>(order_.size(), 48);
        int made = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (row_ >= order_.size()) row_ = 0;
            const u32 id = order_[row_++];
            Thing& t = table_[id];
            if (!t.has_state) continue;
            u8* o = FindById(m, id);
            if (o && At<u8>(o, 0x3CC)) continue;          // on its way out
            if (t.st.growing && !t.st.gone && session::Host()) Unfinished(o, id, t, now);
            if (t.st.gone) {
                if (!o || now < t.next_ms || !SameThing(o, t.st)) continue;
                t.next_ms = now + 3000;
                g_applying = true;
                Guarded("remove structure", [&] { Virt<void>(o, 0x20, u8{1}, u8{1}, u8{0}); });
                g_applying = false;
                ++counters["removed_here"];
            } else if (!o) {
                if (Waits(id)) continue;                        // taken down here, and the host has not said yes yet
                if (t.record.empty()) { ++missing_; continue; }
                if (now < t.next_ms || t.tries >= 4 || made >= 4) continue;
                t.next_ms = now + 60000 * ++t.tries;            // long: far away the game takes its time, and a second request is a second one
                ++made;
                Make(m, id, t);
            } else {
                if (t.tries && now > t.next_ms + 600000) t.tries = 0;      // it stood for a long time: should it get lost, it is made again
                if (t.st.growing && t.st.creator == session::Self() && NetOf(o) == 1) continue;      // he has it in his hands: what the table says of it is older. Not so a copy made from the table
                if (t.laid && now >= t.lay_ms && LayAgain(m, o, id, t)) continue;
                if (t.grown_ms && Settle(o, id, t, now)) continue;
                if (t.grown_ms && Growing(o)) continue;                    // a word about its state would end the building at once
                if (session::Guest()) Apply(o, id, t, now);
            }
        }
    }
    // Host: nobody will say any more that it is done. The record is of its first moment, so it is taken anew from the copy here, if that has come to rest.
    void Unfinished(u8* o, u32 id, Thing& t, u64 now) {
        if (!t.growing_ms) t.growing_ms = now;
        const std::vector<PlayerId> here = session::Players();
        if (!LeftUnfinished(std::find(here.begin(), here.end(), t.st.creator) != here.end(), !o || Growing(o), now - t.growing_ms)) return;
        Bytes rec, rope;
        if (o && CatOf(o) == t.st.category && CatOf(o) != kRopeCat && !Growing(o) && ReadRecord(o, rec, rope) && SaneRecord(rec, rope, id)) { t.record = rec; Done(t, rec); }
        t.st.growing = 0;
        t.growing_ms = 0;
        Write(id, t);
        ++counters["left_unfinished"];
    }
    // Somebody used a rope and let go of it somewhere else. The game lays a rope only when it makes one: this copy goes and comes back from its record.
    bool LayAgain(u8* m, u8* o, u32 id, Thing& t) {
        if (Waits(id) || t.record.empty()) return false;
        // The table came from another game, and what it calls a rope may be something else here: its course must not be written into that.
        if (CatOf(o) != kRopeCat || t.record[0] != kRopeCat || !SaneRope(t.rope)) { t.laid = false; return false; }
        if (t.st.growing && (!t.grown_ms || !LayCourse)) return false;      // laid far away from here, or it cannot follow: as it lies in the end is enough
        const Bytes here = ReadRope(o);
        if (LayCourse && t.grown_ms && At<u8*>(o, 0x430)) {                     // a friend is laying it: it follows him where it is
            if (g_world.player && At<i32>(g_world.player, 0x290 + 0x200) == 11 && Dist(PosOf(o), g_world.pos) < 60) return false;      // this player is on a rope
            t.laid = false;
            if (!SameCourse(here, t.rope) && !Guarded("lay a rope in place", [&] { Follow(m, o, t); })) { ++counters["lay_faults"]; t.grown_ms = 0; }
            return false;
        }
        const auto s = seen_.find(id);
        if (Held(here) || (s != seen_.end() && s->second.held)) return false;      // he has it in his hand, or let go just now: what counts is where he lets go
        t.laid = false;
        if (SameCourse(here, t.rope)) return false;
        t.comes_back = true;                               // one with an entity goes by a message, after this call
        g_applying = true;
        Guarded("lay a rope again", [&] { Virt<void>(o, 0x20, u8{1}, u8{1}, u8{0}); });
        g_applying = false;
        t.next_ms = 0;
        t.tries = 0;
        ++counters["laid_again"];
        return true;
    }
    // The record and course for the game's own way of making a rope. While it is being laid it lies still here, from point to point, in nobody's hand.
    static u8* RopeRequest(u8* m, u8* r, const Thing& t) {
        if (t.st.growing) r[0x164] = r[0x165] = 1, r[0x166] = 0;
        u8* d = FromRecord(m, r);
        if (!d) return nullptr;
        alignas(16) u8 b[1024]{};
        std::memcpy(b, t.rope.data(), kRope);
        if (t.st.growing) At<float>(b, 4) = 0;
        Virt<void>(d, 0x10, static_cast<u8*>(b));
        return d;
    }
    // Another course for a rope that is there. Its object takes it from a request when it is made (0x1412eb420) and lays itself when it gets its entity
    // (0x1412ec2e2): the same two steps once more. The second sets the joints it has to other places, and makes none.
    void Follow(u8* m, u8* o, const Thing& t) {
        alignas(16) u8 r[kRecord + 64]{};
        std::memcpy(r, t.record.data(), kRecord);
        u8* d = RopeRequest(m, r, t);
        if (!d) return;
        const u8* from = d + 0x330;
        u8* to = o + 0x460;
        const i32 points = std::clamp(At<i32>(from, 0x3C0), 0, 30);
        std::memcpy(to, from, static_cast<std::size_t>(points) * 0x20);
        At<i32>(to, 0x3C0) = points;
        At<u32>(to, 0x3D0) = At<u32>(from, 0x3D0);
        std::memcpy(to + 0x3E0, from + 0x3E0, 0x3C);
        const float length = At<float>(d, 0x328);
        Virt<void>(d, 0, 1);                                // the request goes as the game lets it go
        u8* rope = At<u8*>(At<u8*>(o, 0x430), 0x310);
        u8* sim = rope ? rope - 0x20 : nullptr;
        if (!sim || !At<u8>(o, 0x89E) || At<u8*>(sim, 0xF8) != to) return;      // not in the world yet: it lays itself then
        if (length > 0 && length < 200) At<float>(o, 0x898) = At<float>(sim, 0xAC) = At<float>(sim, 0xB0) = length;
        LayCourse(sim, 0, 1, 1, 0);
        ++counters["ropes_followed"];
    }
    // A copy that was built along with the original has its own fall behind it. True: it came to lie elsewhere, or never got done, and is made again.
    bool Settle(u8* o, u32 id, Thing& t, u64 now) {
        if (!t.begun && At<u8>(o, 0x3B7) && At<u8>(o, 0x34) == 3 && At<u8*>(o, 0x38)) {       // it has its entity
            t.begun = true;
            Guarded("build along", [&] { Virt<void>(o, 0x238, static_cast<i32>(std::max<u8>(At<u8>(o, 0x3F5), 1)), u8{0}, u8{1}); });
            ++counters["built_along"];
        }
        if (t.st.growing && now - t.grown_ms < 120000) return false;
        if (Growing(o) && now - t.grown_ms < 90000) return false;              // a shelter takes 13 s
        t.grown_ms = 0;
        if (Waits(id) || t.record.empty()) return false;
        if (!Growing(o) && SamePlace(PosOf(o), &At<float>(o, 0x148), &At<double>(t.record.data(), 0x10), &At<float>(t.record.data(), 0x28))) return false;
        if (std::exchange(t.st.growing, u8{0}) && session::Host()) Write(id, t);
        t.comes_back = true;
        g_applying = true;
        Guarded("put a structure right", [&] { Virt<void>(o, 0x20, u8{1}, u8{1}, u8{0}); });
        g_applying = false;
        t.next_ms = 0;
        t.tries = 0;
        ++counters["put_right"];
        return true;
    }
    void Make(u8* m, u32 id, Thing& t) {
        t.comes_back = false;
        alignas(16) u8 r[kRecord + 64]{};
        std::memcpy(r, t.record.data(), kRecord);
        std::memset(r + 0x50, 0, 24);                      // what ReadRecord leaves out: nobody else's say either
        std::memset(r + 0xA4, 0, 18);
        r[1] = std::min<u8>(t.st.level, 10);               // as it is by now, not as it was built
        if (r[0] == kRopeCat && t.st.creator == session::Self()) r[2] = 1;      // his own stays his own
        std::memcpy(r + 0x84, t.st.materials, sizeof t.st.materials);
        if (Wears(r[0])) At<float>(r, 0x68) = t.st.durability;
        u8* d = r[0] == kRopeCat ? RopeRequest(m, r, t) : FromRecord(m, r);
        if (!d) { ++counters["create_refused"]; return; }
        // Somebody near sees it grow.
        t.grown_ms = 0;
        const double at[3] = {t.st.pos[0], t.st.pos[1], t.st.pos[2]};
        if (t.st.growing && g_set.on("structures.grow", true) && At<u16>(r, 6) == g_world.area && Dist(at, g_world.pos) < 200) {
            if (r[0] == kRopeCat) t.laid = false;
            else At<u8>(d, r[0] == kLadder ? 0x32A : 0x94) = r[0] != kLadder;     // not landed yet; being built
            t.grown_ms = NowMs();
            t.begun = false;
            ++counters["grown_here"];
        } else if (t.st.growing && r[0] == kLadder) At<u8>(d, 0x32A) = 1;      // told in the middle of its fall: here it has landed
        RequestCreate(m, d);
        ++counters["created_here"];
        Log("structures: %s %u of player %u", Name(r[0]), id, t.st.creator);
    }
    void Apply(u8* o, u32 id, Thing& t, u64 now) {
        if (!SameThing(o, t.st)) { ++counters["mismatch"]; return; }
        if (Waits(id)) return;                             // the table does not know yet what was done here
        Seen& s = seen_[id];
        if (std::memcmp(o + 0x280, t.st.materials, sizeof t.st.materials) != 0) {
            // What this player paid a moment ago is on its way to the host.
            if (now - s.paid_ms > 4000) {
                { Srw l(o + 0x380, true); std::memcpy(o + 0x280, t.st.materials, sizeof t.st.materials); }
                MarkMaterials(o);
                ++counters["materials_applied"];
            }
        } else if (At<u8>(o, 0x3F5) != t.st.level && now - t.wear_ms > 10000) { t.wear_ms = now; MarkMaterials(o); ++counters["level_nudged"]; }
        if (Repaired(o, id, s, now)) return;               // before the host's word undoes it
        const float d = At<float>(o, 0x218);
        if (Wears(t.st.category) && DurabilityMoved(d, t.st.durability) && now - s.repaired_ms > 3000 && now - s.asked_ms > 2000) {
            s.asked_ms = now;
            Virt<void>(o, 0xD8, t.st.durability);
            s.st.durability = At<float>(o, 0x218);
            ++counters["durability_applied"];
        }
    }

    // ---- this game's changes to the others
    bool Waits(u32 id) const { return std::any_of(open_.begin(), open_.end(), [id](const Open& o) { return o.id == id; }); }
    template <class F> void Say(u8 what, u32 id, F more) {
        const AskHead h{transfer::World(), run_, what == kBuilt ? 0 : ++said_};
        Bytes b;
        Writer w(b);
        w.Raw(&h, sizeof h); w.U8(what); w.U32(id);
        more(w);
        if (h.seq && open_.size() < 1024) open_.push_back({h.seq, id, what, b});
        session::Send(kHost, kEvStructure, std::move(b));
    }
    void Heard(const Bytes& b) {
        Reader r(b);
        const u8 what = r.U8();
        const u32 run = r.U32(), seq = r.U32();
        if (!r.done() || what != kHeard || run != run_) return;
        const u64 now = NowMs();
        for (; !open_.empty() && open_.front().seq <= seq; open_.pop_front()) {     // the table follows in a moment
            const Open& o = open_.front();
            if (o.what == kPaid) seen_[o.id].paid_ms = now;
            else if (o.what == kRepaired) seen_[o.id].repaired_ms = now;
            else if (o.what == kRoadDone || o.what == kMended) road_told_[o.id] = now;
            else if (const auto row = table_.find(o.id); row != table_.end()) (o.what == kLaid ? row->second.lay_ms : row->second.next_ms) = now + 10000;
        }
    }
    void Local(const Note1& n, u64 now) {
        const bool host = session::Host();
        if (n.what == kPaid) {
            if (host) return;                              // the census sees it
            Say(kPaid, n.id, [&](Writer& w) { w.U8(n.category); w.Raw(n.m, sizeof n.m); });
            ++counters["paid_told"];
            return;
        }
        seen_.erase(n.id);
        const auto row = table_.find(n.id);
        if (row != table_.end() && (row->second.st.gone || row->second.comes_back)) return;
        if (!Made(n.id) || n.net == 0 || n.category == kShell) return;
        if (!Meant(n.reason, n.net) || (host && n.reason == kByCrater && HeldClosed(n.area, n.pos))) {
            if (row != table_.end()) row->second.next_ms = now + 30000;     // lost only here: made again later
            ++counters[Fmt("tidied_reason_%u", n.reason)];
            return;
        }
        if (host) { Gone(n.id, n.category, n.reason, n.pos); return; }
        Say(kRemoved, n.id, [&](Writer& w) { w.U8(n.category); w.U8(n.reason); });
        ++counters["removed_told"];
    }
    void Gone(u32 id, u8 category, u8 reason, const double* pos) {
        Thing& t = Row(id);
        t.st.gone = 1;
        t.st.category = category;
        t.st.reason = reason;
        if (pos) for (int i = 0; i < 3; ++i) t.st.pos[i] = static_cast<float>(pos[i]);      // the others remove only what stands there
        t.next_ms = 0;
        Write(id, t);
        ++counters["gone"];
    }
    // Host: it stands, but a guest's game took it away. With its record in the table that game makes it again.
    void GiveBack(u8* o, u32 id) {
        Thing& t = Row(id);
        const u8 creator = t.st.creator;
        if (t.record.empty() && (!ReadRecord(o, t.record, t.rope) || !SaneRecord(t.record, t.rope, id))) { t.record.clear(); t.rope.clear(); }
        t.st = ReadState(o);
        t.st.creator = creator;
        Write(id, t);
        ++counters["given_back"];
    }
    // Host: what a guest's player did.
    void Hear(u8* m, PlayerId from, const Bytes& b) {
        Reader r(b);
        const AskHead h = r.Pod<AskHead>();
        const u8 what = r.U8();
        const u32 id = r.U32();
        if (!r.ok()) { ++counters["bad_request"]; return; }
        if (h.world != transfer::World()) { ++counters["of_another_world"]; return; }     // he gets this one in a moment
        if (h.seq) {
            Bytes a;
            Writer w(a);
            w.U8(kHeard); w.U32(h.run); w.U32(h.seq);
            session::Send(from, kEvStructure, std::move(a));
            u32& last = heard_[h.run];
            if (h.seq <= last) { ++counters["said_twice"]; return; }
            last = h.seq;
        }
        if (what == kBuilt) {
            const Bytes rec = r.Blob(kRecord), rope = r.Blob(kRope);
            if (!r.done() || !SaneRecord(rec, rope, id) || RangeOf(id) == 0) { ++counters["bad_request"]; return; }
            if (const auto row = table_.find(id); row != table_.end()) {
                // Said again, for he has not seen the row yet. Meanwhile he may have laid his rope elsewhere.
                Thing& t = row->second;
                if (t.st.growing && t.st.creator == from && !t.st.gone && rec[0] == kRopeCat && t.st.category == kRopeCat && rec[5] & kGrowing) {      // he goes on laying it
                    t.record = rec;
                    t.record[5] &= static_cast<u8>(~kGrowing);
                    t.rope = t.told_rope = rope;
                    t.laid = true;
                    Write(id, t);
                    return;
                }
                if (t.st.growing && t.st.creator == from && !t.st.gone && rec[0] == t.st.category && !(rec[5] & kGrowing)) {       // now it is done
                    t.record = rec;
                    Done(t, rec);
                }
                if (rec[0] == kRopeCat && t.st.category == kRopeCat && t.st.creator == from && !t.st.gone && t.told_rope != rope) { t.told_rope = t.rope = rope; t.laid = true; t.growing_ms = 0; ++counters["laid_by_guests"]; }
                Write(id, t);
                return;
            }
            u8* here = FindById(m, id);                        // it came with the save: a row all the same, or the guest asks forever
            if (here && CatOf(here) != rec[0]) { ++counters["bad_request"]; return; }
            // This one is made here, and is in the save then. He says it again until it has a row.
            if (!here && !built_.try_emplace(from, 200, 0.5).first->second.Take(static_cast<double>(NowMs()))) { ++counters["too_many"]; return; }
            Thing& t = Row(id);
            t.record = rec;
            t.rope = t.told_rope = rope;
            t.st.level = rec[1];
            t.st.category = rec[0];
            t.st.creator = from;
            std::memcpy(t.st.materials, rec.data() + 0x84, sizeof t.st.materials);
            t.st.durability = At<float>(rec.data(), 0x68);
            for (int i = 0; i < 3; ++i) t.st.pos[i] = static_cast<float>(At<double>(rec.data(), 0x10 + i * 8u));
            if (here) { t.st = ReadState(here); t.st.creator = from; }
            else if (rec[5] & kGrowing) { t.st.growing = 1; t.record[5] &= static_cast<u8>(~kGrowing); t.next_ms = 0; }
            Write(id, t);
            ++counters["built_by_guests"];
            return;
        }
        if (what == kRoadDone || what == kMended) {
            const u64 k = r.U64();
            const float by = what == kMended ? r.F32() : 0;
            const std::vector<Section> all = Sections();
            const auto s = std::find_if(all.begin(), all.end(), [k](const Section& x) { return x.key == k; });
            if (!r.done() || !std::isfinite(by) || by < 0 || s == all.end()) { ++counters["bad_request"]; return; }
            const auto row = roads_.find(k);
            const bool done = s->now.done || (row != roads_.end() && row->second.done);
            if (what == kRoadDone ? done : !done) return;          // done twice; or it is gone here, and he hears so
            // In the area where the host is not it is only done in the table until his game has it, too.
            const float condition = what == kRoadDone ? kFullTrack : Mended(s->now.done ? s->now.condition : row->second.condition, by);
            if (s->now.done) SetWear(*s, condition);
            road_seen_[k] = {s->now.done, condition};
            PutRoad(k, {true, condition});
            ++counters[what == kRoadDone ? "roads_by_guests" : "mended_by_guests"];
            return;
        }
        if (what == kLaid) {
            const Bytes rope = r.Blob(kRope);
            // It may be away here for a moment, to be made again with the course before this one: the row knows it then.
            u8* here = FindById(m, id);
            const auto row = table_.find(id);
            if (!r.done() || !SaneRope(rope) || Held(rope) || (here ? CatOf(here) != kRopeCat : row == table_.end() || row->second.record.empty() || row->second.st.category != kRopeCat)) {
                ++counters["bad_request"];
                return;
            }
            if (Lay(here, id, rope)) { table_[id].laid = true; ++counters["laid_by_guests"]; }
            return;
        }
        const u8 category = r.U8();
        u8* o = FindById(m, id);
        const auto row = table_.find(id);
        const bool known = o ? CatOf(o) == category : row != table_.end() && row->second.st.category == category;
        if (!known || !r.ok()) { ++counters["bad_request"]; return; }
        if (what == kRemoved) {
            const u8 reason = r.U8();
            if (r.done() && Made(id) && o && reason == kByCrater && HeldClosed(At<u16>(o, 0x32), PosOf(o))) { GiveBack(o, id); return; }
            if (r.done() && Made(id) && (row == table_.end() || !row->second.st.gone)) Gone(id, category, reason, o ? PosOf(o) : nullptr);
        } else if (what == kPaid) {
            i32 v[6];
            for (i32& x : v) x = r.Pod<i32>();
            if (!r.done() || !o || std::any_of(v, v + 6, [](i32 x) { return x < 0 || x > 1000000; })) { ++counters["bad_request"]; return; }
            g_applying = true;
            o_add(o, v, 1);
            g_applying = false;
            MarkMaterials(o);
            ++counters["paid_by_guests"];
        } else if (what == kRepaired) {
            const float d = r.F32();
            if (!r.done() || !o || !std::isfinite(d) || !Wears(category)) return;
            if (d > At<float>(o, 0x218)) Virt<void>(o, 0xD8, d);
            ++counters["repaired_by_guests"];
        }
    }

    void Census(u8* m, u64 now) {
        const u32 count = At<u32>(m, 0xB8), chunk = count / 30 + 1;      // everything about twice a second
        if (cursor_ >= count) { cursor_ = 0; missing_shown_ = missing_; missing_ = 0; }
        const auto look = [&](u8* o) { if (!At<u8>(o, 0x3CC) && CatOf(o) != kShell) { Levels(o); session::Host() ? LookHost(o, now) : LookGuest(o, now); } };
        for (u8* o : Objects(m, cursor_, chunk)) look(o);
        cursor_ += chunk;
        // What was just begun is at the end of the list, and a ladder falls within a second.
        if (count > 4 && cursor_ < count - 4) for (u8* o : Objects(m, count - 4, 4)) if (Made(IdOf(o)) && NetOf(o) == 1 && g_all_know && Growing(o)) look(o);
    }
    // Host: another course for a rope that is known, or that came with the save and has no row or record yet. o: nullptr while it is away here.
    bool Lay(u8* o, u32 id, const Bytes& rope) {
        const auto row = table_.find(id);
        if (row != table_.end() && row->second.st.gone) return false;
        Bytes rec, old;
        if ((row == table_.end() || row->second.record.empty()) && (!o || !ReadRecord(o, rec, old) || !SaneRecord(rec, rope, id))) return false;
        Thing& t = Row(id);
        // The table does not say whose the save's ropes are, but the object here does: this player's own is made again as his own.
        const u8 creator = CreatorOf(t.has_state ? t.st.creator : kNobody, o && NetOf(o) == 1, session::Self());
        if (!rec.empty()) { t.record = rec; t.st = ReadState(o); }
        t.st.creator = creator;
        t.rope = rope;
        Write(id, t);
        return true;
    }
    // A rope this player had in his hand and let go: from now on it lies like this for all.
    void LookRope(u8* o, u32 id, Seen& s) {
        const Bytes rope = ReadRope(o);
        if (Held(rope)) { s.held = true; return; }
        if (!s.held) return;
        s.held = false;
        if (!SaneRope(rope)) return;
        if (session::Host()) Lay(o, id, rope);
        else Say(kLaid, id, [&](Writer& w) { w.Blob(rope); });
        ++counters["laid_here"];
    }
    // A rope this player is laying, or that still falls: how it lies now, twice a second. False: nothing new.
    static bool Laying(u8* o, Seen& s, u64 now, Bytes& rec, Bytes& rope) {
        if (!g_all_know || CatOf(o) != kRopeCat || now - s.rope_ms < 500) return false;
        rope = ReadRope(o);
        if (!Held(rope) || !SaneRope(rope) || At<float>(rope.data(), 0) < 2 || SameCourse(rope, s.rope_told)) return false;
        if (!ReadRecord(o, rec, rope) || !SaneRecord(rec, rope, IdOf(o))) return false;
        s.rope_ms = now;
        s.rope_told = rope;
        s.held = s.early = true;
        return true;
    }
    // Built, and at rest: a ladder put down by hand stands upright first and falls over. A copy taken on the way would keep that slant.
    // A rope has its course and length only once its builder lets go of the end; he may walk and climb with it as long as he likes.
    static bool Finished(u8* o, Seen& s, u64 now) {
        if (CatOf(o) == kRopeCat && Held(ReadRope(o))) { s.first_ms = s.moved_ms = now; s.held = true; return false; }
        if (!s.moved_ms || std::memcmp(s.place, o + 0xF0, sizeof s.place)) { std::memcpy(s.place, o + 0xF0, sizeof s.place); s.moved_ms = now; }
        return (!Growing(o) && now - s.moved_ms >= 1000) || now - s.first_ms > (s.early ? 60000 : 15000);
    }
    // Paid for by somebody on the map where this player was not: the game works a level out only near its player, on a mark no save holds.
    void Levels(u8* o) {
        if (!other_map_ || At<u16>(o, 0x32) != g_world.area || !At<u8*>(o, 0x38)) return;
        if (std::exchange(seen_[IdOf(o)].level_checked, g_world.serial) == g_world.serial || LevelByMaterials(o) <= At<u8>(o, 0x3F5)) return;
        MarkMaterials(o);
        ++counters["level_nudged"];
    }
    // It stands, or lies, as this record has it.
    static void Done(Thing& t, const Bytes& rec) {
        t.st.growing = 0;
        t.st.level = rec[1];
        std::memcpy(t.st.materials, rec.data() + 0x84, sizeof t.st.materials);
        t.st.durability = At<float>(rec.data(), 0x68);
        for (int i = 0; i < 3; ++i) t.st.pos[i] = static_cast<float>(At<double>(rec.data(), 0x10 + i * 8u));
    }
    void LookHost(u8* o, u64 now) {
        const u32 id = IdOf(o);
        const StateWire cur = ReadState(o);
        const auto it = table_.find(id);
        if (it != table_.end()) {
            Thing& t = it->second;
            if (t.st.gone) return;
            if (t.st.growing && t.st.creator == kHost) {             // this player's own, told when he began it
                Bytes rec, rope;
                if (Laying(o, seen_[id], now, rec, rope)) { t.record = rec; t.rope = rope; t.growing_ms = 0; Write(id, t); return; }
                if (!Finished(o, seen_[id], now) || !ReadRecord(o, rec, rope) || !SaneRecord(rec, rope, id)) return;
                t.record = rec;
                if (CatOf(o) == kRopeCat) t.rope = rope;
                seen_[id].held = false;
                Done(t, rec);
                Write(id, t);
                return;
            }
            if (!SameThing(o, t.st)) return;
            if (CatOf(o) == kRopeCat) LookRope(o, id, seen_[id]);
            const bool same = cur.level == t.st.level && std::memcmp(cur.materials, t.st.materials, sizeof cur.materials) == 0;
            if (same && !(Wears(cur.category) && DurabilityMoved(cur.durability, t.st.durability))) return;
            if (!same) t.st.worn = 0;
            t.st.level = cur.level;
            std::memcpy(t.st.materials, cur.materials, sizeof cur.materials);
            t.st.durability = cur.durability;
            Write(id, t);
            ++counters["changes_sent"];
            return;
        }
        Seen& s = seen_[id];
        if (!s.first_ms) { s.first_ms = now; s.st = cur; }
        const i32 number = static_cast<i32>(id - kFirstMade);
        const bool since_load = Made(id) && RangeOf(id) == 0 && number >= std::min(g_saved_count.load(), At<i32>(*Mgr, 0xB0));
        if (since_load) {
            if (NetOf(o) != 1) return;                                    // 0: a mission's, which every game makes for itself
            Thing t;
            const bool laying = Laying(o, s, now, t.record, t.rope);
            s.early = laying || (g_all_know && Growing(o) && now - s.first_ms < 10000);
            if (!s.early && !Finished(o, s, now)) return;
            if (!ReadRecord(o, t.record, t.rope) || !SaneRecord(t.record, t.rope, id)) { if (!s.asked_ms) { s.asked_ms = now; ++counters["cannot_copy"]; } return; }
            t.st = cur;
            t.st.creator = kHost;
            t.st.growing = s.early;
            s.held = false;
            if (s.early) ++counters["begun_here"];
            Write(id, Row(id) = std::move(t));
            ++counters["built_here"];
            return;
        }
        if (Made(id) && CatOf(o) == kRopeCat) LookRope(o, id, s);
        const bool same = cur.level == s.st.level && std::memcmp(cur.materials, s.st.materials, sizeof cur.materials) == 0;
        if (same && !(Wears(cur.category) && DurabilityMoved(cur.durability, s.st.durability))) return;
        Thing& t = Row(id);                                               // of the save, changed since
        t.st = cur;
        t.st.worn = same;
        Write(id, t);
        ++counters["changes_sent"];
    }
    void LookGuest(u8* o, u64 now) {
        const u32 id = IdOf(o);
        const StateWire cur = ReadState(o);
        Seen& s = seen_[id];
        if (!s.first_ms) { s.first_ms = now; s.st = cur; }
        const auto row = table_.find(id);
        const bool told = row != table_.end();
        if (Made(id) && NetOf(o) == 1 && RangeOf(id) != 0 && (!told || (row->second.st.growing && !row->second.st.gone && InMyRange(id)))) {
            if (Bytes on_its_way, course; Laying(o, s, now, on_its_way, course)) {
                on_its_way[5] |= kGrowing;
                Say(kBuilt, id, [&](Writer& w) { w.Blob(on_its_way); w.Blob(course); });
                ++counters["laying_told"];
                return;
            }
            const bool early = !told && g_all_know && Growing(o) && now - s.first_ms < 10000;       // at once: the others see it grow
            s.early |= early;
            if (!early && !Finished(o, s, now)) return;
            if (s.asked_ms && now - s.asked_ms < (told ? 1500 : s.early && !early ? 1000 : 5000)) return;
            s.asked_ms = now;
            Bytes rec, rope;
            if (!ReadRecord(o, rec, rope) || !SaneRecord(rec, rope, id)) { ++counters["cannot_copy"]; return; }
            s.held = false;                                               // taken up again before the row is here: told as a new course then
            if (early) { rec[5] |= kGrowing; ++counters["begun_told"]; }
            Say(kBuilt, id, [&](Writer& w) { w.Blob(rec); w.Blob(rope); });
            ++counters["built_told"];
        } else {
            if (Made(id) && CatOf(o) == kRopeCat) LookRope(o, id, s);
            Repaired(o, id, s, now);
        }
        s.st = cur;
    }
    // Guest: nothing but this player's repair raises the durability; wear and what the host says are written down in Seen.
    bool Repaired(u8* o, u32 id, Seen& s, u64 now) {
        const float d = At<float>(o, 0x218);
        if (!s.first_ms || !Wears(CatOf(o)) || d <= s.st.durability || !DurabilityMoved(d, s.st.durability) || (NetOf(o) == 0 && Made(id))) return false;
        s.repaired_ms = now;
        s.st.durability = d;
        Say(kRepaired, id, [&](Writer& w) { w.U8(CatOf(o)); w.F32(d); });
        ++counters["repaired_told"];
        return true;
    }

    // ---- the game's own journey between its stations
    static double Way(const u8* o) { return Apart(At<u16>(o, 0x32), PosOf(o), g_world.area, g_world.pos); }
    static bool IsStation(const u8* o) { const u8 c = CatOf(o); return c <= 2 || c == 20; }    // base, prepper, safehouse, transponder
    static std::vector<u8*> Stations(u8* m) {      // of both areas, the nearest of this one first
        std::vector<u8*> v = Objects(m, 0, ~0u);
        std::erase_if(v, [](const u8* o) { return !IsStation(o) || At<u8>(o, 0x3CC); });
        std::sort(v.begin(), v.end(), [](u8* a, u8* b) { return Way(a) < Way(b); });
        return v;
    }
    // What a terminal does: the picture goes dark first and the player is put aside. The bare area change crashes (docs/re/world.md 12).
    std::string Travel(u8* m, u8* to) {
        if (!RequestTravel) return Fail("the function is missing");
        if (!to || !IsStation(to)) return Fail("travel <number of a station>: see 'structures stations'");
        if (g_world.phase != Phase::world || g_world.bit(10) || g_world.bit(13) || g_world.bit(31)) return Fail("not now: he is not free, or on the way already");
        const std::vector<u8*> v = Stations(m);
        const auto from = std::find_if(v.begin(), v.end(), [&](u8* o) { return o != to && At<u16>(o, 0x32) == g_world.area; });
        if (from == v.end()) return Fail("no station in this area to leave from");     // without one the game's travel state never ends
        RequestTravel(IdOf(*from), IdOf(to), 0, 0);
        return Ok(Json().Int("from", IdOf(*from)).Int("to", IdOf(to)).Int("area", At<u16>(to, 0x32)).Fields());
    }

    // ---- roads and rails. They follow their auto-paver or rebuilder in each game; the table has what differs from the save: finished, worn, gone.
    // Worn down to 0 it is as good as gone, also in the other area, where the game takes it away only when somebody comes there.
    struct Section { u64 key; u32 id; Track now; bool building; };      // id: the road's hash, or the number of the monorail's rebuilder
    static constexpr u64 kRailBit = 1ull << 50;
    static u64 RoadKey(u32 area, u32 hash) { return static_cast<u64>(area & 0xFFFF) << 32 | hash; }
    static std::vector<Section> Sections() {
        std::vector<Section> v;
        if (u8* m = Roads ? *Roads : nullptr) {
            Srw l(m + 0x28, false);
            const u8* p = At<u8*>(m, 0xC8);
            for (i32 i = 0; p && i < At<i32>(m, 0xC0) && i < 4096; ++i, p += 0x1C)
                v.push_back({RoadKey(At<u32>(p, 4), At<u32>(p, 8)), At<u32>(p, 8), {At<u8>(p, 0x15) && At<float>(p, 0xC) > 0, At<float>(p, 0xC)}, At<u8>(p, 0x14) != 0});
        }
        if (u8* m = Rails ? *Rails : nullptr) {
            u8* line = At<u8*>(m, 0x20);
            for (i32 i = 0; line && i < At<i32>(m, 0x18) && i < 256; ++i, line += 0x3B8) {
                u8* e = At<u8*>(line, 0x328);
                for (i32 k = 0; e && k < At<i32>(line, 0x320) && k < 256; ++k, e += 0x40)
                    if (const u32 id = At<u32>(e, 0x38); id != ~0u) v.push_back({kRailBit | id, id, {true, At<float>(e, 8)}, false});      // ~0: no rebuilder, does not wear
            }
        }
        return v;
    }
    // Taken away only in the area this player is in, as the game's own functions do it. In the other one the lists are not looked after.
    static bool InThisArea(const Section& s) {
        u8* m = *Roads;
        Srw l(m + 0x28, false);
        const u8* e = FindRoad(m, s.id, 0);
        return e && At<u32>(e, 4) == static_cast<u32>(s.key >> 32);
    }
    // What Road_SetCompleted, Road_ForceDestroy and the game's repair write. The road's next update does the rest.
    template <class F> static void Change(const Section& s, F f) {
        u8* m = *Roads;
        Srw l(m + 0x28, true);
        if (u8* e = FindRoad(m, s.id, static_cast<u32>(s.key >> 32))) f(m, e);
    }
    static void SetWear(const Section& s, float condition) {
        if (s.key & kRailBit) { AddRailCondition(nullptr, s.id, (condition - s.now.condition) / 100); return; }
        Change(s, [&](u8* m, u8* e) { if (At<u8>(e, 0x15)) At<float>(e, 0xC) = condition, At<u8>(m, 0xE2) = 1; });
    }
    static void Finish(const Section& s) {
        Change(s, [](u8* m, u8* e) {
            if (At<u8>(e, 0x15) || At<u8>(e, 0x14)) return;
            At<u32>(e, 0x18) |= 0x40;
            At<u8>(e, 0x14) = 1;
            At<float>(e, 0x10) = 1;
            At<u8>(e, 0x16) = At<u8>(m, 0xE0) = At<u8>(m, 0xE2) = 1;
        });
    }
    static void TakeBack(const Section& s) {
        Change(s, [](u8* m, u8* e) {
            if (!At<u8>(e, 0x15)) return;
            At<float>(e, 0xC) = 0;
            At<u8>(e, 0x14) = 0;
            At<u8>(e, 0x16) = At<u8>(m, 0xE0) = At<u8>(m, 0xE1) = 1;
        });
    }
    void TakeRoad(const session::Update& u) {
        if (u.removed) { roads_.erase(u.id()); return; }
        RoadWire w;
        if (!u.data.empty() && Load(u.data[0], w) && std::isfinite(w.condition)) roads_[u.id()] = {w.done != 0, w.condition};
    }
    void WriteRoad(u64 k, const Track& t) { session::Create(MakeKey(kRoad, k)); session::Put(MakeKey(kRoad, k), 0, RoadWire{t.done, t.condition}); }
    void PutRoad(u64 k, const Track& t) { WriteRoad(k, roads_[k] = t); ++counters["roads_sent"]; }
    // True now and then while something is wrong: the game needs a moment for what it was told, and may be about to do it by itself.
    bool Insist(u64 k, u64 now, u64 first_ms) {
        const auto [it, fresh] = road_wrong_.try_emplace(k, now + first_ms);
        if (now < it->second) return false;
        it->second = now + 10000;
        return true;
    }
    void CensusRoads(u64 now) {
        const bool host = session::Host();
        for (const Section& s : Sections()) {
            const auto [seen, fresh] = road_seen_.try_emplace(s.key, s.now);      // first: what the save had
            const auto row = roads_.find(s.key);
            Track& last = seen->second;
            if (host) {
                // Gone for all only when it is gone where the host is, and stays so: never because a list is just being filled.
                if (last.done && !s.now.done && (!InThisArea(s) || !Insist(s.key, now, 3000))) continue;
                if (TrackMoved(s.now, last)) PutRoad(s.key, last = s.now);
                else if (row != roads_.end() && row->second.done && !s.now.done) {
                    // Also on the map he is not on: there it stays "being built" at its last step, which the save keeps, and the game finishes it as soon as somebody comes there.
                    if (!s.building && (other_map_ || InThisArea(s)) && Insist(s.key, now, 10000)) { Finish(s); ++counters["roads_completed"]; }
                    continue;
                }
                road_wrong_.erase(s.key);
                continue;
            }
            const auto told = road_told_.find(s.id);
            const bool waiting = Waits(s.id) || (told != road_told_.end() && now - told->second < 5000);
            const Track want = row != roads_.end() ? row->second : last;
            switch (GuestTrack(s.now, last, want, waiting)) {
            case TrackDo::tell_done:
                last = s.now;
                Say(kRoadDone, s.id, [&](Writer& w) { w.U64(s.key); });
                ++counters["roads_told"];
                break;
            case TrackDo::tell_mended: {
                const float by = s.now.condition - last.condition;
                last = s.now;
                Say(kMended, s.id, [&](Writer& w) { w.U64(s.key); w.F32(by); });
                ++counters["mended_told"];
                break;
            }
            case TrackDo::finish:
                if (!s.building && InThisArea(s) && Insist(s.key, now, 10000)) { Finish(s); ++counters["roads_completed"]; }
                continue;
            case TrackDo::take_back:
                if (InThisArea(s) && Insist(s.key, now, 0)) { TakeBack(s); ++counters["roads_taken_back"]; }
                continue;
            case TrackDo::wear:
                SetWear(s, want.condition);
                last = want;
                ++counters["wear_applied"];
                break;
            case TrackDo::nothing:
                // While he mends slowly the small steps add up. Without a row it stays what the world was loaded with.
                if (row != roads_.end() && (s.now.done != last.done || s.now.condition < last.condition)) last = s.now;
                break;
            }
            road_wrong_.erase(s.key);
        }
    }

    // ---- looking
    static u64 LocalHash(u8* m, bool made, int& n) {
        std::vector<std::array<i32, 9>> v;
        for (u8* o : Objects(m, 0, ~0u)) {
            const u32 id = IdOf(o);
            if (Made(id) != made || (made && NetOf(o) == 0) || At<u8>(o, 0x3CC) || CatOf(o) == kShell) continue;
            const StateWire s = ReadState(o);
            v.push_back({static_cast<i32>(id), s.category, s.level, s.materials[0], s.materials[1], s.materials[2], s.materials[3], s.materials[4], s.materials[5]});
        }
        std::sort(v.begin(), v.end());
        n = static_cast<int>(v.size());
        return Hash(v.data(), v.size() * sizeof v[0]);
    }
    u64 TableHash() const {
        std::vector<u32> ids = order_;
        std::sort(ids.begin(), ids.end());
        u64 h = 0;
        for (const u32 id : ids) { const Thing& t = table_.at(id); h = Hash(t.record.data(), t.record.size(), Hash(&t.st, sizeof t.st, Hash(&id, 4, h))); }
        return h;
    }
    std::string State(u8* m, bool full) {
        int made = 0, stage = 0, gone = 0, records = 0, here = 0;
        const u64 h = LocalHash(m, true, made), hs = LocalHash(m, false, stage);
        for (const auto& [id, t] : table_) { gone += t.st.gone; records += !t.record.empty(); here += FindById(m, id) != nullptr; }
        Json j;
        j.Raw("hash", Hex(h)).Raw("stage_hash", Hex(hs)).Raw("table_hash", Hex(TableHash())).Int("made", made).Int("stage", stage);
        j.Int("rows", static_cast<long long>(table_.size())).Int("gone", gone).Int("built", records).Int("rows_here", here);
        if (full) {
            j.Int("unconfirmed", static_cast<long long>(open_.size())).Int("missing", missing_shown_).Bool("settled", settled_).Int("creating", Pending(m)).Int("online_waiting", At<i32>(m, 0x380));
            j.Int("next_number", At<i32>(m, 0xB0) + static_cast<i32>(kFirstMade)).Int("saves_loaded", g_loaded.load()).Int("roads", static_cast<long long>(roads_.size()));
        }
        return j.Fields();
    }
    static u32 PavedBy(u8* o) {          // the section of road an auto-paver is for
        u8* c = CatOf(o) == kPaver ? At<u8*>(o, 0x428) : nullptr;
        u8* r = c ? At<u8*>(c, 0x58) : nullptr;
        return r ? At<u32>(r, 0x60) : 0;
    }
    std::string Show(u8* o) {
        const StateWire s = ReadState(o);
        std::string mats;
        for (i32 v : s.materials) mats += (mats.empty() ? "" : ",") + std::to_string(v);
        const auto t = table_.find(IdOf(o));
        return Json().Int("id", IdOf(o)).Str("kind", Name(s.category)).Int("net", NetOf(o)).Int("level", s.level).Num("durability", s.durability, 1).Raw("materials", '[' + mats + ']')
            .Int("state", At<u8>(o, 0x34)).Bool("building", At<u8>(o, 0x3B7)).Bool("usable", At<u8>(o, 0x3BC)).Bool("removing", At<u8>(o, 0x3CC)).Int("area", At<u16>(o, 0x32))
            .Num("m", Dist(PosOf(o), g_world.pos), 1).Num("x", PosOf(o)[0], 1).Num("y", PosOf(o)[1], 1).Num("z", PosOf(o)[2], 1).Bool("in_table", t != table_.end()).Raw("section", std::to_string(PavedBy(o))).Fields();
    }
    std::string Near(u8* m, std::size_t n) {
        std::vector<u8*> v = Objects(m, 0, ~0u);
        std::sort(v.begin(), v.end(), [](u8* a, u8* b) { return Way(a) < Way(b); });
        if (v.size() > n) v.resize(n);
        return JsonList(v, [&](u8* o) { return '{' + Show(o) + '}'; });
    }
    std::string RoadState() {
        int sections = 0, done = 0, building = 0, rails = 0;
        u64 h = 0;
        std::string worn, c;
        for (const Section& s : Sections()) {
            if (s.key & kRailBit) { ++rails; c += (c.empty() ? "" : ",") + Fmt("[%u,%.0f]", s.id, s.now.condition); continue; }
            ++sections;
            done += s.now.done;
            building += s.building;
            const u64 k = s.key << 1 | (s.now.done ? 1u : 0u);
            h = Hash(&k, 8, h);
            if (s.now.done) worn += (worn.empty() ? "" : ",") + Fmt("[%u,%u,%.1f]", static_cast<u32>(s.key >> 32), s.id, s.now.condition);
        }
        return Json().Int("sections", sections).Int("done", done).Int("building", building).Raw("hash", Hex(h)).Raw("condition", '[' + worn + ']').Int("rails", rails).Raw("rail_condition", '[' + c + ']')
            .Int("rows", static_cast<long long>(roads_.size())).Fields();
    }
    std::string ShowRoad(const Section& s) const {
        const auto row = roads_.find(s.key);
        Json j;
        j.Int("id", s.id).Int("area", s.key & kRailBit ? 0 : static_cast<u32>(s.key >> 32)).Bool("rail", (s.key & kRailBit) != 0).Bool("done", s.now.done).Bool("building", s.building).Num("condition", s.now.condition, 1).Bool("row", row != roads_.end());
        if (row != roads_.end()) j.Bool("row_done", row->second.done).Num("row_condition", row->second.condition, 1);
        return j.Fields();
    }
    // road <id> [wear <n> | mend <n> | destroy | done]: a section of a road by its hash, or a rail by its rebuilder's number, as the game changes it
    std::string RoadCommand(const std::vector<std::string>& a, u32 id) {
        const std::vector<Section> all = Sections();
        const auto s = std::find_if(all.begin(), all.end(), [id](const Section& x) { return x.id == id; });
        if (s == all.end()) return Fail("no such section or rail");
        const std::string what = a.size() > 2 ? a[2] : "";
        const float by = a.size() > 3 ? std::strtof(a[3].c_str(), nullptr) : 0;
        if (what == "wear" || what == "mend") SetWear(*s, Mended(s->now.condition, what == "mend" ? by : -by));
        else if (what == "destroy") TakeBack(*s);
        else if (what == "done") Finish(*s);
        else if (!what.empty()) return Fail("road <id> [wear <n> | mend <n> | destroy | done]");
        const std::vector<Section> after = Sections();
        return Ok(ShowRoad(after[static_cast<std::size_t>(s - all.begin())]));
    }

    bool ready_ = false, settled_ = false;
    // Not seen live, and it writes into the host's world: off unless st2.ini says so ([structures] other_map=1).
    bool other_map_ = false;
    u32 loaded_ = 0, cursor_ = 0, serial_ = 0;
    int missing_ = 0, missing_shown_ = 0;
    u64 settled_since_ = 0, next_roads_ = 0;
    std::size_t row_ = 0;
    std::unordered_map<u32, Thing> table_;
    std::vector<u32> order_;                       // the rows' numbers, to walk them in slices
    std::unordered_map<u32, Seen> seen_;
    std::map<u64, Track> roads_, road_seen_;       // the table; and as each was when last looked at
    std::map<u64, u64> road_wrong_;                // when to set it right again
    std::unordered_map<u32, u64> road_told_;       // guest: when the host confirmed a word about it
    std::vector<std::pair<PlayerId, Bytes>> inbox_;
    std::map<PlayerId, u64> knows_;                        // who said that he knows of what is half done, and when
    u64 knows_ms_ = 0;
    std::map<PlayerId, Allowance> built_;                  // host: how many each guest may still build
    std::deque<Open> open_;                        // guest: said, and not confirmed
    u32 said_ = 0;
    const u32 run_ = static_cast<u32>(GetTickCount64() * 2654435761u ^ GetCurrentProcessId());   // this run of this game
    std::unordered_map<u32, u32> heard_;           // host: by run, the last word carried out
} g_structures;
}  // namespace
} // namespace st2
