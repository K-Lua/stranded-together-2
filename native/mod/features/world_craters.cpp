// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The craters a voidout leaves. Research: docs/re/world.md 13.
//
// A crater belongs to a place of the world (DSCatcherCraterLocator), whose GUID is its name in every game. The game where the voidout
// happened tells the host, the host's list is everybody's, and the host's own game holds each of them, so that his save does. Making one
// harms nobody: the blast is an attack in the game of who died, and stays there.
//
// A crater opens under whoever stands on it, and a boss put into an area with an open crater is nowhere to be seen. So it stays closed in
// all games until nobody is in it and no boss area near it is running, and then opens in all of them.
#include "../transfer.hpp"
#include "../world.hpp"
#include "enemies_area.hpp"
#include "rate.hpp"
#include "world_common.hpp"
#include "world_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;

constexpr u16 kEvCrater = 143;
constexpr u64 kSoonest = 8100;            // the game's own delay
constexpr double kBossNear = 250;         // from the middle of the crater to that of the boss area

bind::Var<u8*> Mgr{"craters", "EnvironmentManagerPtr"};
bind::Var<u8*> GameModule{"craters", "g_GameModule"};
bind::Var<i32> LocatorCount{"craters", "CraterLocatorCount"};
bind::Var<u8**> Locators{"craters", "CraterLocators"};
bind::Fn<void(void* unused, const double* pos, float radius, float delay, u32 unused2, const Guid* place, u32 kind)> Add{"craters", "Crater_Add"};
bind::Fn<void(u8* locator)> FromLocator{"craters", "Crater_FromLocator"};
bind::Fn<void(const Guid* place)> Take{"craters", "Crater_Remove"};
bind::Fn<void(u8* mgr, float dt)> Update{"craters", "Crater_Update"};
bind::Fn<u16(u16 campaign)> AreaFromCampaign{"craters", "AreaFromCampaign"};

#pragma pack(push, 1)
struct TellWire { u64 world = 0; CraterWire c; };
#pragma pack(pop)

#pragma pack(push, 4)
struct Record {                                 // the game's
    u8 entity[0x20];
    double pos[3];
    float radius, age, f40;
    u8 open, pad[3];
    i32 light;
    float delay;                                // until it opens; it stands while this player is in the Seam
    u32 number, f54, campaign;                  // not the area's number: AreaFromCampaign
    float angle;
    u32 flags;                                  // 2: to be taken away; bits 4 to 7: kind
    Guid place;
    float birth;
};
#pragma pack(pop)
static_assert(sizeof(Record) == 0x78 && offsetof(Record, delay) == 0x4C && offsetof(Record, place) == 0x64);

bool Sane(const CraterWire& c) {
    for (const double p : c.pos) if (!(std::fabs(p) < 1e5)) return false;
    return c.place && c.radius > 0 && c.radius < 500 && std::isfinite(c.angle) && std::isfinite(c.birth) && c.kind <= 2;
}

class Cs {
public:
    explicit Cs(void* p) : c_(static_cast<CRITICAL_SECTION*>(p)) { EnterCriticalSection(c_); }
    ~Cs() { LeaveCriticalSection(c_); }
    Cs(const Cs&) = delete;
private:
    CRITICAL_SECTION* c_;
};
// Both lists. First the new ones, which the next update moves to the others: the other way round one on its way would be missed.
template <class F> void Each(bool change, F f) {
    u8* m = Mgr ? *Mgr : nullptr;
    if (!m) return;
    const auto list = [&](unsigned at) {
        for (i32 i = 0; i < At<i32>(m, at) && i < 4096; ++i) if (f(At<Record*>(m, at + 8)[i])) return true;
        return false;
    };
    { Cs c(m + 0x12408); if (list(0x12448)) return; }        // never both locks at once: the game does not say in which order
    Srw l(m + 0x12430, change);
    list(0x12438);
}
CraterWire WireOf(const Record& r) {
    CraterWire c;
    c.place = r.place;
    std::memcpy(c.pos, r.pos, sizeof c.pos);
    c.radius = r.radius; c.angle = r.angle; c.birth = r.birth;
    c.campaign = static_cast<u16>(r.campaign);
    c.map = AreaFromCampaign(c.campaign);
    c.kind = static_cast<u8>(r.flags >> 4 & 0xF); c.open = r.open; c.gone = static_cast<u8>(r.flags >> 1 & 1);
    return c;
}
bool Here(const Guid& place, CraterWire* out = nullptr) {
    bool found = false;
    Each(false, [&](const Record& r) {
        if (r.place != place || r.flags & 2) return false;
        if (out) *out = WireOf(r);
        return found = true;
    });
    return found;
}

