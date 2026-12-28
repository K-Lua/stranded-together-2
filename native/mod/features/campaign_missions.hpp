// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Orders. Every request in the game, whoever makes it, ends in one queue; on a guest the requests are taken out of it and sent to the
// host, whose game decides. What then happened there is state in the table, and every game is brought to it with the game's own requests.
#include "campaign.hpp"

namespace st2::campaign {

inline bind::Var<u8*> MissionSystem{"campaign", "g_DSMissionSystem"};
inline bind::Fn<u8*(void* system, u64 id)> MissionInfoById{"campaign", "MissionInfoById"};
inline bind::Fn<bool(u8* ctrl, u8* info, const u32* args, const Guid* section, u8 when_stable)> RequestStart{"campaign", "MissionRequestStartInSection"};
inline bind::Fn<bool(u8* ctrl, u8* info, u32 arg)> RequestSuccess{"campaign", "MissionRequestSuccess"};
inline bind::Fn<void(u8* ctrl, u8* info, u32 reason)> RequestFail{"campaign", "MissionRequestFail"};
inline bind::Fn<void(u8* ctrl, u8* info, u32 flags)> RequestCancel{"campaign", "MissionRequestCancel"};
inline bind::Fn<void(u8* ctrl, u8* info, u32 arg)> RequestReset{"campaign", "MissionRequestReset"};
inline bind::Fn<bool(u8* ctrl, u8 idx)> MissionBusy{"campaign", "MissionBusyGate"};
inline bind::Fn<void(u8* ctrl)> ProcessRequests{"campaign", "MissionProcessRequests"};
inline bind::Fn<u64(u64, u8* info, const u8* req)> MissionStart{"campaign", "MissionStart"};
inline bind::Fn<u64(u64, u8* info, u8 kind, const u8* req)> MissionEnd{"campaign", "MissionEnd"};
inline bind::Fn<u64(u64, u8* info, const u8* req)> MissionSucceed{"campaign", "MissionSucceed"};
inline bind::Fn<void(u8* info, u8 notify)> MissionReopen{"campaign", "MissionReopen"};
inline bind::Fn<void(u8* info)> MissionMarkOpened{"campaign", "MissionMarkOpened"};
inline bind::Fn<void(u64, u8* info)> MissionResumeFrom90{"campaign", "MissionResumeFrom90"};      // both: back to 20, as the game does when the cargo is in order
inline bind::Fn<void(u64, u8* info)> MissionResumeFrom100{"campaign", "MissionResumeFrom100"};

inline bind::Fn<void(u64, u8* info, void* out)> CargoCheck{"campaign", "MissionCargoCheck"};
inline bind::Fn<u32(u64, u64 mission, void* out)> CargoRead{"campaign", "MissionCargoRead"};
inline bind::Fn<void(u64, u64 mission, u64 piece)> CargoRegister{"campaign", "MissionCargoRegister"};
inline bind::Var<u8*> CargoManager{"cargo", "BaggageManagerPtr"};

enum Op : u8 { kNone = 0, kStart = 1, kCancel = 3, kFail = 4, kSuccess = 5, kOpen = 7 };   // the game's numbers; 7 is ours
inline const char* OpName(u8 op) { static const char* const n[] = {"none", "start", "2", "cancel", "fail", "success", "reset", "open"}; return op < 8 ? n[op] : "?"; }

#pragma pack(push, 1)
struct Act { u64 id = 0; u8 op = 0; PlayerId by = kNobody; u32 arg = 0; i32 arg2 = -1; Guid section; };
struct ActWire { u32 seq = 0; Act a; };                       // field 1: what last happened to it
struct MissionWire {                                          // field 0
    u64 id = 0; u8 open = 0, order = 0; u16 run = 0, starts = 0, successes = 0;
    bool operator==(const MissionWire&) const = default;
};
struct MissionAsk { u32 no = 0; Act a; };
#pragma pack(pop)

inline bool Active(u16 run) { return run == 20 || run == 90 || run == 100; }   // in progress, cargo missing, cargo handed over
// Races and VR training are one player's own, and what comes from the online service cannot come in a session. Lost cargo: campaign_lost.hpp.
inline bool Synced(u64 id) {
    const unsigned t = id >> 32 & 0x3F;
    return (id & 0x1FFFFFFF) && !(id >> 55) && (t == 1 || t == 2 || t == 3 || t == 4 || t == 8 || t == 9 || t == 17 || t == 18 || t == 19 || (g_untried.lost_orders && IsLost(id)));
}

// ---- shared with the hooks, which may run on any thread
namespace mh {
struct Ticket { u64 id; u8 op; PlayerId by; u64 until; bool counts = true; };      // counts: here its points are given, not in the game that asked
struct Done { Act a; bool ours; };
inline std::mutex mx;
inline std::vector<Ticket> pass, expected;    // requests of ours: the queue lets them through; what they cause is not news
inline std::vector<Act> held;                 // guest: taken out of the queue
inline std::vector<Done> done;                // what really happened
inline std::map<u64, Guid> sections;          // the mission section a start named
inline std::atomic<bool> hold{false}, watch{false}, dying{false}, live{false}, dark{false};   // watch: other players depend on this one's orders. dark: a guest's picture is, in a scene perhaps
inline std::atomic<u32> swallowed{0}, unshelved{0};
inline std::map<u64, u64> shelf;              // orders others began while this player stood at a terminal, and when
inline std::atomic<u64> terminal_ms{0};       // when he was last there
inline decltype(ProcessRequests)::Ptr o_process;
inline decltype(MissionStart)::Ptr o_start;
inline decltype(MissionEnd)::Ptr o_end;
inline decltype(MissionSucceed)::Ptr o_succeed;
inline decltype(RequestStart)::Ptr o_request;
inline decltype(CargoCheck)::Ptr o_check;
inline std::function<void(bool begun)> follows;      // around the start of an order that this game only follows
inline std::function<void(u64 id)> starts;           // before the start of any
inline thread_local bool elsewhere = false;          // the order that succeeds right now gives its points in another game

inline bool Take(std::vector<Ticket>& v, u64 id, u8 op, PlayerId& by, bool* counts = nullptr) {
    const u64 now = NowMs();
    std::erase_if(v, [&](const Ticket& t) { return t.until < now; });
    for (auto i = v.begin(); i != v.end(); ++i) if (i->id == id && i->op == op) { by = i->by; if (counts) *counts = i->counts; v.erase(i); return true; }
    return false;
}
// Read when it matters: the bit and the request to fail often come in the same frame.
inline bool Dying() {
    if (!watch) return false;
    const u8* gs = game::GameState ? *game::GameState : nullptr;
    constexpr u64 bits = 1ull << 14 | 1ull << 15 | 1ull << 18 | 1ull << 41 | 1ull << 42;
    return dying || (gs && At<u64>(gs, 0x160) & bits);
}
inline void OnProcess(u8* ctrl) {
    if ((hold || watch) && At<i32>(ctrl, 0x10) > 0) {
        const bool down = Dying();
        {
            const HoldSrw hold_queue(ctrl + 0x70, HoldSrw::exclusive);
            std::lock_guard l(mx);
            const i32 n = At<i32>(ctrl, 0x10);
            u8* e = At<u8*>(ctrl, 0x18);
            for (i32 i = 0; e && i < n && i < 4096; ++i, e += 0x18) {
                Act a;
                a.id = At<u64>(e, 0);
                a.op = static_cast<u8>(At<u16>(e, 8));
                a.arg = At<u32>(e, 0xC);
                a.arg2 = At<i32>(e, 0x10);
                PlayerId by;
                if ((a.op != kStart && a.op != kCancel && a.op != kFail && a.op != kSuccess) || !Synced(a.id) || Take(pass, a.id, a.op, by)) continue;
                if (a.op == kStart && IsLost(a.id)) continue;       // the host does not have it yet: campaign_lost.hpp
                if (a.op == kFail && down) ++swallowed;       // one player's death is not the end of the order for the others
                // Handed in at a terminal (bit 0): the terminal waits only a moment for the order to end, and else leaves the cargo with him. So it ends
                // here at once, and the host is told to follow (After). Over a line of 240 ms the answer came too late.
                else if (!hold || (a.op == kSuccess && a.arg & 1)) continue;
                else {
                    if (const auto s = sections.find(a.id); a.op == kStart && s != sections.end()) { a.section = s->second; sections.erase(s); }
                    held.push_back(a);
                }
                At<u64>(e, 0) = 0;                             // as the game itself strikes out an entry
                At<u16>(e, 8) = 0;
                At<u32>(e, 0xC) = 0;
                At<i32>(e, 0x10) = -1;
            }
        }
    }
    o_process(ctrl);
}
inline bool Happened(u8* info, u8 op, const u8* req, bool* counts = nullptr) {      // did this game only follow the table?
    if (!(live || (dark && op == kSuccess)) || !info || !Synced(At<u64>(info, 0x28))) return false;      // a journey to another area may take orders down, but never ends one well
    Done d{};
    d.a.id = At<u64>(info, 0x28);
    d.a.op = op;
    if (req) { d.a.arg = At<u32>(req, 0xC); d.a.arg2 = At<i32>(req, 0x10); }
    std::lock_guard l(mx);
    if (const auto s = sections.find(d.a.id); op == kStart && s != sections.end()) { d.a.section = s->second; sections.erase(s); }
    d.ours = Take(expected, d.a.id, op, d.a.by, counts);
    if (op != kStart) shelf.erase(d.a.id);
    else if (d.ours && d.a.by != g_f.self && NowMs() - terminal_ms < 1000) shelf[d.a.id] = NowMs();
    if (done.size() < 512) done.push_back(d);
    return d.ours;
}
// A terminal has the cargo of every order it offers on its shelf. Who heads out leaves there what he did not choose, and that is thrown away: for
// an order that another player began meanwhile it counted as lost, and the order failed for everybody. Its pieces are in use, by the others.
inline void OnCargoCheck(u64 x, u8* info, void* out) {
    const u64 id = At<u64>(info, 0x28);
    bool there = false;
    { std::lock_guard l(mx); there = live && shelf.contains(id) && LeftOnShelf(NowMs(), terminal_ms); }
    if (there) {
        struct { struct { u64 piece, a; u8 state, b[7]; u64 c; } v[127]; i32 n; u8 rest[12]; } r{};
        static_assert(offsetof(decltype(r), n) == 0xFE0);
        CargoRead(0, id, &r);
        for (i32 i = 0; i < r.n && i < 127; ++i) if (r.v[i].state == 0x1E || r.v[i].state == 0x32) { CargoRegister(0, id, r.v[i].piece); ++unshelved; }
    }
    o_check(x, info, out);
}
inline u64 OnStart(u64 x, u8* info, const u8* req) {
    const bool ours = Happened(info, kStart, req) && hold;
    if (ours) follows(false);
    if (live && info) starts(At<u64>(info, 0x28));
    const u64 r = o_start(x, info, req);
    if (ours) follows(true);
    return r;
}
inline u64 OnEnd(u64 x, u8* info, u8 kind, const u8* req) { Happened(info, kind ? kCancel : kFail, req); return o_end(x, info, kind, req); }
inline u64 OnSucceed(u64 x, u8* info, const u8* req) {
    bool counts = true;
    elsewhere = Happened(info, kSuccess, req, &counts) && !counts;
    const u64 r = o_succeed(x, info, req);
    elsewhere = false;
    return r;
}
inline bool OnRequestStart(u8* ctrl, u8* info, const u32* args, const Guid* section, u8 when_stable) {
    const u64 id = info ? At<u64>(info, 0x28) : 0;
    const bool named = section && *section && Synced(id);
    if (id) { std::lock_guard l(mx); if (named) sections[id] = *section; else sections.erase(id); }
    const bool ok = o_request(ctrl, info, args, section, when_stable);
    if (named && !ok && !when_stable) { std::lock_guard l(mx); sections.erase(id); }     // a later start must not inherit it
    return ok;
}
} // namespace mh

class Missions {
    friend class Lost;
public:
    bool Setup() {
        return hook::Install(ProcessRequests, mh::OnProcess, &mh::o_process) && hook::Install(MissionStart, mh::OnStart, &mh::o_start) &&
               hook::Install(MissionEnd, mh::OnEnd, &mh::o_end) && hook::Install(MissionSucceed, mh::OnSucceed, &mh::o_succeed) &&
               hook::Install(RequestStart, mh::OnRequestStart, &mh::o_request) && CargoRead && CargoRegister && hook::Install(CargoCheck, mh::OnCargoCheck, &mh::o_check) &&
               CargoManager;
    }
    void SessionStart() {
        for (auto& [id, r] : rows_) r.has = r.made = false;
        if (!session::HostRole()) rows_.clear();
        for (auto& [id, p] : pend_) p.sent = 0;      // what was on its way may be lost with the line: ask again
        asks_.clear();
        for (const auto& u : session::All(kMission)) Learn(u);
    }
    void NewWorld(bool loaded) {   // loaded: another state of the world, not just another area
        if (loaded) {      // what was asked, here or by others, belongs to the world that is gone, perhaps to another host's
            pend_.clear();
            kept_.clear();
            locals_.clear();
            asks_.clear();
            std::lock_guard l(mh::mx);
            mh::pass.clear();
            mh::expected.clear();
            mh::sections.clear();
            mh::shelf.clear();
            mh::done.clear();
        }
        for (auto& [id, r] : rows_) r.tries = 0, r.next = 0, r.odd_since = 0;
    }

