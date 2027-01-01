// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The chiral network and the facilities: small tables of the game, read twice a second. The host's numbers count; what a guest's game
// adds by itself (a facility connected, points earned) goes to the host as a wish.
#include <set>

#include "campaign.hpp"
#include "campaign_missions.hpp"

namespace st2::campaign {

inline bind::Var<u8**> QpidSystem{"campaign", "g_QpidSystem"};
inline bind::Fn<u8*(u8* impl, u32 id)> QpidFind{"campaign", "QpidFind"};
inline bind::Fn<void(u8* impl, u32 id, u8 state)> QpidSetState{"campaign", "QpidSetState"};
inline bind::Fn<void(u8* impl, u32 id, u8 level)> QpidSetBandwidth{"campaign", "QpidSetBandwidthLevel"};
inline bind::Var<u8*> HouseholdManager{"campaign", "g_HouseholdManager"};
inline bind::Fn<u64(void*, u8* household)> HouseholdLevelUp{"campaign", "HouseholdLevelUp"};               // at once, with the notice
inline bind::Fn<u64(u8* manager, u8* household, u8 results)> HouseholdRaise{"campaign", "HouseholdRaise"};   // as the results screen does

inline bind::Fn<u64(void* x, const u8* request)> HouseholdAddPoints{"campaign", "HouseholdAddFriendship"};      // the only place that adds any
inline bind::Fn<void(u8* graph, const u8* delivery)> OrderPoints{"campaign", "MissionPlainPoints"};

// An order that is done gives its points in one game: that of the player who handed it in, else the host's. The amount goes by what lies on the
// terminal there, and by what is empty in the others. All that is given here, now or at the terminal's results, is told as this player's.
namespace ph {
inline std::mutex mx;
inline std::map<u32, i32> earned;             // by facility, not told yet
inline thread_local bool elsewhere = false;
inline decltype(HouseholdAddPoints)::Ptr o_add;
inline decltype(OrderPoints)::Ptr o_order;
inline i32 Points(u32 id);

inline u64 OnAdd(void* x, const u8* request) {
    if (elsewhere) return 1;
    const u8* h = request ? At<u8*>(request, 8) : nullptr;
    const u32 id = h ? At<u32>(h, 0x28) : 0;
    const i32 before = Points(id);
    const u64 r = o_add(x, request);
    if (!h) return r;
    const i32 more = Points(id) - before;
    if (more) { std::lock_guard l(mx); earned[id] += more; }
    return r;
}
inline void OnOrder(u8* graph, const u8* delivery) {
    elsewhere = mh::elsewhere;
    o_order(graph, delivery);
    elsewhere = false;
}
} // namespace ph

#pragma pack(push, 1)
struct QpidWire { u8 state = 0, bandwidth = 0; bool operator==(const QpidWire&) const = default; };
struct PointsWire { i32 points = 0, level = 0; bool operator==(const PointsWire&) const = default; };
struct QpidAsk { u32 no = 0, id = 0; QpidWire w; };
struct PointsAsk { u32 no = 0, id = 0; i32 add = 0, level = 0; };     // what this player alone earned, and the level it brought here
#pragma pack(pop)

template <class W> struct Place {
    W here, table;
    bool seen = false, has = false, made = false;
    i32 top = 0;                     // facility: the highest level reached here in this world. Each level gives its reward once
    u64 odd_since = 0, next = 0;
};

class Places {
public:
    bool Setup() { return hook::Install(HouseholdAddPoints, ph::OnAdd, &ph::o_add) && hook::Install(OrderPoints, ph::OnOrder, &ph::o_order); }
    static i32 PointsOf(u32 id) { const u8* r = Record(id); return r ? At<i32>(r, 8) : 0; }
    void SessionStart() {
        for (auto& [id, p] : qpids_) p.has = p.made = false;
        for (auto& [id, p] : homes_) p.has = p.made = false;
        // A question or its answer may be lost with the line. The host knows by its number one he has already served.
        for (const auto& [no, q] : qpid_open_) Tell(kHost, kAskQpid, q);
        for (const auto& [no, q] : points_open_) Tell(kHost, kAskPoints, q);
        for (const auto& u : session::All(kQpid)) Learn(qpids_, u);
        for (const auto& u : session::All(kHousehold)) Learn(homes_, u);
    }
    void NewWorld(bool loaded) {
        if (!loaded) return;         // another area: the tables are the same, and so are the questions
        last_scan_ = 0;
        for (auto& [id, p] : qpids_) p.seen = false, p.odd_since = 0;
        for (auto& [id, p] : homes_) p.seen = false, p.odd_since = 0;
        qpid_open_.clear();
        points_open_.clear();
        qpid_asks_.clear();
        point_asks_.clear();
        served_.clear();
        std::lock_guard l(ph::mx);
        ph::earned.clear();
    }
    void OnAsk(PlayerId from, const QpidAsk& q) {
        if (!Sane(q.w)) { Count("places_refused")++; Tell(from, kAnswerPlace, Answer{q.no, 0}); return; }
        if (qpid_asks_.size() < kMostAsks && Fresh(from, q.no)) qpid_asks_.push_back({from, q});     // not heard: he asks again with the next line
    }
    void OnAsk(PlayerId from, const PointsAsk& q) {
        if (!SaneEarned(q.add)) { Count("places_refused")++; Tell(from, kAnswerPlace, Answer{q.no, 0}); return; }
        if (point_asks_.size() >= kMostAsks || !Fresh(from, q.no)) return;
        point_asks_.push_back({from, q});
        Log("campaign: %s earned %d with %08x, level %d", session::Name(from).c_str(), q.add, q.id, q.level);
    }
    void OnAnswer(const Answer& w) {
        const auto one = [&](auto& open, auto& places) {
            const auto i = open.find(w.no);
            if (i == open.end()) return;
            places[i->second.id].odd_since = 0;      // the table with it is on its way
            open.erase(i);
            if (!w.ok) Count("places_refused")++;
        };
        one(qpid_open_, qpids_);
        one(points_open_, homes_);
    }

