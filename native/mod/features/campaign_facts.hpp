// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Story facts: what scripts remember about the campaign. The engine's global context and the one with the episode and goals are read a
// slice per frame under the engine's own locks; what is different while Sam simply stands in the world is news. Only facts that go into
// the save are shared: the others are this machine's own.
#include <nmmintrin.h>

#include "campaign.hpp"
#include "campaign_rules.hpp"
#include "campaign_sections.hpp"

namespace st2::campaign {

inline bind::Var<Guid> GoalsContext{"campaign", "kGoalsFactContext"};
inline bind::Var<u8> FactLocks{"campaign", "FactShardLocks"};
inline bind::Fn<u64(u8* db, void* stream)> FactLoad{"campaign", "FactLoad"};     // takes all facts out of a save
inline bind::Fn<void(u8* db, const Guid* ctx, const Guid* fact, bool v)> ApplyBool{"campaign", "FactApplyBoolByGuid"};
inline bind::Fn<void(u8* db, const Guid* ctx, const Guid* fact, i32 v)> ApplyInt{"campaign", "FactApplyIntByGuid"};
inline bind::Fn<void(u8* db, const Guid* ctx, const Guid* fact, float v)> ApplyFloat{"campaign", "FactApplyFloatByGuid"};
inline bind::Fn<void(u8* db, const Guid* ctx, const Guid* fact, const Guid* v)> ApplyEnum{"campaign", "FactApplyEnumByGuid"};

enum FactType : u8 { kBool, kInt, kEnum, kFloat, kFactTypes };
struct FactLayout { const char* name; u32 container, entry, value, size, flags, hash; };   // the map {entries*, count, capacity} is at container + 8
inline constexpr FactLayout kFactLayout[kFactTypes] = {
    {"bool", 0x48, 0x18, 0x10, 1, 0x11, 0x14}, {"int", 0x18, 0x1C, 0x10, 4, 0x14, 0x18},
    {"enum", 0x00, 0x28, 0x10, 16, 0x20, 0x24}, {"float", 0x30, 0x1C, 0x10, 4, 0x14, 0x18}};

#pragma pack(push, 1)
struct Val { u8 b[16]{}; bool operator==(const Val& o) const { return !std::memcmp(b, o.b, 16); } };
struct FactName { u8 ctx = 0, type = 0; Guid key; };                             // field 0
struct FactValue { u8 flags = 0; PlayerId by = kNobody; u32 n = 0; Val v; u32 begins = 0; };     // field 1; begins: of a step, how often it was switched on
struct FactAsk { FactName name; u8 flags = 0, had = 0; Val v, base; u32 knew = 0; };             // knew: how many of the begins, when the script here began it
#pragma pack(pop)

class Facts {
public:
    bool Setup() {
        floats_ = g_set.on("campaign.floats", false);
        if (const auto i = g_set.all.find("campaign.skip"); i != g_set.all.end())
            for (std::size_t p = 0; p < i->second.size(); p += 33) if (Guid g; ParseGuid(i->second.substr(p, 32), g)) skip_.push_back(g);
        mh::follows = [this](bool begun) { Echo(begun); };
        mh::starts = [](u64 id) { sh_step::OrderStarts(id); };
        // The game's setter holds this lock around everything that listens to a fact.
        g_held_by_the_game = +[]() -> CRITICAL_SECTION* { u8* db = FactDb ? *FactDb : nullptr; return db ? reinterpret_cast<CRITICAL_SECTION*>(db + 0x30) : nullptr; };
        static Facts* self;
        static decltype(FactLoad)::Ptr original;
        self = this;
        const bool once = hook::Install(SectionRun, sh_step::OnRun, &sh_step::o_run);      // the other one goes in whatever this says
        return hook::Install(FactLoad, +[](u8* db, void* stream) -> u64 { const u64 r = original(db, stream); self->Loaded(); return r; }, &original) && once;
    }
    void SessionStart() {
        asks_.clear();
        apply_.clear();
        resting_.clear();
        waiting_.clear();
        new_from_.Clear();               // the numbers of the players are given anew
        made_ = 0;
        for (auto& [id, r] : recs_) {
            r.made = r.applying = false;
            r.asked = 0;                 // a question may be lost with the line: it is still queued and is asked again
            if (session::HostRole()) { if (r.has_table) Queue(id, r); }   // tell the new session what the old one knew
            else r.has_table = false;
        }
        for (const auto& u : session::All(kFact)) Learn(u);
    }
    // A load changes facts without telling anybody. All are read once before anything is told, asked or decided. A guest then follows the
    // table; the host brings the table to what the loaded world has. Another area of the same world changes nothing.
    void NewWorld(bool loaded) {
        if (!loaded) return;
        based_ = false;
        base_pass_ = pass_ + 2;      // the pass under way began in the old world
        asks_.clear();
        queue_.clear();
        apply_.clear();
        resting_.clear();
        waiting_.clear();
        { std::lock_guard l(sh_step::mx); sh_step::steps.clear(); }
        new_from_.Clear();
        for (auto& m : marks_) m.clear();     // everything is read anew: a fact the save does not have must not pass for one that is right
        for (auto& [id, r] : recs_) r.queued = r.applying = r.seen = r.had = r.echo = false, r.asked = 0, r.step = {}, r.changed = 0, r.fights = 0, r.fight_until = 0;
        // This world starts from what the save says. Whatever a script changes from then on is news, also before the first look at it.
        // A new game comes from no save: the list of the last load says nothing about it.
        std::lock_guard l(saved_mutex_);
        world_loads_ = loads_;
        from_save_ = loads_ != based_loads_;
        if (!from_save_) return;
        for (const auto& [name, f] : saved_) {
            Rec& r = recs_[IdOf(name)];
            r.name = name;
            r.flags = f.flags;
            r.now = r.base = f.v;
            r.seen = r.had = true;
        }
    }
    void MissionsMoved(u64 at) { mission_at_ = at; }