    static void Stopped() {      // nobody sends on what the hooks hold: from here on his orders are his own game's again
        mh::hold = mh::watch = mh::live = mh::dying = mh::dark = false;
        std::lock_guard l(mh::mx);
        mh::held.clear();
        mh::done.clear();
        mh::pass.clear();
        mh::expected.clear();
    }

    void Before() {
        for (const auto& u : session::Updates(kMission)) Learn(u);
        // A guest whose line is down still stands in the session's world: what he hands in, begins or gives up there is told when it is back.
        const bool apart = g_untried.offline_orders && !g_f.acting && session::GuestRole() && transfer::World(), alone = apart && g_world.in;
        mh::dark = apart && !alone;
        mh::live = g_f.acting || alone;
        mh::hold = g_f.acting && g_f.guest;
        mh::watch = alone || (g_f.acting && (g_f.guest || g_f.others));
        mh::dying = g_f.dying;
        Count("mission_death_fails") = mh::swallowed;
        Count("cargo_left_on_shelf") = mh::unshelved;
        if (g_world.bit(0)) mh::terminal_ms = g_f.now;
        else if (!LeftOnShelf(g_f.now, mh::terminal_ms)) { std::lock_guard l(mh::mx); mh::shelf.clear(); }
        if (!g_f.acting) {
            std::lock_guard l(mh::mx);
            mh::held.clear();
            if (!apart) mh::done.clear();
            told_ = false;
            return;
        }
        if (!told_) { told_ = true; TellDone(); }      // before the table, which does not know of it, takes it back
        if (g_f.host) Decide();
        else if (g_f.guest) Follow();
    }
    void After() {
        if (!g_f.acting) return;
        std::vector<Act> held;
        { std::lock_guard l(mh::mx); held.swap(mh::held); }
        for (const Act& a : held) Ask(a, "held");
        TellDone();
        Scan();
    }
    void TellDone() {
        std::vector<mh::Done> done;
        { std::lock_guard l(mh::mx); done.swap(mh::done); }
        for (std::size_t n = 0; n < done.size(); ++n) {
            mh::Done& d = done[n];
            Count("missions_happened")++;
            action_at_ = g_f.now;
            if (d.a.by == kNobody) d.a.by = g_f.self;
            Log("campaign: mission %s %s%s", Hex(d.a.id).c_str(), OpName(d.a.op), d.ours ? " (asked for by a player or the table)" : "");
            Row& r = rows_[d.a.id];
            if (g_f.guest && d.a.op == kFail && !d.ours && g_f.dying) { ++mh::swallowed; continue; }     // the table brings the order back
            // Given up and begun again while the line was down: for the others it never stopped.
            if (g_f.guest && !d.ours && (d.a.op == kFail || d.a.op == kCancel) && std::any_of(done.begin() + static_cast<std::ptrdiff_t>(n) + 1, done.end(), [&](const mh::Done& e) { return e.a.id == d.a.id && e.a.op == kStart; })) continue;
            if (g_f.host) { ++r.act.seq; r.act.a = d.a; r.act_new = true; if (u8* i = Info(d.a.id)) Publish(i); }
            else if (!d.ours && !(d.a.op == kStart && IsLost(d.a.id)) && (!r.has || Active(r.s.run) != (d.a.op == kStart))) {      // it got past the queue: the host shall follow
                if (d.a.op == kSuccess) d.a.arg |= 1;      // and need not give its points once more
                Ask(d.a, "happened here");
            }
        }
    }
    void OnAsk(PlayerId from, const MissionAsk& q) {
        for (Question& o : asks_) if (o.from == from && o.q.a.id == q.a.id && o.q.a.op == q.a.op) { o.q = q; return; }    // asked again
        if (asks_.size() < 1024) asks_.push_back({from, q});
    }
    void OnAnswer(const Answer& w) {
        for (auto i = pend_.begin(); i != pend_.end(); ++i) if (i->second.no == w.no) {
            i->second.answered = g_f.now;
            if (!w.ok) { Log("campaign: the host refused %s of %s", OpName(i->second.a.op), Hex(i->first).c_str()); Count("missions_refused")++; pend_.erase(i); }
            return;
        }
    }
    u64 action_at() const { return action_at_; }