// Who dies in a crater that is there already: on his way into the Seam the game waits, up to 10 s, for a crater with a number it has not seen
// yet, and leaves out what the blast does to his cargo when none comes. So the one that is there gets the next number.
void Renumber(const Guid& place) {
    u8* m = *Mgr;
    u32 number;
    { Cs c(m + 0x12408); number = ++At<u32>(m, 0x12458); }
    Each(true, [&](Record& r) {
        if (r.place != place || r.flags & 2) return false;
        r.number = number;
        return true;
    });
}

// ---- the detours
std::atomic<bool> g_on{false};
thread_local bool g_replay = false;
std::mutex g_mutex;
std::vector<CraterWire> g_news;            // made or taken away by this game itself
std::vector<Guid> g_closed;                // these do not open yet
std::atomic<int> g_again{0}, g_returns{0};    // died in a crater that was there; came back while one was held closed
decltype(Add)::Ptr o_add = nullptr;
decltype(Take)::Ptr o_take = nullptr;
decltype(Update)::Ptr o_update = nullptr;

void OnAdd(void* unused, const double* pos, float radius, float delay, u32 unused2, const Guid* place, u32 kind) {
    if (!g_on || g_replay) { o_add(unused, pos, radius, delay, unused2, place, kind); return; }
    CraterWire c;
    if (Here(*place)) { ++g_again; Renumber(*place); return; }   // the second to die there falls into the same hole
    o_add(unused, pos, radius, delay, unused2, place, kind);
    if (!Here(*place, &c)) return;
    std::lock_guard l(g_mutex);
    g_news.push_back(c);
    g_closed.push_back(c.place);
}
void OnTake(const Guid* place) {
    CraterWire c;
    const bool tell = g_on && !g_replay && Here(*place, &c);
    o_take(place);
    if (!tell) return;
    c.gone = 1;
    std::lock_guard l(g_mutex);
    g_news.push_back(c);
}
void OnUpdate(u8* mgr, float dt) {
    std::vector<Guid> closed;
    { std::lock_guard l(g_mutex); closed = g_closed; }
    if (!closed.empty()) {
        // Set when this player comes back from the Seam after a voidout: the update would open every crater there is, the held ones, too.
        const bool all = std::exchange(At<u8>(mgr, 0x1245D), u8{0}) != 0;
        if (all) ++g_returns;
        Each(true, [&](Record& r) {
            Hold(r.open, r.delay, std::find(closed.begin(), closed.end(), r.place) != closed.end(), all);
            return false;
        });
    }
    o_update(mgr, dt);
}

class Craters : public Feature {
public:
    Craters() : Feature("craters", 43) {}
    void Types() override {
        session::Define(kCrater, "crater", TypeInfo{});
        session::OnEvent(kEvCrater, false, [this](PlayerId from, Reader& r) {
            const TellWire w = r.Pod<TellWire>();
            if (!session::Host() || !r.done() || !Sane(w.c) || w.world != transfer::World()) return;
            // The one says where nobody may stand when it opens, the other where it opens.
            if (AreaFromCampaign(static_cast<u16>(w.c.campaign)) != w.c.map) { ++counters["bad"]; return; }
            // A voidout is a rare thing. Said again it costs nothing.
            if (!rows_.contains(w.c.place) && (rows_.size() >= 500 || !from_.try_emplace(from, 12, 1 / 60.0).first->second.Take(static_cast<double>(NowMs())))) { ++counters["too_many"]; return; }
            Heard(w.c);
        });
    }
    void Setup() override {
        // Without all three they would open at other times, or twice.
        ready_ = hook::Install(Add, &OnAdd, &o_add) && hook::Install(Take, &OnTake, &o_take) && hook::Install(Update, &OnUpdate, &o_update);
        if (!ready_) { state = FeatureState::failed; Note("a hook is missing: a crater stays in the game it was made in"); }
    }
    void Stopped() override { g_on = false; std::lock_guard l(g_mutex); g_closed.clear(); }
    void SessionStart() override {
        if (session::Host()) { for (const auto& [place, r] : rows_) Write(r.c); return; }
        rows_.clear();
        for (const session::Update& u : session::All(kCrater)) Learn(u);
    }