    void Before() {
        thread_ = GetCurrentThreadId();
        for (const auto& u : session::Updates(kFact)) Learn(u);
        Count("steps_late") = sh_step::late;
        if (!g_f.acting) return;
        Sections::SeeQueue();
        if (based_ && g_f.settled && g_f.quiet && g_f.now >= next_made_up_) {
            next_made_up_ = g_f.now + 500;
            if (Sections::MakeUp()) Count("steps_made_up")++;
        }
        if (g_f.host) Decide();
        if (!g_f.guest || !based_ || !g_f.settled || !g_f.quiet) return;
        if (!resting_.empty() && g_f.now >= next_rest_) {
            next_rest_ = g_f.now + 5000;
            for (const u64 id : std::exchange(resting_, {})) apply_.push_back(id);
        }
        if (!waiting_.empty() && g_f.now >= next_wait_) {
            next_wait_ = g_f.now + 500;
            for (const u64 id : std::exchange(waiting_, {})) apply_.push_back(id);
        }
        // Whatever the reason, nothing may stay different for good: what is not on its way by now comes to the table again.
        if (g_untried.fact_sweep && g_f.now >= next_differ_) {
            next_differ_ = g_f.now + 10000;
            for (auto& [id, r] : recs_)
                if (r.has_table && r.seen && !(r.now == r.table) && !r.queued && !r.applying && !r.asked && g_f.now - r.changed > 10000) Count("facts_came_back")++, ApplyLater(id, r);
        }
        for (int n = 0; n < 32 && !apply_.empty(); ++n) {
            const u64 id = apply_.front();
            apply_.pop_front();
            const auto i = recs_.find(id);
            if (i == recs_.end()) continue;
            Rec& r = i->second;
            r.applying = false;
            const Sections::Step* s = r.has_table ? StepOf(r) : nullptr;
            if (s && !(r.now == r.table)) ReadNow(r);       // the scan rested while he was in a scene or a menu
            if (!r.has_table || (r.seen && r.now == r.table)) { r.step = {}; continue; }
            if (s) {
                const StepSight sight = SeeStep(*s, r.table, OrderRuns(s->mission));
                if (sight.runs_here && sh_step::Get(s->section).Through()) { r.step = {}; r.echo = false; r.changed = g_f.now; Queue(id, r); continue; }      // it was on and is over here: the others shall hear that
                const StepAct act = r.step.Look(g_f.now, sight);
                if (act != StepAct::write) {
                    if (act == StepAct::wait || !Switch(r, *s, r.table)) { Keep(waiting_, id, r); continue; }
                    r.base = r.now;
                    r.step = {};
                    Count("facts_applied")++;
                    continue;
                }
            }
            if (g_f.now < r.fight_until) { Keep(resting_, id, r); continue; }
            if (g_f.now - r.fight_since > 60000) { r.fight_since = g_f.now; r.fights = 0; }
            // The same value again, or two in turn, is a fight; a value that is new is progress.
            if (r.wrote == r.table || r.wrote2 == r.table) ++r.fights;
            if (!(r.wrote == r.table)) { r.wrote2 = r.wrote; r.wrote = r.table; }
            if (r.fights > 8) {      // something here writes it again and again: leave it be for a while
                r.fight_until = g_f.now + 300000;
                r.fights = 0;
                Keep(resting_, id, r);
                Count("facts_fought")++;
                Filtered(r, "is written here again and again");
                continue;
            }
            Write(r, r.table, r.table_flags);
            r.step = {};
            Count("facts_applied")++;
        }
    }
    void After() {
        if (!g_f.acting) return;
        // The host's first look waits for nothing: what changes after a guest was sent the world, in a scene perhaps, must count as news.
        if ((g_f.quiet || (g_f.host && !based_)) && (g_f.guest || g_f.settled)) Scan(1024);
        if (!based_ || !g_f.settled || !g_f.quiet) return;
        std::vector<u64> work;
        work.swap(queue_);
        unsigned sent = 0;
        for (const u64 id : work) {
            Rec& r = recs_[id];
            r.queued = false;
            if (sent >= 48 || g_f.now - r.changed < (r.noisy ? 30000u : 500u)) { Queue(id, r); continue; }
            sent += g_f.host ? Publish(id, r, g_f.self) : Ask(id, r);
        }
    }
    void OnAsk(PlayerId from, const FactAsk& q) { if (asks_.size() < 4096 && q.name.ctx < 2 && q.name.type < kFactTypes) asks_.push_back({from, q}); }