    // Both games print the same number when their orders stand the same. table: the table; else what this game really has.
    u64 Hash(bool table) const {
        u64 h = 0;
        for (const auto& [id, r] : rows_) {
            if (!r.has) continue;
            MissionWire w = r.s;
            if (!table) { if (u8* i = Info(id)) w = Read(i); else w = {id}; }
            h ^= Mix(id, Digest(w));
        }
        return h;
    }
    std::string State() const {
        std::size_t shared = 0, active = 0, differ = 0;
        std::vector<std::string> on;
        for (const auto& [id, r] : rows_) {
            if (!r.has) continue;
            ++shared;
            if (Active(r.s.run)) { ++active; if (on.size() < 12) on.push_back(Hex(id)); }
            const u8* i = Info(id);
            if (!Same(i ? Read(i) : MissionWire{id}, r.s)) ++differ;
        }
        return Json().Int("shared", static_cast<i64>(shared)).Int("active", static_cast<i64>(active)).Int("differ", static_cast<i64>(differ))
            .Int("asked", static_cast<i64>(pend_.size())).Int("to_decide", static_cast<i64>(asks_.size())).Raw("running", JsonList(on, Quote)).Object();
    }
    std::string List(const std::string& what) const {   // active | open | done | differ | all | a part of the id
        std::vector<std::string> v;
        std::size_t n = 0;
        ForEach([&](u8* i) {
            const MissionWire w = Read(i);
            const auto r = rows_.find(w.id);
            const bool differ = r != rows_.end() && r->second.has && !Same(w, r->second.s);
            const bool show = what == "all" || (what == "active" ? Active(w.run) : what == "open" ? w.open == 1 || w.open == 2 : what == "done" ? w.successes > 0 || w.order == 4
                              : what == "differ" ? differ : Hex(w.id).find(what) != std::string::npos);
            if (show && ++n <= 60) v.push_back(One(w, r == rows_.end() ? nullptr : &r->second, differ));
        });
        if (what == "differ") for (const auto& [id, r] : rows_) if (r.has && !Info(id) && !Same(MissionWire{id}, r.s) && ++n <= 60) v.push_back(One(MissionWire{id}, &r, true));      // this game has no such order
        return Json().Int("count", static_cast<i64>(n)).Raw("missions", JsonList(v, [](const std::string& s) { return s; })).Fields();
    }
    std::string Show(u64 id) const {
        u8* i = Info(id);
        if (!i) return {};
        const auto r = rows_.find(id);
        return "\"mission\":" + One(Read(i), r == rows_.end() ? nullptr : &r->second, false);
    }
    // The game's own request, as its menus and scripts make it: on a guest it is held and sent to the host like any other.
    std::string Press(u8 op, u64 id, u32 arg) {
        u8 *c = Ctrl(), *i = Info(id);
        if (!c || !i) return "no such mission";
        const u32 args[2] = {arg, 0xFFFFFFFFu};
        static const Guid none{};
        const u16 run = At<u16>(i, 0x22);
        if (op == kStart ? run != 10 : !Active(run)) return Fmt("the mission is in state %u", run);
        if (MissionBusy(c, 0)) return "the game is busy with another mission request or scene";
        if (op == kStart && !RequestStart(c, i, args, &none, 0)) return "the game refused";
        if (op == kSuccess && !RequestSuccess(c, i, arg)) return "the game refused";
        if (op == kFail) RequestFail(c, i, arg);
        if (op == kCancel) RequestCancel(c, i, arg);
        return {};
    }

private:
    struct Row {
        MissionWire s;                 // the table
        ActWire act;
        bool has = false, made = false, act_new = false;
        u64 next = 0, odd_since = 0;   // guest: not before; since when this game differs
        unsigned tries = 0;
    };
    struct Pend { u32 no; Act a; u64 t, sent = 0, answered = 0; };
    struct Question { PlayerId from; MissionAsk q; u64 first = 0, queued = 0, next = 0; u16 starts = 0; };
    struct Local { u8 open = 0; u64 orphan_since = 0; };