    void Before() {
        for (const auto& u : session::Updates(kQpid)) Learn(qpids_, u);
        for (const auto& u : session::Updates(kHousehold)) Learn(homes_, u);
        if (!g_f.acting || !g_f.settled || !g_f.quiet || g_f.now < next_apply_) return;
        next_apply_ = g_f.now + 500;
        if (g_f.host) { Decide(); return; }
        if (!g_f.guest) return;
        u8* q = Qpids();
        for (auto& [id, p] : qpids_) {
            if (!Behind(p, qpid_open_, id)) continue;
            if (g_f.now < p.next || (!Granted(p.table, p.here) && g_f.now - p.odd_since < 4000)) continue;
            const u8* unit = q ? QpidFind(q, id) : nullptr;
            if (!unit || !(Wire(unit) == p.here)) continue;      // it moved on: the next look at it tells the host
            p.next = g_f.now + 5000;
            if (p.here.state != p.table.state) QpidSetState(q, id, p.table.state);
            if (p.here.bandwidth != p.table.bandwidth) QpidSetBandwidth(q, id, p.table.bandwidth);
            p.here = p.table;
            Count("qpids_applied")++;
        }
        for (auto& [id, p] : homes_) {
            if (!Behind(p, points_open_, id) || (!Granted(p.table, p.here) && g_f.now - p.odd_since < 4000)) continue;
            u8* r = Record(id);
            if (!r || !(Points(r) == p.here)) continue;
            i32& level = At<i32>(r, 0xC);
            At<i32>(r, 8) = p.table.points;
            level = RewardedUpTo(level, p.top, p.table.level);
            if (p.table.level > level) Raise(id);      // with what the facility now offers
            p.top = std::max({p.top, level, p.table.level});      // it goes as high as the points allow, perhaps higher than the table, with every reward
            level = p.table.level;
            p.here = p.table;
            p.odd_since = 0;
            Count("households_applied")++;
        }
    }
    void After() {
        // After a load the host's table shows the world that is gone until this has looked once: that waits for no scene to end.
        if (!g_f.acting || !g_f.settled || !(g_f.quiet || (g_f.host && !last_scan_)) || g_f.now < next_scan_) return;
        next_scan_ = g_f.now + 500;
        // What he alone earned is told as such, whatever others earn there meanwhile: a total of his would swallow theirs.
        std::map<u32, i32> earned;
        { std::lock_guard l(ph::mx); earned.swap(ph::earned); }
        last_scan_ = g_f.now;
        EachQpid([&](u32 id, const QpidWire& w) {
            auto& p = qpids_[id];
            if (g_f.guest && p.seen && (w.state == 2 && p.here.state != 2 ? 1 : w.bandwidth > p.here.bandwidth) && !(p.has && w == p.table)) {
                Ask(kAskQpid, qpid_open_, QpidAsk{0, id, w});
                Count("qpids_asked")++;
            }
            p.here = w;
            p.seen = true;
            if (g_f.host) Publish(kQpid, id, p);
        });
        EachHome([&](u32 id, const PointsWire& w) {
            auto& p = homes_[id];
            const auto e = earned.find(id);
            const i32 more = e == earned.end() ? 0 : e->second;
            if (g_f.guest && (more || (p.seen && w.level > p.here.level && !(p.has && Granted(p.table, w))))) {
                Ask(kAskPoints, points_open_, PointsAsk{0, id, more, w.level});
                Count("points_asked")++;
            }
            p.top = p.seen ? std::max(p.top, w.level) : w.level;
            p.here = w;
            p.seen = true;
            if (g_f.host) Publish(kHousehold, id, p);
        });
    }