    void OnRefused(const FactName& name) {     // it is this machine's own on the host: both keep theirs
        const auto i = recs_.find(IdOf(name));
        if (i == recs_.end() || !i->second.asked) return;
        Rec& r = i->second;
        r.asked = 0;
        Count("facts_refused")++;
        Filtered(r, "is not shared by the host");
        if (r.has_table) ApplyLater(i->first, r);
        else r.base = r.now, r.had = true;
    }

    u64 Hash(bool table) const {   // of the shared facts; table false: what this game really has
        u64 h = 0;
        for (const auto& [id, r] : recs_) if (r.has_table) h ^= HashOf(id, table ? r.table : r.now, table || r.seen);
        return h;
    }
    u64 HashAll() const {          // of every fact that would go into a save: tells whether two games ever were alike
        u64 h = 0;
        for (const auto& [id, r] : recs_) if (r.seen && (r.flags & 1) && r.name.type != kFloat) h ^= HashOf(id, r.now, true);
        return h;
    }
    std::string State() const {
        std::size_t shared = 0, differ = 0, saved = 0;
        for (const auto& [id, r] : recs_) { if (r.has_table) { ++shared; if (!r.seen || !(r.now == r.table)) ++differ; } if (r.seen && (r.flags & 1)) ++saved; }
        return Json().Int("known", static_cast<i64>(recs_.size())).Int("saved", static_cast<i64>(saved)).Int("shared", static_cast<i64>(shared)).Int("differ", static_cast<i64>(differ))
            .Int("changing", static_cast<i64>(queue_.size())).Int("to_apply", static_cast<i64>(apply_.size())).Int("to_decide", static_cast<i64>(asks_.size())).Int("passes", pass_).Bool("based", based_).Object();
    }
    std::string List(const std::string& what) const {   // shared | differ | recent | a part of the GUID
        std::vector<const Rec*> v;
        for (const auto& [id, r] : recs_)
            if (what == "shared" ? r.has_table : what == "differ" ? r.has_table && !(r.seen && r.now == r.table) : what == "recent" ? r.changed != 0 : Str(r.name.key).find(what) != std::string::npos)
                v.push_back(&r);
        std::sort(v.begin(), v.end(), [](const Rec* a, const Rec* b) { return a->changed > b->changed; });
        const std::size_t n = v.size();
        if (v.size() > 60) v.resize(60);
        return Json().Int("count", static_cast<i64>(n)).Raw("facts", JsonList(v, [](const Rec* r) { return One(*r); })).Fields();
    }
    std::string Steps(u64 mission) { return sections_.List(mission); }
    std::string PressStep(const std::string& section, bool on) { return sections_.Press(section, on); }
    std::string FilteredList() const { return "\"filtered\":" + JsonList(filtered_, Quote); }
    // Sets it as a script would; the mod then has to notice by itself.
    std::string Press(const std::string& ctx, const std::string& guid, const std::string& type, const std::string& value) {
        FactName n;
        n.ctx = ctx == "goals" || ctx == "1";
        for (u8 t = 0; t < kFactTypes; ++t) if (type == kFactLayout[t].name) { n.type = t; goto known; }
        return "types: bool int enum float";
    known:
        if (!FactDb || !*FactDb || !ParseGuid(guid, n.key)) return "a fact is 32 hex digits";
        Val v;
        if (n.type == kEnum) { Guid g; if (!ParseGuid(value, g)) return "an enum value is a GUID"; std::memcpy(v.b, &g, 16); }
        else if (n.type == kFloat) { const float f = std::strtof(value.c_str(), nullptr); std::memcpy(v.b, &f, 4); }
        else { const i32 k = std::atoi(value.c_str()); std::memcpy(v.b, &k, n.type == kBool ? 1 : 4); }
        Engine(n, v);
        Flags(n, 3);
        return {};
    }

private:
    struct Rec {
        FactName name;
        u8 flags = 0, table_flags = 0;
        bool seen = false, had = false, has_table = false, made = false, queued = false, applying = false /* in apply_, waiting_ or resting_ */, noisy = false, echo = false;    // echo: written by the start of what others began
        Val now, base, table;             // here; before the last change here; in the table
        Val wish, wrote, wrote2;          // guest: what the host was asked for; what the table put here last, and before that
        u32 n = 0;
        u64 changed = 0, asked = 0, window = 0, fight_since = 0, fight_until = 0;
        u32 begins = 0;                           // a step's fact: FactValue
        StepWait step;                            // and how long it waits for its section
        u16 moves = 0, fights = 0;
    };
    struct Question { PlayerId from; FactAsk q; };
    struct Found { Guid key; Val v; u8 flags; };