    void Before(float) override {
        if (!ready_) return;
        if (session::Guest()) for (const session::Update& u : session::Updates(kCrater)) Learn(u);
        const u64 world = transfer::World();
        if (world && world != world_) {                       // what is in it is in the save everybody gets of it
            world_ = world;
            told_.clear();
            { std::lock_guard l(g_mutex); g_news.clear(); }
            if (!session::GuestRole()) {
                for (const auto& [place, r] : rows_) session::Remove(Key(place));
                rows_.clear();
            }
        }
        // A guest whose line is down stands in the session's world all the same.
        const bool with = session::Host() || (session::GuestRole() && world);
        g_on = with && g_world.in;
        std::vector<CraterWire> news;
        { std::lock_guard l(g_mutex); news.swap(g_news); }
        const u64 now = NowMs();
        for (const CraterWire& c : news) if (session::Host()) Heard(c); else if (with) told_[c.place] = {c, 0};
        if (session::Guest()) Tell(now);
        if (now >= next_ms_ && Acting()) {
            next_ms_ = now + 500;
            if (session::Host()) Open(now);
            Same();
        }
        std::vector<Guid> closed;
        // From the first moment of his load on, long before the world has its number: the save says nothing of a crater being held, the
        // game's first update would open it, and take the structures in it away.
        if (session::Host() || session::GuestRole())
            for (const auto& [place, r] : rows_) if (!r.c.open && !r.c.gone) closed.push_back(place);
        if (with) {
            for (const auto& [place, t] : told_) if (!t.c.gone) closed.push_back(place);
        }
        std::lock_guard l(g_mutex);
        for (const CraterWire& c : g_news) closed.push_back(c.place);
        g_closed.swap(closed);
        counters["again"] = g_again;
        counters["held_on_return"] = g_returns;
    }

    std::string Command(const std::vector<std::string>& a) override {
        const std::string c = a.empty() ? "state" : a[0];
        if (!g_world.in) return Fail("no world");
        if (c == "state") {
            std::vector<CraterWire> here;
            Each(false, [&](const Record& r) {
                here.push_back(WireOf(r));
                return false;
            });
            std::vector<CraterWire> table;
            for (const auto& [place, r] : rows_) table.push_back(r.c);
            return Ok("\"here\":" + JsonList(here, Show) + ",\"table\":" + JsonList(table, Show) + "," + Json().Num("day", Day(), 3).Int("untold", static_cast<i64>(told_.size())).Fields());
        }
        if (c == "make") {                 // what a voidout does at the nearest place there is, without anybody dying
            u8* best = nullptr;
            for (i32 i = 0; Locators && *Locators && i < *LocatorCount; ++i)
                if (u8* l = (*Locators)[i]; l && (!best || Away(l) < Away(best))) best = l;
            if (!best) return Fail("no place for a crater is loaded here");
            if (Here(At<Guid>(best, 0x10))) return Fail("there is one already");
            FromLocator(best);
            CraterWire w;
            return Here(At<Guid>(best, 0x10), &w) ? Ok("\"crater\":" + Show(w)) : Fail("the game did not make it");
        }
        if (c == "remove") {               // what a mission does, with the nearest
            CraterWire best;
            double at = 1e9;
            Each(false, [&](const Record& r) {
                if (const double d = Dist(r.pos, g_world.pos); AreaFromCampaign(static_cast<u16>(r.campaign)) == g_world.area && !(r.flags & 2) && d < at) { at = d; best.place = r.place; }
                return false;
            });
            if (!best.place) return Fail("no crater here");
            Take(&best.place);
            return Ok(Json().Str("place", Str(best.place)).Fields());
        }
        return Fail("state | make | remove");
    }

private:
    struct Row { CraterWire c; u64 born_ms = 0; };
    struct Told { CraterWire c; u64 next_ms = 0; };
    static ObjKey Key(const Guid& place) { return MakeKey(kCrater, Hash(&place, sizeof place) & (kMadeBit - 1)); }
    static double Away(const u8* locator) { return Dist(&At<double>(const_cast<u8*>(locator), 0x20), g_world.pos); }
    static float Day() {
        u8* t = GameModule && *GameModule ? At<u8*>(*GameModule, 0x58) : nullptr;
        return t ? static_cast<float>(At<i32>(t, 0x28)) + std::clamp(At<float>(t, 0x20) / 24, 0.f, 1.f) : 0;
    }
    static bool Over(const CraterWire& c) { return Day() - c.birth >= (c.kind == 1 ? 1 : c.kind == 2 ? 4 : 27); }
    static std::string Show(const CraterWire& c) {
        return Json().Str("place", Str(c.place)).Int("map", c.map).Num("x", c.pos[0], 1).Num("y", c.pos[1], 1).Num("z", c.pos[2], 1).Num("dist", Dist(c.pos, g_world.pos), 0)
            .Num("radius", c.radius, 1).Num("angle", c.angle, 3).Num("birth", c.birth, 3).Int("kind", c.kind).Bool("open", c.open).Bool("gone", c.gone).Object();
    }