    static u8* Impl() { return MissionSystem && *MissionSystem ? At<u8*>(*MissionSystem, 0x10) : nullptr; }
    static u8* Ctrl() { u8* i = Impl(); return i ? i + 0x210 : nullptr; }
    static u8* Info(u64 id) { return Impl() ? MissionInfoById(*MissionSystem, id) : nullptr; }
    static MissionWire Read(const u8* i) {
        MissionWire w;
        w.id = At<u64>(i, 0x28);
        w.open = At<u8>(i, 0x20);
        w.order = At<u8>(i, 0x21);
        w.run = At<u16>(i, 0x22);
        w.starts = At<u16>(i, 0x30);
        w.successes = At<u16>(i, 0x32);
        return w;
    }
    // How often it was begun and for how long it still cools down are each game's own.
    static bool Same(const MissionWire& a, const MissionWire& b) {
        return Digest(a) == Digest(b);
    }
    // While it runs the rest follows from how it ends. Once lost cargo is handed in, its order is forgotten, sooner or later.
    static u64 Digest(const MissionWire& w) { return Active(w.run) ? 1 : IsLost(w.id) ? 2 : 2ull | static_cast<u64>(w.open) << 8 | static_cast<u64>(w.order) << 16 | static_cast<u64>(w.successes) << 24; }
    static bool Untouched(const MissionWire& w) { return !w.open && !w.order && (w.run == 0 || w.run == 10) && !w.successes; }
    template <class F> static void ForEach(F f) {
        u8* impl = Impl();
        if (!impl) return;
        const i32 n = At<i32>(impl, 0x38);
        u8** v = At<u8**>(impl, 0x40);
        for (i32 i = 0; v && i < n && i < 20000; ++i) if (v[i] && Synced(At<u64>(v[i], 0x28))) f(v[i]);
    }
    bool Runs(u64 id) const { const auto r = rows_.find(id); return r != rows_.end() && r->second.has && Active(r->second.s.run); }      // for all
    bool Known(u64 id) const { const auto r = rows_.find(id); return r != rows_.end() && r->second.has; }
    void Keep(u64 id, u64 until) { kept_[id] = until; }      // the host is asked to make this order: it is no orphan
    static std::string One(const MissionWire& w, const Row* r, bool differ) {
        Json j;
        j.Str("id", Hex(w.id)).Int("type", w.id >> 32 & 0x3F).Int("open", w.open).Int("order", w.order).Int("run", w.run).Int("starts", w.starts).Int("successes", w.successes);
        if (r && r->has) j.Str("table", Fmt("%u/%u/%u/%u", r->s.open, r->s.order, r->s.run, r->s.successes)).Str("last", OpName(r->act.a.op)).Int("by", r->act.a.by).Int("seq", r->act.seq);
        if (differ) j.Bool("differ", true);
        return j.Object();
    }
    void Learn(const session::Update& u) {
        if (session::HostRole() || u.removed) return;
        MissionWire w;
        if (!Unpack(u, 0, w)) return;
        Row& r = rows_[w.id];
        r.s = w;
        r.has = true;
        r.tries = 0;
        Unpack(u, 1, r.act);
        dirty_ = true;
    }