    static u64 IdOf(const FactName& n) {
        const u64 id = Mix(Mix(Mix(0x57, n.key.a), n.key.b), static_cast<u64>(n.ctx) << 8 | n.type) & (kMadeBit - 1);
        return id ? id : 1;
    }
    static u64 HashOf(u64 id, const Val& v, bool there) {
        u64 a, b;
        std::memcpy(&a, v.b, 8);
        std::memcpy(&b, v.b + 8, 8);
        return there ? Mix(Mix(id, a), b) : 0;
    }
    static i32 Int(const Val& v) { i32 k; std::memcpy(&k, v.b, 4); return k; }
    static u32 KeyHash(const Guid& g) { return static_cast<u32>(_mm_crc32_u64(_mm_crc32_u64(0, g.a), g.b)) | 0x80000000u; }
    static const Guid& Context(u8 c) { return c ? *GoalsContext : *GlobalContext; }
    static SRWLOCK* ShardLock(const u8* container) {
        return reinterpret_cast<SRWLOCK*>(FactLocks.at + ((_mm_crc32_u64(0, reinterpret_cast<u64>(container)) & 0x1F) << 6));
    }
    static u8* ContextObject(u8* db, u8 c) {   // under the database's lock
        u8* e = At<u8*>(db, 0x10);
        const u32 cap = At<u32>(db, 0x1C);
        const Guid want = Context(c);
        const u32 h = KeyHash(want);
        if (!e || !cap || cap > 1u << 20 || (cap & (cap - 1))) return nullptr;
        for (u32 k = 0, i = h & (cap - 1); k < cap; ++k, i = (i + 1) & (cap - 1)) {
            u8* x = e + i * 0x20ull;
            if (!At<u32>(x, 0x18)) return nullptr;
            if (At<u32>(x, 0x18) == h && At<Guid>(x, 0) == want) return At<u8*>(x, 0x10);
        }
        return nullptr;
    }
    static std::string One(const Rec& r) {
        const auto show = [&](const Val& v) {
            i32 k; float f; Guid g;
            std::memcpy(&k, v.b, 4); std::memcpy(&f, v.b, 4); std::memcpy(&g, v.b, 16);
            return r.name.type == kBool ? std::to_string(v.b[0]) : r.name.type == kInt ? std::to_string(k) : r.name.type == kFloat ? Fmt("%g", f) : Str(g);
        };
        Json j;
        j.Str("ctx", r.name.ctx ? "goals" : "global").Str("fact", Str(r.name.key)).Str("type", kFactLayout[r.name.type].name).Int("flags", r.flags);
        if (r.seen) j.Str("here", show(r.now));
        if (r.has_table) j.Str("table", show(r.table)).Int("n", r.n);
        if (r.changed) j.Int("ago_ms", static_cast<i64>(g_f.now - r.changed));
        if (r.noisy) j.Bool("noisy", true);
        return j.Object();
    }
    void Filtered(const Rec& r, const char* why) {
        Count("facts_filtered")++;
        if (g_f.now < next_filtered_ && filtered_.size() >= 200) return;      // a flood is counted, not listed
        next_filtered_ = g_f.now + 20;
        const std::string s = Fmt("%s %s %s %s", r.name.ctx ? "goals" : "global", kFactLayout[r.name.type].name, Str(r.name.key).c_str(), why);
        if (std::find(filtered_.begin(), filtered_.end(), s) != filtered_.end()) return;
        filtered_.push_back(s);
        if (filtered_.size() > 200) filtered_.pop_front();
        if (g_f.now < next_log_) return;
        next_log_ = g_f.now + 2000;
        Log("campaign: fact not shared: %s", s.c_str());
    }
    bool Shared(const Rec& r) {
        if (!(r.flags & 1)) { Filtered(r, "is not saved"); return false; }
        if (r.name.type == kFloat && !floats_) { Filtered(r, "is a float"); return false; }
        if (std::find(skip_.begin(), skip_.end(), r.name.key) != skip_.end()) { Filtered(r, "is in the skip list"); return false; }
        return true;
    }
    void Queue(u64 id, Rec& r) { if (!r.queued) { r.queued = true; queue_.push_back(id); } }
    void ApplyLater(u64 id, Rec& r) { if (!r.applying) { r.applying = true; apply_.push_back(id); } }
    static void Keep(std::vector<u64>& v, u64 id, Rec& r) { r.applying = true; v.push_back(id); }      // to be applied, but not now