    u64 HashQpids(bool table) const { u64 h = 0; for (const auto& [id, p] : qpids_) if (p.has) { const auto& w = table ? p.table : p.here; h ^= Mix(Mix(id, w.state), w.bandwidth); } return h; }
    u64 HashHomes(bool table) const { u64 h = 0; for (const auto& [id, p] : homes_) if (p.has) { const auto& w = table ? p.table : p.here; h ^= Mix(Mix(id, static_cast<u32>(w.points)), static_cast<u32>(w.level)); } return h; }
    std::string State() const {
        const auto one = [](const auto& m) {
            i64 has = 0, differ = 0;
            for (const auto& [id, p] : m) if (p.has) { ++has; if (!(p.here == p.table)) ++differ; }
            return Json().Int("shared", has).Int("differ", differ).Object();
        };
        i64 connected = 0;
        for (const auto& [id, p] : qpids_) connected += p.here.state == 2;
        return Json().Int("connected", connected).Raw("network", one(qpids_)).Raw("facilities", one(homes_)).Int("places_asked", static_cast<i64>(qpid_open_.size() + points_open_.size()))
            .Int("places_to_decide", static_cast<i64>(qpid_asks_.size() + point_asks_.size())).Fields();
    }
    std::string ListQpids() const {
        return "\"qpids\":" + JsonList(qpids_, [](const auto& x) {
            Json j;
            j.Int("id", x.first).Int("state", x.second.here.state).Int("bandwidth", x.second.here.bandwidth);
            if (x.second.has) j.Str("table", Fmt("%u/%u", x.second.table.state, x.second.table.bandwidth));
            return j.Object();
        });
    }
    std::string ListHomes() const {
        return "\"households\":" + JsonList(homes_, [](const auto& x) {
            Json j;
            j.Int("id", x.first).Int("points", x.second.here.points).Int("level", x.second.here.level).Int("top", x.second.top);
            if (x.second.has) j.Str("table", Fmt("%d/%d", x.second.table.points, x.second.table.level));
            return j.Object();
        });
    }
    std::string PressQpid(u32 id, u8 state, int bandwidth) {
        u8* q = Qpids();
        if (!q || !QpidFind(q, id)) return "no such unit";
        QpidSetState(q, id, state);
        if (bandwidth >= 0) QpidSetBandwidth(q, id, static_cast<u8>(bandwidth));
        return {};
    }
    std::string PressPoints(u32 id, i32 add) {      // as this player would earn them
        const i32 before = PointsOf(id);
        if (!Add(id, add)) return "no such facility";
        std::lock_guard l(ph::mx);
        ph::earned[id] += PointsOf(id) - before;
        return {};
    }

private:
    template <class Q> struct Asked { PlayerId from; Q q; };
    static constexpr std::size_t kMostAsks = 1024;
    // What a game can have: levels 0 to 5. The game walks through every level between the one here and the one it is told (docs/re/missions.md 4.1).
    static bool Sane(const QpidWire& w) { return w.bandwidth <= 5; }
    static bool Sane(const PointsWire& w) { return w.level >= 0 && w.level <= 10 && std::abs(i64{w.points}) < 100000000; }