    // ---- host
    void Publish(u8* info) {
        const MissionWire w = Read(info);
        Publish(w);
    }
    void Publish(const MissionWire& w) {
        Row& r = rows_[w.id];
        if (!r.has && !r.act_new && Untouched(w)) return;
        if (r.has && !r.act_new && r.s == w) return;
        const ObjKey k = MakeKey(kMission, w.id);
        if (!r.made && !(r.made = session::Create(k))) return;
        if (r.act.seq && !session::Put(k, 1, r.act)) return;
        if (!session::Put(k, 0, w)) return;
        r.s = w;
        r.has = true;
        r.act_new = false;
        Count("missions_published")++;
    }
    static void Expect(u64 id, u8 op, PlayerId by, bool counts = true) {
        std::lock_guard l(mh::mx);
        const mh::Ticket t{id, op, by, NowMs() + 3000, counts};
        mh::pass.push_back(t);
        mh::expected.push_back(t);
    }
    static void Unexpect(u64 id, u8 op) {        // the game refused: the next request of that kind is not ours
        std::lock_guard l(mh::mx);
        for (auto* v : {&mh::pass, &mh::expected})
            for (auto t = v->rbegin(); t != v->rend(); ++t) if (t->id == id && t->op == op) { v->erase(std::next(t).base()); break; }
    }
    // Success and reset are only taken while the order simply runs. Whether its cargo is in order is each game's own matter.
    static void Resume(u8* i) {
        const u16 run = At<u16>(i, 0x22);
        if (run == 90) MissionResumeFrom90(0, i);
        if (run == 100) MissionResumeFrom100(0, i);
    }
    static bool Succeed(u8* c, u8* i, u32 arg, PlayerId by, bool counts) {
        const u64 id = At<u64>(i, 0x28);
        Resume(i);
        Expect(id, kSuccess, by, counts);
        if (RequestSuccess(c, i, arg)) return true;
        Unexpect(id, kSuccess);
        return false;
    }
    static bool Begin(u8* c, u8* i, const u32* args, const Guid& section, PlayerId by) {
        const u64 id = At<u64>(i, 0x28);
        Expect(id, kStart, by);
        if (RequestStart(c, i, args, &section, 0)) return true;
        Unexpect(id, kStart);
        return false;
    }
    static void Open(u8* i, u8 open) {
        MissionMarkOpened(i);
        At<u8>(i, 0x20) = open;
        At<u8>(Impl(), 0x3C0) = 1;      // the mission list is built anew
    }
    // An order that ends takes its cargo away, and the game crashes on that while a terminal's pages show the cargo: on the shelf or on this player.
    // Alone nobody can end one then, so what others end waits until he has left. What is parked for others (a carrier of type 17) is not shown.
    static bool Shown(u64 id) {
        const u8* m = g_world.bit(0) ? *CargoManager : nullptr;
        const u8* b = m ? At<u8*>(m, 0x38) : nullptr;
        for (i32 n = b ? At<i32>(m, 0x30) : 0; n > 0; --n, b += 0x160) {
            if (At<u8>(b, 0x83) != 2 || (At<u64>(b, 0x28) ^ id) << 16) continue;      // in a slot; the upper 16 bits say which piece of the order
            const u8* slot = At<u8*>(b, 0x98);
            const u8* carrier = slot ? At<u8*>(slot, 8) : nullptr;
            if (carrier && At<u8>(carrier, 0x10) != 17) return true;
        }
        return false;
    }
    enum class Verdict { later, yes, no };
    // Yes only when it is so: the game takes a request in its next update, or drops it.
    Verdict Try(Question& q) {
        const Act& a = q.q.a;
        u8 *c = Ctrl(), *i = Info(a.id);
        if (!c || !i || !Synced(a.id)) return Verdict::no;
        const MissionWire w = Read(i);
        if (a.op == kOpen) {
            if (Active(w.run) || w.order == 4 || (a.arg != 1 && a.arg != 2)) return Verdict::no;
            if (w.open == 0 || w.open == 4) Open(i, static_cast<u8>(a.arg));
            return Verdict::yes;
        }
        if (a.op != kStart && a.op != kCancel && a.op != kFail && a.op != kSuccess) return Verdict::no;
        if (Active(w.run) == (a.op == kStart)) return Verdict::yes;     // it is so already
        if (q.queued && w.starts != q.starts) return Verdict::yes;      // begun, and over again at once
        if ((q.queued && g_f.now - q.queued < 1000) || MissionBusy(c, 0)) return Verdict::later;
        if (g_f.now < q.next) return Verdict::later;
        if (a.op != kStart && Shown(a.id)) { q.next = g_f.now + 500; q.first = g_f.now; Count("ends_held_at_terminal")++; return Verdict::later; }
        const u32 args[2] = {a.arg, static_cast<u32>(a.arg2)};
        if (a.op == kStart) {
            if (w.run != 10 || !Begin(c, i, args, a.section, q.from)) return Verdict::later;
        } else if (a.op == kSuccess) {
            if (!Succeed(c, i, a.arg & ~1u, q.from, !(a.arg & 1))) return Verdict::later;      // bit 0: "from the terminal", which only the asking game stands at
        } else {
            Expect(a.id, a.op, q.from);
            if (a.op == kFail) RequestFail(c, i, a.arg); else RequestCancel(c, i, a.arg & ~1u);
        }
        q.queued = g_f.now;
        q.starts = w.starts;
        return Verdict::later;
    }
    void Decide() {
        if (asks_.empty()) return;
        std::deque<Question> open;
        open.swap(asks_);
        std::vector<u64> first;      // what is asked about one order is done in the order it was asked
        for (Question& q : open) {
            if (std::find(first.begin(), first.end(), q.q.a.id) != first.end()) { asks_.push_back(q); continue; }
            if (!q.first) q.first = g_f.now;
            const Verdict v = Try(q);
            // A player can press "accept" again; the script that says "delivered" says it once. The host may be in a scene for long.
            if (v == Verdict::later && g_f.now - q.first < (q.q.a.op == kStart ? 60000u : 600000u)) { first.push_back(q.q.a.id); asks_.push_back(q); continue; }
            Log("campaign: %s asked to %s %s: %s", session::Name(q.from).c_str(), OpName(q.q.a.op), Hex(q.q.a.id).c_str(), v == Verdict::yes ? "done" : "no");
            Count(v == Verdict::yes ? "asks_done" : "asks_refused")++;
            Tell(q.from, kAnswerMission, Answer{q.q.no, static_cast<u8>(v == Verdict::yes)});
        }
    }