    void Write(const CraterWire& c) { session::Create(Key(c.place)); session::Put(Key(c.place), 0, c); }
    void Learn(const session::Update& u) {
        if (u.removed) { std::erase_if(rows_, [&](const auto& r) { return Key(r.first) == u.key; }); return; }
        CraterWire c;
        if (!u.data.empty() && Load(u.data[0], c) && Sane(c)) rows_[c.place] = {c, 0};
    }
    // Host: a crater came about, or was taken away, in some game.
    void Heard(CraterWire c) {
        const auto r = rows_.find(c.place);
        const bool same = r != rows_.end() && c.birth < r->second.c.birth + 0.01f;
        if (same && (r->second.c.gone || !c.gone)) return;
        if (same) { c = r->second.c; c.gone = 1; }
        c.open = 0;
        rows_[c.place] = {c, NowMs()};
        Write(c);
        ++counters[c.gone ? "taken" : "made"];
        Log("craters: %s at %.0f %.0f, area %u", c.gone ? "one taken away" : "a new one", c.pos[0], c.pos[1], c.map);
    }
    // Guest: said again until the table has it.
    void Tell(u64 now) {
        for (auto i = told_.begin(); i != told_.end();) {
            Told& t = i->second;
            const auto r = rows_.find(i->first);
            if (r != rows_.end() && r->second.c.gone >= t.c.gone && t.c.birth < r->second.c.birth + 0.01f) { i = told_.erase(i); continue; }
            if (now >= t.next_ms) {
                t.next_ms = now + 3000;
                const TellWire w{transfer::World(), t.c};
                Bytes b(sizeof w);
                std::memcpy(b.data(), &w, sizeof w);
                session::Send(kHost, kEvCrater, std::move(b));
                ++counters["told"];
            }
            ++i;
        }
    }
    // Host: it opens when it does no harm to anybody.
    void Open(u64 now) {
        for (auto& [place, r] : rows_) {
            if (r.c.open || r.c.gone || now - r.born_ms < kSoonest || Busy(r.c)) continue;
            r.c.open = 1;
            Write(r.c);
            ++counters["opened"];
        }
    }
    static bool Busy(const CraterWire& c) {
        for (const PlayerId p : session::Players()) {
            PresenceWire w;                                   // who is in the Seam still has the place where he died
            if (Present(p) && PresenceOf(p, w) && w.area == c.map && std::hypot(w.pos[0] - c.pos[0], w.pos[1] - c.pos[1]) < c.radius + 5) return true;
        }
        for (const session::Update& u : session::All(kBoss)) {
            BossWire b;
            if (!u.data.empty() && Load(u.data[0], b) && b.active && b.map == c.map && std::hypot(b.pos[0] - c.pos[0], b.pos[1] - c.pos[1]) < kBossNear) return true;
        }
        return false;
    }
    // This game's craters as the table has them.
    void Same() {
        for (auto i = rows_.begin(); i != rows_.end();) {
            const CraterWire& c = i->second.c;
            const bool here = Here(c.place);
            if (c.gone) {
                if (here) { g_replay = true; Take(&c.place); g_replay = false; ++counters["removed"]; }
            } else if (told_.count(c.place)) {                // a newer one is on its way to the host
            } else if (here) {
                Each(true, [&](Record& r) {
                    if (r.place != c.place || r.flags & 2) return false;
                    if (MakeAlike(c, r.open, r.angle, r.birth)) ++counters["turned"];
                    return true;
                });
            } else if (!Over(c)) AddHere(c);
            else if (session::Host()) { session::Remove(Key(c.place)); i = rows_.erase(i); continue; }
            ++i;
        }
    }
    void AddHere(const CraterWire& c) {
        u8* m = Mgr ? *Mgr : nullptr;
        if (!m) return;
        Cs l(m + 0x12408);
        const i32 before = At<i32>(m, 0x12448);
        g_replay = true;
        Add(nullptr, c.pos, c.radius, kHeld, 0, &c.place, c.kind);
        g_replay = false;
        if (At<i32>(m, 0x12448) != before + 1) return;
        Record& r = At<Record*>(m, 0x12450)[before];          // the game takes the area and the time of now, and an angle by chance
        r.campaign = c.campaign;
        r.angle = c.angle;
        r.birth = c.birth;
        ++counters["added"];
    }

    std::map<PlayerId, Allowance> from_;                      // host: how many new ones each may still tell of
    std::map<Guid, Row> rows_;
    std::map<Guid, Told> told_;                               // guest: made here, and not in the table yet
    u64 world_ = 0, next_ms_ = 0;
    bool ready_ = false;
} g_craters;
} // namespace
} // namespace st2