    // ---- the steps of an order
    const Sections::Step* StepOf(const Rec& r) { return r.name.ctx == 0 && r.name.type == kBool ? sections_.Find(r.name.key) : nullptr; }
    static StepSight SeeStep(const Sections::Step& s, const Val& v, bool runs_there) { StepSight x = Sections::See(s, v.b[0] != 0); x.runs_there = runs_there; return x; }
    static bool OrderRuns(u64 mission) {      // for the others
        session::Update u;
        MissionWire w;
        return session::Get(MakeKey(kMission, mission), u) && Unpack(u, 0, w) && Active(w.run);
    }
    bool Switch(Rec& r, const Sections::Step& s, const Val& v) {
        const bool on = v.b[0] != 0;
        r.step.Tried(g_f.now);
        Echo(false);
        if (!Sections::Follow(s, on)) Count("steps_failed")++;      // the fact is set before the graph runs, and stays
        ReadNow(r);
        const bool done = r.seen && r.now == v;
        if (done) {
            sh_step::With(s.section, [&](StepOnce& o) { o.Followed(on); });
            Count("steps_switched")++;
            Log("campaign: a step of %s %s", Hex(s.mission).c_str(), on ? "begins as for the others" : "is over");
        }
        Echo(true);
        return done;
    }
    // What the start of an order or of a step writes here, because others began it, says nothing about how far they are: they may be long past it. It is no
    // news for the table: the table comes back to it (Ask). began: the start has run; before it, all that is still unseen is looked at as ever.
    void Echo(bool begun) {
        if (!based_ || GetCurrentThreadId() != thread_) return;
        echo_ = begun;
        SweepNow();
        echo_ = false;
    }
    void SweepNow() {
        slot_ = part_ = 0;
        for (int i = 0; i < 1000; ++i) { Scan(1u << 20); if (!part_ && !slot_) break; }
    }

