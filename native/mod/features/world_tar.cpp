// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// When a BT has found a player, his game makes a "hunter group" around him: a pool of tar, and the hunters that come out of it and pull at him.
// A game makes them for its own player only, so nobody else saw either. The hunters are not made elsewhere: they would go for the player
// there. But the pool is an entity of its own with one component, the area of tar. That one is made for the others, with the game's own calls.
#include <map>
#include <mutex>

#include "../hook.hpp"
#include "../json.hpp"
#include "../world.hpp"
#include "world_common.hpp"
#include "world_tar_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;
struct Place { double pos[3]; float axes[9]; };      // the game's WorldTransform
static_assert(sizeof(Place) == 0x40);

bind::Var<u8*> Hunters{"tar", "HunterManagerPtr"};
bind::Var<u8> TManager{"tar", "DSHunterManagerResource_rtti"}, TGroupTar{"tar", "DSHunterGroupTarComponentResource_rtti"}, TArea{"tar", "DSTarAreaComponent_rtti"};
bind::Fn<void(u8* component)> Start{"tar", "HunterTar_Start"};
bind::Fn<void(u8* area, u8 all)> Stop{"tar", "TarArea_Stop"};
bind::Fn<u8*(void* unused, const Guid* id)> FindEntity{"tar", "FindEntityByGuid"};
bind::Fn<u8*(void* container, const void* type)> FindComponent{"tar", "EntityFindComponent"};
bind::Fn<u8*(u8* resource, const Place* t, const Guid* id)> Create{"tar", "Entity_CreateFromResource"};
bind::Fn<void(u8* e, void* resource, i32 a, u8 b, u8 c)> Init{"tar", "Entity_Initialize"};
bind::Fn<void*(void* unused, u8* e, i32 a)> Add{"tar", "EntityManager_Add"};
bind::Fn<void(u8* e)> Remove{"tar", "Entity_Remove"};

struct Born { Guid id; u8* component; };
std::atomic<bool> g_on{false};
std::mutex g_mutex;
std::vector<Born> g_born;                      // from the hook to Before
decltype(Start)::Ptr o_start = nullptr;
void OnStart(u8* c) {
    o_start(c);
    if (!g_on || !c) return;
    const u8* e = At<u8*>(c, 0x48);
    if (!e) return;
    std::lock_guard l(g_mutex);
    if (g_born.size() < 16) g_born.push_back({At<Guid>(e, 0x10), c});
}
const void* TypeOf(u8* o) { return o ? reinterpret_cast<const void* (*)(u8*)>(At<void*>(At<void*>(o, 0), 0))(o) : nullptr; }
// What the pool is made of: in memory with the hunters' manager, whether or not one was ever made here.
u8* Pool() {
    u8* m = Hunters ? *Hunters : nullptr;
    u8* settings = m ? At<u8*>(m, 0) : nullptr;
    if (!settings || TypeOf(settings) != TManager.at) return nullptr;
    u8* group = At<u8*>(settings, 0x20);
    const i32 n = group ? At<i32>(group, 0x48) : 0;
    u8** parts = group ? At<u8**>(group, 0x50) : nullptr;
    if (!parts || n <= 0 || n > 64) return nullptr;
    for (i32 i = 0; i < n; ++i) if (parts[i] && TypeOf(parts[i]) == TGroupTar.at) return At<u8*>(parts[i], 0x38);
    return nullptr;
}

class Tar : public Feature {
public:
    Tar() : Feature("tar", 34) {}
    void Types() override {
        TypeInfo t;
        t.players_create = t.dies_with_owner = true;
        t.interval_ms = 100;
        session::Define(kTar, "tar", t);
    }
    void Setup() override {
        if (!g_set.on("tar.on", true)) { state = FeatureState::off; return; }
        if (!hook::Install(Start, &OnStart, &o_start)) { state = FeatureState::failed; Note("a hook is missing: nobody else sees a player's pool of tar"); return; }
        on_ = true;
    }
    void Stopped() override { g_on = false; }
    void SessionStart() override {
        own_.clear();
        for (auto& [key, r] : rows_) r.over_ms = r.over_ms ? r.over_ms : NowMs();
        for (const session::Update& u : session::All(kTar)) Learn(u);
    }
    void Before(float) override {
        g_on = on_ && Acting();
        for (const session::Update& u : session::Updates(kTar)) Learn(u);
        if (!g_world.in) {                      // a load takes all of them away
            for (auto& [key, r] : rows_) r.made = false;
            for (const Own& o : own_) session::Remove(o.key);
            own_.clear();
            std::lock_guard l(g_mutex);
            g_born.clear();
            return;
        }
        const u64 now = NowMs();
        Tell(now);
        for (auto i = rows_.begin(); i != rows_.end();) { if (Show(i->second, now)) ++i; else i = rows_.erase(i); }
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (a.size() <= 1 && (a.empty() || a[0] == "state"))
            return Ok(Json().Bool("pool", Pool() != nullptr).Int("own", static_cast<i64>(own_.size())).Raw("others", JsonList(rows_, [](const auto& x) {
                const Row& r = x.second;
                return Json().Bool("made", r.made).Bool("over", r.over_ms != 0).Num("range", r.w.range, 2).Raw("pos", Fmt("[%.1f,%.1f,%.1f]", r.w.pos[0], r.w.pos[1], r.w.pos[2])).Object();
            })).Fields());
        if (a[0] == "fake" && a.size() == 3 && g_world.in) {        // a pool of nobody's: so many metres away, so wide; gone after ten seconds
            Row r;
            for (int i = 0; i < 3; ++i) r.w.pos[i] = g_world.pos[i];
            r.w.pos[0] += std::atof(a[1].c_str());
            r.w.range = static_cast<float>(std::atof(a[2].c_str()));
            r.w.area = g_world.area;
            if (!tar::Sane(r.w)) return Fail("metres and range");
            r.until_ms = NowMs() + 10000;
            rows_[~0ull] = r;
            return Ok();
        }
        return Fail("state | fake <metres> <range>");
    }

private:
    struct Own { ObjKey key; Born born; tar::Wire told; };
    struct Row { tar::Wire w; Guid id{}; bool made = false; int tries = 0; u64 next_ms = 0, over_ms = 0, until_ms = 0; };