    static QpidWire Wire(const u8* unit) { return {At<u8>(unit, 0x60), At<u8>(unit, 0x74)}; }
    static PointsWire Points(const u8* record) { return {At<i32>(record, 8), At<i32>(record, 0xC)}; }
    static u8* Qpids() { return QpidSystem && *QpidSystem ? reinterpret_cast<u8*>(**QpidSystem) : nullptr; }
    template <class F> static void EachQpid(F f) {
        u8* q = Qpids();
        if (!q) return;
        for (const u32 at : {0x18u, 0x08u}) {
            const u8* e = At<u8*>(q, at);
            const i32 cap = At<i32>(q, at + 0xC);
            for (i32 i = 0; e && i < cap && i < 1 << 16; ++i, e += 0xF0) if (At<u32>(e, 0xE0)) f(At<u32>(e, 0xD0), Wire(e));
        }
    }
    // What this game has done for a facility: the manager's map 0x78, by the facility's number.
    static u8* Record(u32 id) {
        u8* found = nullptr;
        EachEntry(0x78, [&](u32 key, u8* r) { if (key == id) found = r; });
        return found;
    }
    // The facility itself. The map 0x38 goes by its terminals, of which one facility may have several: the number is in the facility.
    static u8* Household(u32 id) {
        u8* found = nullptr;
        EachEntry(0x38, [&](u32, u8* h) { if (!found && At<u32>(h, 0x28) == id) found = h; });
        return found;
    }
    template <class F> static void EachEntry(u32 map, F f) {
        u8* m = HouseholdManager ? *HouseholdManager : nullptr;
        const u8* e = m ? At<u8*>(m, map) : nullptr;
        const i32 cap = m ? At<i32>(m, map + 0xC) : 0;
        for (i32 i = 0; e && i < cap && i < 1 << 16; ++i, e += 0x18) if (u8* v = At<u32>(e, 0x10) ? At<u8*>(e, 0) : nullptr) f(At<u32>(e, 8), v);
    }
    template <class F> static void EachHome(F f) { EachEntry(0x78, [&](u32 id, u8* r) { f(id, Points(r)); }); }
    // The level that follows from the points, in the way this facility does it.
    static void Raise(u32 id) {
        u8* h = Household(id);
        if (!h) return;
        if (At<u8>(h, 0x5A)) HouseholdLevelUp(nullptr, h); else HouseholdRaise(*HouseholdManager, h, 1);
    }
    // As the game adds them: within the facility's own bounds, then the level that follows.
    static bool Add(u32 id, i32 add) {
        u8 *r = Record(id), *h = Household(id);
        if (!r || !h) return false;
        const i32 lo = At<i32>(h, 0x60), hi = At<i32>(h, 0x40);
        At<i32>(r, 8) = static_cast<i32>(std::min<i64>(std::max<i64>(i64{At<i32>(r, 8)} + add, lo), std::max(lo, hi)));
        if (At<u8>(h, 0x5A)) HouseholdLevelUp(nullptr, h);
        return true;
    }
    // Guest: a question stays open until the host answers, however long he is in a scene. Till then this game keeps what it has.
    template <class Q> void Ask(AskKind kind, std::map<u32, Q>& open, Q q) {
        if (!ask_no_) Random(reinterpret_cast<u8*>(&ask_no_), sizeof ask_no_);      // nobody else's, nor those of this player before his game was restarted
        q.no = ++ask_no_;
        open.emplace(q.no, q);
        Tell(kHost, kind, q);
    }
    // Guest: this game differs from the table and is to follow it. odd_since: since when.
    template <class W, class Q> static bool Behind(Place<W>& p, const std::map<u32, Q>& open, u32 id) {
        const bool differs = p.has && p.seen && !(p.here == p.table);
        if (!differs || (!Granted(p.table, p.here) && std::any_of(open.begin(), open.end(), [&](const auto& x) { return x.second.id == id; }))) { p.odd_since = 0; return false; }
        if (!p.odd_since) p.odd_since = g_f.now;
        return true;
    }
    // Host: is this question new? One that was served before the line broke only gets its answer again. The number alone tells: a player who
    // was away for long may come back under another one.
    bool Fresh(PlayerId from, u32 no) {
        if (served_.contains(no)) { Tell(from, kAnswerPlace, Answer{no, 1}); return false; }
        const auto waits = [&](auto& v) { for (auto& a : v) if (a.q.no == no) { a.from = from; return true; } return false; };
        return !waits(qpid_asks_) && !waits(point_asks_);
    }
    template <class W> static void Learn(std::map<u32, Place<W>>& m, const session::Update& u) {
        W w;
        if (session::HostRole() || u.removed || !Unpack(u, 0, w) || !Sane(w)) return;
        auto& p = m[static_cast<u32>(u.id())];
        p.table = w;
        p.has = true;
        p.odd_since = 0;
    }
    static bool Granted(const QpidWire& table, const QpidWire& here) { return table.state >= here.state && table.bandwidth >= here.bandwidth; }
    static bool Granted(const PointsWire& table, const PointsWire& here) { return table.points >= here.points && table.level >= here.level; }
    template <class W> static void Publish(u8 type, u32 id, Place<W>& p) {
        if ((!p.has && p.here == W{}) || (p.has && p.here == p.table)) return;
        const ObjKey k = MakeKey(type, id);
        if (!p.made && !(p.made = session::Create(k))) return;
        if (!session::Put(k, 0, p.here)) return;
        p.table = p.here;
        p.has = true;
        Count("places_published")++;
    }
    // The table is told before the asking game: its answer lets it follow the table again.
    template <class W> void Served(PlayerId from, u32 no, u8 type, u32 id, std::map<u32, Place<W>>& places, const W& now) {
        auto& p = places[id];
        p.here = now;
        p.seen = true;
        Publish(type, id, p);
        if (served_.size() > 20000) served_.clear();
        served_.insert(no);
        Tell(from, kAnswerPlace, Answer{no, 1});
    }
    void Decide() {
        u8* q = Qpids();
        for (int n = 0; n < 64 && !qpid_asks_.empty(); ++n) {
            const auto [from, a] = qpid_asks_.front();
            qpid_asks_.pop_front();
            const u8* unit = q ? QpidFind(q, a.id) : nullptr;
            if (!unit) { Tell(from, kAnswerPlace, Answer{a.no, 0}); continue; }
            if (a.w.state == 2 && At<u8>(unit, 0x60) != 2) QpidSetState(q, a.id, 2);
            if (a.w.bandwidth > At<u8>(unit, 0x74)) QpidSetBandwidth(q, a.id, a.w.bandwidth);
            Count("qpids_taken")++;
            Served(from, a.no, kQpid, a.id, qpids_, Wire(unit));
        }
        for (int n = 0; n < 64 && !point_asks_.empty(); ++n) {
            const auto [from, a] = point_asks_.front();
            point_asks_.pop_front();
            const u8* r = Record(a.id);
            if (!r) { Tell(from, kAnswerPlace, Answer{a.no, 0}); continue; }
            if (a.add && Add(a.id, a.add)) Count("points_taken")++;
            if (a.level > At<i32>(r, 0xC)) { Raise(a.id); Count("levels_taken")++; }
            Served(from, a.no, kHousehold, a.id, homes_, Points(r));
        }
    }

    std::map<u32, Place<QpidWire>> qpids_;
    std::map<u32, Place<PointsWire>> homes_;
    std::map<u32, QpidAsk> qpid_open_;                // guest: not answered yet, by number
    std::map<u32, PointsAsk> points_open_;
    std::deque<Asked<QpidAsk>> qpid_asks_;            // host: to decide
    std::deque<Asked<PointsAsk>> point_asks_;
    std::set<u32> served_;                            // host: the questions carried out in this world
    u32 ask_no_ = 0;
    u64 next_apply_ = 0, next_scan_ = 0, last_scan_ = 0;
};
inline i32 ph::Points(u32 id) { return Places::PointsOf(id); }

} // namespace st2::campaign