    // ---- reading and writing the engine's database
    void ReadNow(Rec& r) {
        const FactLayout& l = kFactLayout[r.name.type];
        WithEntry(r.name, [&](u8* x, u32) {
            r.now = {};
            std::memcpy(r.now.b, x + l.value, l.size);
            r.flags = x[l.flags];
            r.seen = true;
        });
    }
    static void Take(const u8* x, const FactLayout& l, Found& f) {
        std::memcpy(&f.key, x, 16);
        std::memcpy(f.v.b, x + l.value, l.size);
        f.flags = x[l.flags];
    }
    void Loaded() {      // on the thread that loads
        std::vector<std::pair<FactName, Found>> all;
        u8* db = FactDb ? *FactDb : nullptr;
        if (!db) return;
        const HoldSrw hold(db + 8, HoldSrw::shared);
        for (u8 part = 0; part < 2 * kFactTypes; ++part) {
            const u8 c = part / kFactTypes, t = part % kFactTypes;
            const FactLayout& l = kFactLayout[t];
            u8* ctx = ContextObject(db, c);
            if (!ctx) continue;
            const HoldSrw hold_shard(ShardLock(ctx + l.container), HoldSrw::shared);
            const u8* e = At<u8*>(ctx, l.container + 8);
            const u32 cap = At<u32>(ctx, l.container + 0x14);
            for (u32 i = 0; e && cap <= 1u << 20 && i < cap; ++i) {
                const u8* x = e + static_cast<u64>(i) * l.entry;
                if (!At<u32>(x, l.hash)) continue;
                Found f{};
                Take(x, l, f);
                all.push_back({{c, t, f.key}, f});
            }
        }
        std::lock_guard g(saved_mutex_);
        saved_.swap(all);
        ++loads_;
    }
    void Scan(u32 budget) {
        u8* db = FactDb ? *FactDb : nullptr;
        if (!db) return;
        found_.clear();
        const u8 c = static_cast<u8>(part_ / kFactTypes), t = static_cast<u8>(part_ % kFactTypes);
        const FactLayout& l = kFactLayout[t];
        bool end = true;
        if (const HoldSrw hold(db + 8, HoldSrw::try_shared); !hold) return;
        else if (u8* ctx = ContextObject(db, c)) {
            const HoldSrw hold_shard(ShardLock(ctx + l.container), HoldSrw::try_shared);
            if (!hold_shard) return;
            u8* e = At<u8*>(ctx, l.container + 8);
            const u32 cap = At<u32>(ctx, l.container + 0x14);
            auto& marks = marks_[part_];
            if (e && cap <= 1u << 20) {
                if (marks.size() != cap) marks.assign(cap, 0);
                const u32 to = std::min(cap, slot_ + budget);
                for (; slot_ < to; ++slot_) {
                    const u8* x = e + static_cast<u64>(slot_) * l.entry;
                    if (!At<u32>(x, l.hash)) { marks[slot_] = 0; continue; }
                    Found f{};
                    Take(x, l, f);
                    const u64 m = HashOf(Mix(f.key.a, f.key.b) + f.flags, f.v, true) | 1;
                    if (marks[slot_] == m) continue;
                    marks[slot_] = m;
                    found_.push_back(f);
                }
                end = slot_ >= cap;
            }
        }
        for (const Found& f : found_) Notice({c, t, f.key}, f);
        if (!end) return;
        slot_ = 0;
        if (++part_ < 2 * kFactTypes) return;
        part_ = 0;
        ++pass_;
        if (based_ || pass_ < base_pass_ || (g_f.guest && g_f.now - g_f.world_since < 10000)) return;
        based_ = true;      // from here on a difference is news
        based_loads_ = world_loads_;
        Log("campaign: %zu facts known, %zu in the table", recs_.size(), session::Count(kFact));
        for (auto& [id, r] : recs_) {
            if (!r.has_table) {
                if (!r.seen) continue;
                if (NewsSinceLoad(r.flags & 1, r.had, r.now == r.base, r.now == Val{})) r.changed = g_f.now, Count("facts_since_load")++, Queue(id, r);     // the others have what the save said
                else r.base = r.now, r.had = true;
                continue;
            }
            if (const Sections::Step* s = StepOf(r); s && (g_f.guest || r.seen)) {
                const bool here = r.seen && r.now.b[0], on = g_f.guest ? r.table.b[0] != 0 : here;
                sh_step::With(s->section, [&](StepOnce& o) { o.Base(on, r.begins, here); });
            }
            if (g_f.guest) ApplyLater(id, r);
            else if (r.seen) Publish(id, r, g_f.self);      // at once: a guest who has loaded this world must not find the old one's value in the table
            else if (session::Remove(MakeKey(kFact, id))) {      // the loaded world does not have it: the guests who fetch it must not be given it
                r.has_table = r.made = false;
                --made_;
                Count("facts_withdrawn")++;
            }
        }
    }
    void Notice(const FactName& name, const Found& f) {
        const u64 id = IdOf(name);
        Rec& r = recs_[id];
        const bool first = !r.seen;
        r.name = name;
        r.flags = f.flags;
        r.seen = true;
        if (!based_) {
            r.now = f.v;
            if (!r.had && !from_save_) r.base = f.v, r.had = true;
            return;
        }
        if (!first && r.now == f.v) return;
        r.now = f.v;
        r.changed = g_f.now;
        if (g_f.now - r.window > 60000) { r.window = g_f.now; r.moves = 0; r.noisy = false; }
        if (!(r.flags & 1)) {        // many of these change all the time: they are out before they cost anything
            if (++r.moves == 1) Filtered(r, "is not saved");
            r.base = r.now;
            return;
        }
        r.echo = echo_ && g_f.guest && r.has_table;
        if (++r.moves > 8 && !r.noisy) { r.noisy = true; Filtered(r, "changes all the time: shared when it rests"); }
        Queue(id, r);
    }
    static void Engine(const FactName& n, const Val& v) {
        i32 k; float f; Guid g;
        std::memcpy(&k, v.b, 4); std::memcpy(&f, v.b, 4); std::memcpy(&g, v.b, 16);
        const Guid ctx = Context(n.ctx), key = n.key;
        if (n.type == kBool) ApplyBool(*FactDb, &ctx, &key, v.b[0] != 0);
        else if (n.type == kInt) ApplyInt(*FactDb, &ctx, &key, k);
        else if (n.type == kFloat) ApplyFloat(*FactDb, &ctx, &key, f);
        else ApplyEnum(*FactDb, &ctx, &key, &g);
    }
    // f(entry, slot) under the engine's locks, if the fact is there.
    template <class F> static void WithEntry(const FactName& n, F f) {
        u8* db = FactDb ? *FactDb : nullptr;
        if (!db) return;
        const FactLayout& l = kFactLayout[n.type];
        const HoldSrw hold(db + 8, HoldSrw::shared);
        if (u8* ctx = ContextObject(db, n.ctx)) {
            const HoldSrw hold_shard(ShardLock(ctx + l.container), HoldSrw::exclusive);
            u8* e = At<u8*>(ctx, l.container + 8);
            const u32 cap = At<u32>(ctx, l.container + 0x14), h = KeyHash(n.key);
            if (e && cap && cap <= 1u << 20 && !(cap & (cap - 1)))
                for (u32 k = 0, i = h & (cap - 1); k < cap; ++k, i = (i + 1) & (cap - 1)) {
                    u8* x = e + static_cast<u64>(i) * l.entry;
                    if (!At<u32>(x, l.hash)) break;
                    if (At<u32>(x, l.hash) == h && !std::memcmp(x, &n.key, 16)) { f(x, i); break; }
                }
        }
    }
    // The engine makes a fact it did not have as "not saved": give it the flags it has on the host.
    void Flags(const FactName& n, u8 flags) {
        WithEntry(n, [&](u8* x, u32 i) {
            x[kFactLayout[n.type].flags] = flags;
            // Look at it again whatever it holds then: a script may put the old value back at once.
            if (auto& m = marks_[n.ctx * kFactTypes + n.type]; i < m.size()) m[i] = 0;
        });
    }
    void Write(Rec& r, const Val& v, u8 flags) {
        if (!FactDb || !*FactDb) return;
        r.now = r.base = v;          // before the call: what it sets off here must not look like news
        r.flags = flags;
        r.seen = r.had = true;
        Engine(r.name, v);
        Flags(r.name, flags);
    }