    // This player's pools.
    void Tell(u64 now) {
        std::vector<Born> born;
        { std::lock_guard l(g_mutex); born.swap(g_born); }
        if (!Acting()) { for (const Own& o : own_) session::Remove(o.key); own_.clear(); return; }
        for (const Born& b : born) {
            const ObjKey key = MakeKey(kTar, MadeId(session::Self(), ++number_));
            if (!session::Create(key)) continue;
            own_.push_back({key, b, {}});
            Log("tar: a pool around this player");
            ++counters["own"];
        }
        if (now < own_ms_) return;
        own_ms_ = now + 100;
        std::erase_if(own_, [&](Own& o) {
            const u8* e = FindEntity(nullptr, &o.born.id);          // as long as it is there its component is, too
            const u8* c = o.born.component;
            if (!e || !Readable(c, 0x90) || At<const u8*>(c, 0x48) != e || At<u8>(c, 0x89)) { session::Remove(o.key); return true; }
            tar::Wire w;
            std::copy_n(&At<double>(e, 0xE8), 3, w.pos);
            w.range = At<float>(c, 0x84);
            w.area = g_world.area;
            if (tar::Sane(w) && tar::Told(w, o.told) && session::Put(o.key, 0, w)) o.told = w;
            return false;
        });
    }
    void Learn(const session::Update& u) {
        if (u.owner == session::Self() && !u.removed) return;
        const auto i = rows_.find(u.key);
        if (u.removed) { if (i != rows_.end() && !i->second.over_ms) i->second.over_ms = NowMs(); return; }
        tar::Wire w;
        if (u.data.empty() || !Load(u.data[0], w) || !tar::Sane(w)) return;
        if (i == rows_.end() && std::count_if(rows_.begin(), rows_.end(), [&](const auto& x) { return MadeBy(x.first) == MadeBy(u.key); }) >= tar::kMostEach) { ++counters["too_many"]; return; }
        Row& r = rows_[u.key];
        // It went on: made anew where it is now, since an area of tar knows its place from its start.
        if (r.made && tar::Told(w, r.w)) TakeAway(r);
        r.w = w;
        r.over_ms = 0;
        r.tries = 0;
    }
    // False: it is done with.
    bool Show(Row& r, u64 now) {
        if (r.until_ms && now >= r.until_ms && !r.over_ms) r.over_ms = now;
        if (r.over_ms) {
            if (!r.made) return false;
            if (u8* area = Area(r)) At<u8>(area, 0x58) = 0;         // it sinks away
            if (now - r.over_ms < tar::kFade) return true;
            TakeAway(r);
            return false;
        }
        const double metres = r.w.area == g_world.area ? Dist(r.w.pos, g_world.pos) : 1e9;
        if (r.made) {
            if (metres > tar::kKept) TakeAway(r);
            else if (!FindEntity(nullptr, &r.id)) r.made = false;   // the game took it away
            return true;
        }
        if (metres > tar::kShown || r.tries >= 3 || now < r.next_ms) return true;
        r.next_ms = now + 1000;
        ++r.tries;
        Make(r);
        return true;
    }
    static u8* Area(const Row& r) {
        u8* e = FindEntity(nullptr, &r.id);
        return e ? FindComponent(e + 0xA0, TArea.at) : nullptr;
    }
    void Make(Row& r) {
        u8* pool = Pool();
        if (!pool) { ++counters["no_pool"]; return; }
        Place t{};
        std::copy_n(r.w.pos, 3, t.pos);
        t.axes[0] = t.axes[4] = t.axes[8] = 1;
        const u64 seed[3] = {NowMs(), ++number_, reinterpret_cast<u64>(&r)};
        r.id = Guid{Hash(&seed[0], sizeof seed), Hash(&seed[1], sizeof seed[1] * 2) | 1};
        u8* e = Create(pool, &t, &r.id);
        if (!e) { ++counters["refused"]; return; }
        // As at 0x141ab5f16, only without a parent.
        Init(e, nullptr, 0, 2, 0xFF);
        if (u8* area = FindComponent(e + 0xA0, TArea.at)) {
            At<float>(area, 0x60) = tar::Radius(r.w.range);
            At<u8>(area, 0x58) = 1;
            At<i32>(area, 0x54) = 2;
        }
        Add(nullptr, e, 0);
        r.made = true;
        ++counters["made"];
        Log("tar: another player's pool, %.1f m wide, %.0f m away", r.w.range, Dist(r.w.pos, g_world.pos));
    }
    void TakeAway(Row& r) {
        r.made = false;
        u8* e = FindEntity(nullptr, &r.id);
        if (!e) return;
        if (u8* area = FindComponent(e + 0xA0, TArea.at)) Stop(area, 1);
        Remove(e);
        ++counters["taken_away"];
    }

    bool on_ = false;
    std::vector<Own> own_;
    std::map<ObjKey, Row> rows_;
    u32 number_ = 0;
    u64 own_ms_ = 0;
} g_tar;
}  // namespace
} // namespace st2