    // ---- guest
    void Ask(const Act& act, const char* why) {
        Act a = act;
        a.by = g_f.self;
        if (const auto p = pend_.find(a.id); p != pend_.end() && p->second.a.op == a.op && g_f.now - p->second.t < 4000) return;
        Pend& p = pend_[a.id];
        p = {++ask_no_, a, g_f.now};
        SendAsk(p);
        Count("missions_asked")++;
        Log("campaign: asking the host to %s %s (%s)", OpName(a.op), Hex(a.id).c_str(), why);
    }
    void SendAsk(Pend& p) {
        p.a.by = g_f.self;
        if (Tell(kHost, kAskMission, MissionAsk{p.no, p.a})) p.sent = g_f.now;
    }
    // A question stays until this game stands as it asked (it carries this game's own arguments), or a while after the answer.
    void Follow() {
        for (auto& [id, p] : pend_) if (!p.sent) SendAsk(p);
        std::erase_if(pend_, [&](const auto& x) {
            const Pend& p = x.second;
            if (p.answered) return g_f.now - p.answered > 10000;
            if (g_f.now - p.t < 3 * 3600000) return false;      // the host may stand at a terminal for long
            Count("missions_unanswered")++;
            return true;
        });
        const bool free = g_world.phase == Phase::world || g_world.phase == Phase::room;
        if (!g_f.settled || !(free || g_f.scene) || (!dirty_ && g_f.now < next_sweep_)) return;
        next_sweep_ = g_f.now + 250;
        dirty_ = false;
        for (auto& [id, r] : rows_) if (r.has && (free || SceneWaits(id, r))) Settle(id, r);
    }
    // A scene of the story can go round in a loop until its order has succeeded, or has begun as it asked: only the host's game says so. All else
    // waits for its end: an order that begins tears a player out of the scene in which he still has to choose what to say.
    bool SceneWaits(u64 id, const Row& r) const {
        if (pend_.contains(id)) return true;
        const u8* i = Active(r.s.run) ? nullptr : Info(id);
        return i && Active(At<u16>(i, 0x22)) && r.s.successes > At<u16>(i, 0x32);
    }
    void Settle(u64 id, Row& r) {
        u8 *i = Info(id), *c = Ctrl();
        if (!i || !c) return;
        const MissionWire l = Read(i);
        const bool on = Active(r.s.run);
        if (Same(l, r.s)) { r.odd_since = 0; r.tries = 0; if (const auto p = pend_.find(id); p != pend_.end() && Active(l.run) == (p->second.a.op == kStart)) pend_.erase(p); return; }
        if (!r.odd_since) r.odd_since = g_f.now;
        const auto p = pend_.find(id);
        const bool waiting = p != pend_.end() && on != (p->second.a.op == kStart) && p->second.a.op != kOpen;   // the host has not decided yet
        if (waiting || g_f.now < r.next) return;
        if (on != Active(l.run)) {
            if (MissionBusy(c, 0)) return;
            // What he has just ended at this terminal himself is as if he played alone. An older question of his may be answered when he shows the cargo.
            const bool here = p != pend_.end() && p->second.a.arg & 1 && g_f.now - p->second.t < 3000;
            if (!on && !here && Shown(id)) { r.next = g_f.now + 500; Count("ends_held_at_terminal")++; return; }
            r.next = g_f.now + 1500;
            if (++r.tries == 6) { Count("missions_stuck")++; Log("campaign: mission %s does not follow the host (here %u, there %u)", Hex(id).c_str(), l.run, r.s.run); }
            if (r.tries >= 6) r.next = g_f.now + 60000;       // now and then: what is in the way may be gone
            const auto mine = [&](u8 op) { return p != pend_.end() && p->second.a.op == op; };
            if (on) {
                const bool own = mine(kStart);
                if (l.run == 30 || l.run == 40) MissionReopen(i, 0);    // it still cools down here
                else if (l.run != 10) return;
                const bool known = own || r.act.a.op == kStart;
                const u32 args[2] = {known ? own ? p->second.a.arg : r.act.a.arg : 0, known ? static_cast<u32>(own ? p->second.a.arg2 : r.act.a.arg2) : 0xFFFFFFFFu};
                const Guid section = own ? p->second.a.section : r.act.a.section;
                Begin(c, i, args, section, r.act.a.by);
            } else if (r.s.successes > l.successes || (r.s.order == 4 && l.order != 4)) {
                Succeed(c, i, mine(kSuccess) ? p->second.a.arg : r.act.a.op == kSuccess ? r.act.a.arg & ~1u : 0, r.act.a.by, false);
            } else if (r.act.a.op == kFail || r.act.a.op == kCancel) {
                Expect(id, r.act.a.op, r.act.a.by);
                if (r.act.a.op == kFail) RequestFail(c, i, r.act.a.arg); else RequestCancel(c, i, mine(kCancel) ? p->second.a.arg : r.act.a.arg & ~1u);
            } else if (g_f.now - r.odd_since > 2000) { Resume(i); RequestReset(c, i, 0); }
            else { --r.tries; r.next = 0; return; }
            Count("missions_applied")++;
            return;
        }
        if (r.s.order == 4 && l.order != 4 && l.run == 10 && r.act.a.op == kSuccess && !MissionBusy(c, 0)) {   // begun and ended while this game could not follow
            r.next = g_f.now + (++r.tries < 6 ? 1500 : 60000);
            const u32 args[2] = {0, 0xFFFFFFFFu};
            const Guid section;
            if (Begin(c, i, args, section, r.act.a.by)) Succeed(c, i, r.act.a.arg & ~1u, r.act.a.by, false);
            Count("missions_caught_up")++;
            return;
        }
        if (g_f.now - r.odd_since < 3000 || p != pend_.end()) return;
        if (r.s.open == 1 || r.s.open == 2) MissionMarkOpened(i);
        At<u8>(i, 0x20) = r.s.open;
        At<u8>(i, 0x21) = r.s.order;
        At<u16>(i, 0x32) = r.s.successes;
        At<u8>(Impl(), 0x3C0) = 1;
        locals_[id].open = r.s.open;
        Count("missions_written")++;
    }
    // A few hundred a frame: the host publishes what changed; a guest notices orders that opened or run only here.
    void Scan() {
        u8* impl = Impl();
        if (!impl || (g_f.guest && !g_f.settled)) return;
        const i32 n = At<i32>(impl, 0x38);
        u8** v = At<u8**>(impl, 0x40);
        if (!v || n <= 0 || n > 20000) return;
        // The game forgets orders for lost cargo altogether, and a load takes those along that are newer than the save: they run for nobody any more.
        if (g_f.host) for (const auto& [id, r] : rows_) if (r.has && IsLost(id) && Active(r.s.run) && !Info(id)) { Publish(MissionWire{id}); Count("lost_orders_gone")++; }
        for (i32 k = 0; k < std::min(n, 200); ++k) {
            if (cursor_ >= n) cursor_ = 0;
            u8* i = v[cursor_++];
            if (!i || !Synced(At<u64>(i, 0x28))) continue;
            if (g_f.host) { Publish(i); continue; }
            const MissionWire w = Read(i);
            const auto [at, fresh] = locals_.try_emplace(w.id);
            Local& o = at->second;
            const auto r = rows_.find(w.id);
            const bool has = r != rows_.end() && r->second.has;
            if (!fresh && o.open != w.open && (o.open == 0 || o.open == 4) && (w.open == 1 || w.open == 2) && !Active(w.run) && (!has || (r->second.s.order != 4 && r->second.s.open != w.open))) {
                Act a;
                a.id = w.id;
                a.op = kOpen;
                a.arg = w.open;
                Ask(a, "opened here");
            }
            o.open = w.open;
            const auto kept = kept_.find(w.id);
            if (has || !Active(w.run) || pend_.contains(w.id) || rows_.empty() || (kept != kept_.end() && kept->second > g_f.now)) o.orphan_since = 0;
            else if (!o.orphan_since) o.orphan_since = g_f.now;
            else if (g_f.now - o.orphan_since > 15000 && g_world.phase == Phase::world && !MissionBusy(Ctrl(), 0)) {   // the host never had it running
                o.orphan_since = 0;
                Expect(w.id, kCancel, kHost);
                RequestCancel(Ctrl(), i, 0);
                Count("missions_orphans")++;
            }
        }
    }

    std::unordered_map<u64, Row> rows_;
    std::unordered_map<u64, Local> locals_;
    std::map<u64, Pend> pend_;
    std::map<u64, u64> kept_;
    std::deque<Question> asks_;
    u32 ask_no_ = 0;
    u64 next_sweep_ = 0, action_at_ = 0;
    i32 cursor_ = 0;
    bool dirty_ = false, told_ = false;      // told: what happened while the line was down
};

} // namespace st2::campaign