    // ---- the table
    void Learn(const session::Update& u) {
        if (session::HostRole()) return;
        if (u.removed) {      // the host loaded a world without it
            if (const auto i = recs_.find(u.id()); i != recs_.end()) i->second.has_table = false, i->second.asked = 0;
            return;
        }
        FactName n;
        FactValue v;
        if (!Unpack(u, 0, n) || !Unpack(u, 1, v) || n.ctx > 1 || n.type >= kFactTypes) return;
        Rec& r = recs_[u.id()];
        const bool news = !(r.table == v.v) || r.begins != v.begins;
        r.name = n;
        r.table = v.v;
        r.table_flags = v.flags;
        r.n = v.n;
        r.begins = v.begins;
        r.has_table = true;
        if (const Sections::Step* s = based_ ? StepOf(r) : nullptr) sh_step::Table(s->section, v.v.b[0] != 0, v.begins, Sections::Runs(*s));
        // Changed here and not asked yet, or asked before the line broke: the table saying again what it said is no answer to that.
        if (based_ && r.queued && r.seen && !r.asked && !news && !(r.now == v.v)) return;
        const bool granted = r.asked && r.wish == v.v;      // whoever got it so
        r.asked = 0;
        if (!based_) return;
        if (granted && r.seen && !(r.now == v.v)) Queue(u.id(), r);     // it went on here while the host answered: ask for that next
        else ApplyLater(u.id(), r);
    }
    unsigned Publish(u64 id, Rec& r, PlayerId by, bool even_if_equal = false) {
        if (!Shared(r)) return 0;
        if (!even_if_equal && r.made && r.table == r.now && r.table_flags == r.flags) return 0;
        if (!even_if_equal && !r.has_table && r.had && r.base == r.now) return 0;    // it went back to what everybody has
        const ObjKey k = MakeKey(kFact, id);
        if (!r.made) {
            if (made_ >= 6000) { Count("facts_too_many")++; return 0; }
            if (!session::Create(k)) { Queue(id, r); return 0; }
            session::Put(k, 0, r.name);
            r.made = true;
            ++made_;
        }
        const Val was = r.has_table ? r.table : r.had ? r.base : Val{};
        const Sections::Step* s = StepOf(r);
        const u32 begins = r.begins + (s && r.now.b[0] && !was.b[0]);
        if (!session::Put(k, 1, FactValue{r.flags, by, ++r.n, r.now, begins})) { Queue(id, r); return 0; }
        r.begins = begins;
        if (s) sh_step::Table(s->section, r.now.b[0] != 0, begins, true);
        r.has_table = r.had = true;
        r.table = r.base = r.now;
        r.table_flags = r.flags;
        Count("facts_published")++;
        return 1;
    }
    unsigned Ask(u64 id, Rec& r) {
        if (g_f.now < r.fight_until) return 0;     // the table comes back to it
        const Val& agreed = r.has_table ? r.table : r.base;
        const Sections::Step* s = StepOf(r);
        if ((r.has_table || r.had) && r.now == agreed) {
            // It came and went before the host answered: he will say yes to what is over by now, and has to hear that then.
            if (r.asked) { Queue(id, r); return 0; }
            if (s) sh_step::With(s->section, [](StepOnce& o) { o.Followed(false); });
            r.echo = false;
            return 0;
        }
        if (!Shared(r)) { r.base = r.now; r.had = true; return 0; }
        // What an order sets off here the host's game sets by itself: wait for that before asking.
        if (!r.asked && g_f.now - mission_at_ < 5000) { Queue(id, r); return 0; }
        if (r.echo && !r.asked) {
            if (g_f.now - r.changed < 5000) { Queue(id, r); return 0; }      // the host's game may just be writing the same
            r.echo = false;
            Count("facts_echoed")++;
            ApplyLater(id, r);
            return 0;
        }
        if (!r.asked) {
            FactAsk q{r.name, r.flags, static_cast<u8>(r.has_table || r.had), r.now, agreed, s ? sh_step::Get(s->section).knew() : 0};
            if (Tell(kHost, kAskFact, q)) { r.asked = g_f.now; r.wish = r.now; Count("facts_asked")++; }
            Queue(id, r);
            return 1;
        }
        // The host answers when its Sam stands in the world: that can take a whole scene or a night in the room. Until then this game
        // keeps what it has.
        if (g_f.now - r.asked > 600000) { r.asked = 0; Count("facts_unanswered")++; }
        Queue(id, r);
        return 0;
    }
    void Decide() {
        if (!based_ || !g_f.settled || !g_f.quiet) return;      // they wait
        for (std::size_t n = std::min<std::size_t>(asks_.size(), 32); n--;) {
            const Question a = asks_.front();
            asks_.pop_front();
            const u64 id = IdOf(a.q.name);
            if (!recs_.contains(id) && recs_.size() > 200000) { Tell(a.from, kRefuseFact, a.q.name); continue; }
            Rec& r = recs_[id];
            r.name = a.q.name;
            ReadNow(r);      // the scan rested while the host was in a scene or a menu
            if (!r.seen) r.flags = a.q.flags;
            if (!Shared(r)) { Tell(a.from, kRefuseFact, a.q.name); continue; }
            // One that this game has never had is made here, and stays in the save for good.
            const bool brought = !r.seen;
            if (brought && !new_from_.Room(a.from)) { Count("facts_too_many")++; Tell(a.from, kRefuseFact, a.q.name); continue; }
            const bool both = r.seen && a.q.had && r.name.type == kInt && HigherCount(Int(a.q.base), Int(r.now), Int(a.q.v));
            if (both) {
                Count("facts_both_raised")++;
                Log("campaign: int fact %s was raised from %d to %d here and to %d by %s", Str(r.name.key).c_str(), Int(a.q.base), Int(r.now), Int(a.q.v), session::Name(a.from).c_str());
            }
            const Sections::Step* s = StepOf(r);
            if (s && a.q.v.b[0] && LateBegin(r.now.b[0] != 0, r.begins, a.q.knew)) {
                Count("steps_late_asked")++;
                Publish(id, r, g_f.self, true);
                continue;
            }
            if (!r.seen || both || (a.q.had && r.now == a.q.base && !(r.now == a.q.v))) {
                const StepAct act = s ? r.step.Look(g_f.now, SeeStep(*s, a.q.v, false)) : StepAct::write;
                if (act == StepAct::wait || (act == StepAct::change && !Switch(r, *s, a.q.v))) { asks_.push_back(a); continue; }
                r.step = {};
                if (act == StepAct::write) Write(r, a.q.v, r.flags);
                if (brought) new_from_.Took(a.from);
                Count("facts_taken")++;
                Publish(id, r, a.from, true);
            } else r.step = {}, Publish(id, r, r.now == a.q.v ? a.from : g_f.self, true);     // already so, or the host's own value stands: say which
        }
    }

    std::unordered_map<u64, Rec> recs_;
    std::vector<u64> marks_[2 * kFactTypes];   // per slot: what was last seen in it
    std::vector<Found> found_;
    std::mutex saved_mutex_;
    std::vector<std::pair<FactName, Found>> saved_;      // all facts as the last load left them
    u32 loads_ = 0, world_loads_ = 0, based_loads_ = 0;  // how many there were: by now, when this world began, in the last world that was read
    bool from_save_ = false;                             // this world began with a load: a fact its save does not have was written since
    std::vector<u64> queue_;                   // changed here, not yet told
    std::deque<u64> apply_;                    // changed in the table, not yet here
    std::vector<u64> resting_;                 // to apply once the fight over them has paused
    std::vector<u64> waiting_;                 // steps that could not begin yet
    Sections sections_;
    bool echo_ = false;
    DWORD thread_ = 0;                         // the game's own: an order may start on another
    std::deque<Question> asks_;
    BroughtFacts new_from_;                    // host: facts this world never had, by the guest who brought them
    std::deque<std::string> filtered_;
    std::vector<Guid> skip_;
    u32 part_ = 0, slot_ = 0, pass_ = 0, base_pass_ = 1;
    u64 mission_at_ = 0, next_log_ = 0, next_rest_ = 0, next_wait_ = 0, next_filtered_ = 0, next_made_up_ = 0, next_differ_ = 0;
    std::size_t made_ = 0;
    bool based_ = false, floats_ = false;
};

} // namespace st2::campaign
