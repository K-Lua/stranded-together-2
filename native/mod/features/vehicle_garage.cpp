// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The garages: one list for everybody, the host's. Research: docs/re/world.md 5.6.
//
// The game keeps a record for every vehicle in a garage or on the monorail. Here each of them is a row, made by the host, and every game's records
// follow the rows. A vehicle is in a garage or in the world, never in both and never in neither: what a guest puts in, takes out or recycles is a
// wish that the host grants once (Ledger). Until the answer comes the guest's vehicle is his alone, and one that somebody else took first is
// taken away again. While a garage's menu is open the game's commands hold on to its records, so nothing is changed there until it closes.
#include <map>
#include <unordered_set>

#include "../transfer.hpp"
#include "vehicle_garage.hpp"
#include "world_common.hpp"
#include "world_things_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;
using namespace garage;

bind::Var<u8*> Manager{"garage", "ParkingManagerPtr"};
bind::Var<u8*> Menu{"garage", "ParkingMenuPtr"};
bind::Var<u8*> Constructions{"garage", "ConstructionManagerPtr"};
bind::Var<u8*> Entities{"garage", "EntityManagerPtr"};
bind::Var<u8*> Commands{"garage", "MenuCommandManagerPtr"};
bind::Var<u8> NoText{"garage", "EmptyStringText"};
bind::Var<u8> Elevator{"garage", "ElevatorRtti"};
bind::Var<u8> Reallocation{"garage", "VehicleReallocationRtti"};
bind::Var<u8> TransitTable{"garage", "Parking_TransitVftable"};
bind::Fn<void(u8* mgr)> Purge{"garage", "Parking_Purge"};
bind::Fn<void(void* unused, u8* record)> FreeRecord{"garage", "Parking_Free"};
bind::Fn<void()> Reset{"garage", "Parking_Reset"};
bind::Fn<void(void* unused, u8* elevator, u8* facility)> Begin{"garage", "Parking_Begin"};
bind::Fn<void(u8* menu)> End{"garage", "Parking_End"};
bind::Fn<u8(u8* mgr, const u64* cid, u8 force)> MoveToField{"garage", "Parking_MoveToField"};
bind::Fn<u8*(u8* mgr, const u64* cid)> Allocate{"garage", "Parking_Allocate"};
bind::Fn<u8*(u8* to, const u8* from)> CopyDesc{"garage", "Parking_CopyDesc"};
bind::Fn<void(u8* slot, u32 n)> SetLikes{"garage", "Likes_Set"};
bind::Fn<u8*(void* unused, u32 id)> Info{"garage", "Construction_Info"};
bind::Fn<u8*(u8* mgr, u32 id)> FindById{"garage", "Construction_FindObjectById"};
bind::Fn<u8*(void* container, const void* rtti)> FindComponent{"garage", "Entity_FindComponent"};
bind::Fn<u8*(u8* memory, u8* record)> StoreCommand{"garage", "Parking_StoreCommand"}, LeaveCommand{"garage", "Parking_LeaveCommand"};
bind::Fn<u8*(u8* memory, u8* record)> RemoveCommand{"garage", "Parking_RemoveCommand"}, EntityCommand{"garage", "Parking_EntityCommand"};
bind::Fn<u64(void* unused, u8* command, i32 later)> PushCommand{"garage", "MenuCommands_Push"};
bind::Fn<void()> Commit{"garage", "MenuCommands_Commit"};
bind::Fn<u8(u8* mgr)> Idle{"garage", "MenuCommands_Idle"};
bind::Fn<u8*(u64 size)> Memory{"garage", "EngineAlloc"};

constexpr u64 kNowhere = ~0ull;
constexpr const char* kStates[] = {"stored", "of others", "out", "on the train", "free", "sent", "near"};

// ---- the game's records
struct Record { u8* at = nullptr; Kept kept; u8* v = nullptr; bool scrapped = false, stood = false; };      // stood: v is a vehicle of the world, not one the menu shows
// The facility's number behind a content id, and back. 0: this game does not know it.
u32 PlaceOf(u64 cid) {
    const u8* m = Constructions ? *Constructions : nullptr;
    if (!m || cid >> 56 != 0x1F || !At<u8*>(m, 0x58)) return 0;                 // 0x1f: a construction
    const u8* info = At<u8*>(At<u8*>(m, 0x58), 8ull * static_cast<unsigned>(cid >> 41 & 0x7FFF));
    return info && At<u64>(info, 8) == cid ? At<u32>(info, 0x160) : 0;
}
u64 CidOf(u32 place) { const u8* info = place ? Info(nullptr, place) : nullptr; return info ? At<u64>(info, 8) : kNowhere; }
Record Of(u8* r) {
    Record x;
    x.at = r;
    x.kept.place = PlaceOf(At<u64>(r, 0));
    x.kept.bits = At<u16>(r, 8) & 0x3F;
    x.kept.extra = At<u16>(r, 0xA);
    x.kept.colour = At<u32>(r, 0xC);
    x.kept.parts = At<u32>(r, 0x10);
    if (const u8* likes = At<u8*>(r, 0x48)) x.kept.likes = At<u32>(likes, 4);
    x.kept.time = At<u64>(r, 0x30);
    x.kept.state = At<u8>(r, 0x28);
    x.kept.seen = At<u8>(r, 0x40);
    x.v = At<u8*>(r, 0x38);
    x.scrapped = At<u8>(r, 0x41) != 0;
    x.stood = At<u8>(r, 0x42) != 0;
    return x;
}
std::vector<Record> Records() {
    std::vector<Record> all;
    u8* m = *Manager;
    Srw l(m, false);
    u8** list = At<u8**>(m, 0x50010);
    for (i32 i = 0; list && i < At<i32>(m, 0x50008) && i < 0x1000; ++i) all.push_back(Of(list[i]));
    return all;
}
u64 New() {                                    // a number for a vehicle in a garage
    u64 id = 0;
    while (!id) { Random(reinterpret_cast<u8*>(&id), sizeof id); id &= (1ull << 54) - 1; }
    return id;
}

// ---- the detours: they only write down what happened. The game calls some of them from its jobs.
struct Bound { u64 id = 0; Kept last; };        // a record's row, and how this game's looked last
struct Opened { u8* v = nullptr; Which who; };  // a record the game made for a vehicle in the world: the menu opened, or its player goes to his room
struct Event { enum What { taken, scrapped, arrived, moved } what; u64 id = 0; Which who; u8* v = nullptr; u64 since = 0; };
std::mutex g_mutex;                             // never held while the game's own lock is taken
std::map<u8*, Bound> g_bound;
std::map<u8*, Opened> g_opened;
std::vector<Event> g_notes;
std::atomic<bool> g_forget{false}, g_live{false};
decltype(Purge)::Ptr o_purge = nullptr;
decltype(FreeRecord)::Ptr o_free = nullptr;
decltype(Reset)::Ptr o_reset = nullptr;
decltype(MoveToField)::Ptr o_field = nullptr;

void OnPurge(u8* mgr) {
    std::vector<Record> all;
    if (g_live && Manager && mgr == *Manager) all = Records();
    {
        std::lock_guard l(g_mutex);
        for (const Record& r : all) {
            if (r.scrapped || !Outside(r.kept.state)) continue;
            if (const auto b = g_bound.find(r.at); b != g_bound.end()) { g_notes.push_back({Event::taken, b->second.id, {}, r.v, NowMs()}); g_bound.erase(b); }
            else if (const auto o = g_opened.find(r.at); o != g_opened.end()) {
                if (r.kept.state == kOut && r.v) g_notes.push_back({Event::moved, 0, {}, r.v, NowMs()});
                g_opened.erase(o);
            }
        }
    }
    o_purge(mgr);
}
void OnFree(void* unused, u8* r) {
    if (g_live && r) {
        const u8 state = At<u8>(r, 0x28);
        std::lock_guard l(g_mutex);
        if (const auto b = g_bound.find(r); b != g_bound.end()) {
            g_notes.push_back({!At<u8>(r, 0x41) && (state == kOnTrain || state == kSentTo) ? Event::arrived : Event::scrapped, b->second.id, {}, nullptr, NowMs()});
            g_bound.erase(b);
        } else if (const auto o = g_opened.find(r); o != g_opened.end()) {
            g_notes.push_back({Event::scrapped, 0, o->second.who, nullptr, NowMs()});
            g_opened.erase(o);
        }
    }
    o_free(unused, r);
}
void OnReset() {
    {
        std::lock_guard l(g_mutex);
        g_bound.clear();
        g_opened.clear();
        g_notes.clear();
        g_forget = true;
    }
    o_reset();
}
// The monorail brings a vehicle, or a map that is left puts those still under way at their places. The host's game does it, and the vehicle comes from him:
// each game would unload one of its own.
u8 OnMoveToField(u8* mgr, const u64* cid, u8 force) { return session::GuestRole() ? u8{1} : o_field(mgr, cid, force); }

class Garage : public Feature {
public:
    Garage() : Feature("garage", 41) {}        // before the vehicles
    void Types() override {
        TypeInfo t;
        t.interval_ms = 100;
        session::Define(kGarage, "garage", t);
        if (!kShared) return;                  // nobody would ever take from the inbox what came
        session::OnEvent(kEvGarage, false, [this](PlayerId from, Reader& r) {
            if (session::Host()) {
                const Wish w = r.Pod<Wish>();
                const std::size_t n = r.left();
                const u8* p = r.Take(n);
                if (r.ok() && n <= 4096 && inbox_.size() < 1024) inbox_.push_back({from, w, Bytes(p, p + n)});
                return;
            }
            const Reply a = r.Pod<Reply>();
            if (r.done() && from == kHost && a.run == run_) Heard(a);
        });
    }
    void Setup() override {
        if (!kShared) { Feature::Note("off: every game has its own garages"); return; }
        ready_ = hook::Install(Purge, &OnPurge, &o_purge) && hook::Install(FreeRecord, &OnFree, &o_free) && hook::Install(Reset, &OnReset, &o_reset) &&
                 hook::Install(MoveToField, &OnMoveToField, &o_field);
        if (!ready_) { state = FeatureState::failed; Feature::Note("a hook is missing: every game has its own garages"); return; }
        g_feature_ = this;
        g_asks = {[](const u8* v) { return g_feature_->Has(v); }, [](u64 key) { return g_feature_->HasTaken(key); }, [](const u8* v) { return g_feature_->HasLifted(v); }};
    }
    void Stopped() override { g_live = false; g_asks = {}; }
    void SessionStart() override {
        inbox_.clear();
        if (session::Host()) { baseline_ = false; return; }
        ledger_.rows.clear();
        listed_ = {};
        for (const session::Update& u : session::All(kGarage)) Learn(u);
    }

    void Before(float) override {
        if (!ready_) return;
        if (session::Guest()) for (const session::Update& u : session::Updates(kGarage)) Learn(u);
        const u64 now = NowMs(), world = transfer::World();
        const bool guest = session::GuestRole() && world != 0;
        if (world != world_) {
            world_ = world;
            baseline_ = false;
            said_.Forget();
            quiet_.clear();
            quiet_vehicles_.clear();
            inbox_.clear();
            leaving_.clear();
            if (session::HostRole()) { for (const auto& [id, k] : ledger_.rows) session::Remove(MakeKey(kGarage, id)); ledger_.Forget(); }
        }
        if (g_forget.exchange(false)) { baseline_ = false; asked_.clear(); touch_.clear(); later_.clear(); }
        const bool there = g_world.in && Manager && *Manager && Menu && *Menu;
        // A guest whose line is down still stands in the session's world: what he does there is told when it is back.
        g_live = there && (Acting() || guest);
        hold_.clear();
        if (!g_live) return;
        const std::vector<Record> all = Records();
        const bool open = At<u64>(*Menu, 8) != kNowhere;
        if (open) closed_ms_ = now;
        Watch(all, open);
        Notes(now);
        if (session::Guest() && Acting() && said_.Again(now)) for (const auto& o : said_.open()) Send(o);
        if (!Acting()) return;
        if (session::Host()) {
            for (const auto& [from, w, told] : std::exchange(inbox_, {})) Hear(from, w, told);
            for (Leaving& x : leaving_) {
                x.made = x.made || Made(x.token);
                if (!x.made && now >= x.next_ms) { x.next_ms = now + 21000; Build(x.by, x.told); }     // the vehicles take a second request after 20 s
            }
        }
        Touch(now);
        if (open || now - closed_ms_ < 300 || now < next_ms_) return;
        next_ms_ = now + 250;
        if (session::Guest() && !baseline_ && (listed_.world != world || !session::Synced() || ledger_.rows.size() < listed_.rows)) return;      // the host has not made his list yet, or it is still coming
        if (baseline_) Settle(all, now); else Baseline(all);
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (!g_world.in || !Manager || !*Manager || !Menu || !*Menu) return Fail("no world");
        const std::string c = a.empty() ? "state" : a[0];
        const std::vector<Record> all = Records();
        if (c == "state" || c == "hash" || c == "list") {
            std::vector<std::array<u32, 7>> lasting;
            for (const Record& r : all) if (Lasting(r.kept.state)) lasting.push_back({r.kept.place, r.kept.bits, r.kept.extra, r.kept.colour, r.kept.parts, r.kept.state, 0});
            std::sort(lasting.begin(), lasting.end());
            u64 rows = 0;
            for (const auto& [id, k] : ledger_.rows) rows ^= Hash(&id, sizeof id);
            Json j;
            j.Raw("hash", Hex(Hash(lasting.data(), lasting.size() * sizeof lasting[0]))).Raw("rows_hash", Hex(rows)).Int("kept", static_cast<i64>(lasting.size()))
                .Int("rows", static_cast<i64>(ledger_.rows.size())).Int("unanswered", static_cast<i64>(said_.open().size())).Int("leaving", static_cast<i64>(leaving_.size()))
                .Bool("open", At<u64>(*Menu, 8) != kNowhere).Int("place", PlaceOf(At<u64>(*Menu, 8))).Bool("settled", baseline_);
            if (c == "hash") return Ok(j.Fields());
            std::lock_guard l(g_mutex);
            j.Raw("list", JsonList(all, [&](const Record& r) {
                const auto b = g_bound.find(r.at);
                Json x;
                x.Int("n", &r - all.data()).Int("place", r.kept.place).Int("kind", r.kept.kind()).Str("state", kStates[std::min<int>(r.kept.state, 6)]).Int("colour", r.kept.colour).Int("parts", r.kept.parts)
                    .Int("extra", r.kept.extra).Int("likes", r.kept.likes).Bool("vehicle", r.v != nullptr).Bool("scrapped", r.scrapped).Raw("id", Hex(b == g_bound.end() ? 0 : b->second.id));
                return x.Object();
            }));
            return Ok(j.Fields());
        }
        return Drive(a, c, all);
    }

    // For the vehicles.
    bool Has(const u8* v) const { return std::find(hold_.begin(), hold_.end(), v) != hold_.end(); }
    bool HasLifted(const u8* v) const { return std::any_of(touch_.begin(), touch_.end(), [v](const Moved& x) { return x.v == v && !x.last; }); }
    bool HasTaken(u64 key) const { return taken_.contains(key) || quiet_vehicles_.contains(key); }

private:
    struct Asked { u32 seq; u8* v; };
    struct Moved { u8* v; u64 at_ms; bool last; double pos[3]; };
    struct Leaving { u64 id; u32 token; PlayerId by; Bytes told; u64 next_ms; bool made; };
#pragma pack(push, 1)
    struct List { u64 world = 0; u32 rows = 0; };      // whose list it is, and how long it was when the host made it
#pragma pack(pop)
    struct Request { PlayerId from; Wish w; Bytes told; };

    // What the garage holds back from the vehicles in this frame.
    void Watch(const std::vector<Record>& all, bool open) {
        taken_.clear();
        std::lock_guard l(g_mutex);
        for (const Record& r : all) if (r.stood && r.v && !g_bound.contains(r.at)) g_opened.try_emplace(r.at, Opened{r.v, {}});
        for (auto& [r, o] : g_opened) {
            if (o.v && Here(o.v)) if (const Which w = RowOf(o.v); w.key || w.token) o.who = w;
            if (o.who.key) taken_.insert(o.who.key);
        }
        for (const Record& r : all) if (r.v && r.kept.state != kNear && (open || g_bound.contains(r.at))) hold_.push_back(r.v);
        for (const Event& n : g_notes) if (n.v) hold_.push_back(n.v);
        for (const Event& n : later_) if (n.v) hold_.push_back(n.v);
        for (const Asked& x : asked_) hold_.push_back(x.v);
        for (const auto& o : said_.open()) if (const Wish w = WishOf(o.data); w.vehicle) taken_.insert(w.vehicle);
        std::erase_if(quiet_vehicles_, [now = NowMs()](const auto& q) { return now >= q.second; });
    }
    void Notes(u64 now) {
        std::vector<Event> notes = std::exchange(later_, {});
        { std::lock_guard l(g_mutex); notes.insert(notes.end(), g_notes.begin(), g_notes.end()); g_notes.clear(); }
        for (const Event& n : notes) {
            if (n.what == Event::moved) { Moves(n.v, now); continue; }
            if (n.what == Event::arrived) {     // the vehicles find it in the world
                if (session::Host()) Do({.what = kDrop, .id = n.id});
                continue;
            }
            Wish w;
            w.id = n.id;
            w.what = n.what == Event::taken ? kTake : kDrop;
            w.vehicle = n.who.key;
            w.token = n.who.token;
            if (n.what == Event::scrapped) { Do(w); ++counters["recycled"]; continue; }
            if (!session::GuestRole()) {
                if (Do(w) == Answer::yes) ++counters["taken_out"]; else if (n.v && Here(n.v)) Drop(n.v);       // a guest was faster
                continue;
            }
            Bytes told = n.v ? Describe(n.v, w.token) : Bytes{};
            if (told.empty() && n.v && now - n.since < 3000) { later_.push_back(n); continue; }
            if (!told.empty()) asked_.push_back({Do(w, told), n.v});
            else { w.what = kDrop; Do(w); }     // it never came into the world: when it does, it is told as a new one
            ++counters["taken_out"];
        }
    }

    // ---- a deed: the host's own counts at once, a guest's is said to him
    Answer Do(const Wish& w) {
        if (session::GuestRole()) { Do(w, {}); return Answer::yes; }
        if (!session::Host()) return Answer::no;
        const Answer a = ledger_.Do(w, [](u64 key, u32 token) { return PutAway(key, token, session::Self()); });
        if (a == Answer::yes) Write(w.id);
        return a;
    }
    u32 Do(Wish w, const Bytes& told) {
        w.world = world_;
        w.run = run_;
        Bytes b;
        Writer o(b);
        o.Raw(&w, sizeof w);
        o.Raw(told.data(), told.size());
        const auto& said = said_.Say(std::move(b), NowMs());
        if (session::Guest() && Acting()) Send(said);
        return said.seq;
    }
    static Wish WishOf(const Bytes& b) { Wish w; std::memcpy(&w, b.data(), sizeof w); return w; }
    void Send(const things::Said::Open& o) {
        Bytes b = o.data;
        Wish w = WishOf(b);
        w.first = said_.open().front().seq;
        w.seq = o.seq;
        std::memcpy(b.data(), &w, sizeof w);
        session::Send(kHost, kEvGarage, std::move(b));
        ++counters["told"];
    }
    // Guest: the answers come in the order of the wishes. One that was lost with the line comes again with its wish.
    void Heard(const Reply& a) {
        if (said_.open().empty() || said_.open().front().seq != a.seq) return;
        const Wish w = WishOf(said_.open().front().data);
        const u64 now = NowMs();
        said_.Heard(a.seq, now);
        if (w.id) quiet_[w.id] = now + 1500;                     // the row may come after the answer
        if (w.vehicle) quiet_vehicles_[w.vehicle] = now + 1500;
        ++counters[a.yes ? "granted" : "refused"];
        const auto x = std::find_if(asked_.begin(), asked_.end(), [&](const Asked& k) { return k.seq == a.seq; });
        if (x == asked_.end()) return;
        u8* v = x->v;
        asked_.erase(x);
        if (!Here(v)) return;
        if (a.yes) Moves(v, now); else Drop(v);
    }
    void Hear(PlayerId from, const Wish& w, const Bytes& told) {
        if (w.world != world_ || !baseline_) return;             // he says it again, or stands in another world soon
        bool fresh = false;
        const std::optional<bool> yes = ledger_.Hear(w, [from](u64 key, u32 token) { return PutAway(key, token, from); }, fresh);
        if (!yes) return;
        if (fresh && *yes) {
            Write(w.id);
            if (w.what == kTake) leaving_.push_back({w.id, w.token, from, told, 0, false});
            ++counters["by_guests"];
        }
        const Reply a{w.run, w.seq, *yes};
        Bytes b;
        Writer(b).Raw(&a, sizeof a);
        session::Send(from, kEvGarage, std::move(b));
    }
    void Write(u64 id) {
        if (!id) return;
        const ObjKey key = MakeKey(kGarage, id);
        const auto r = ledger_.rows.find(id);
        if (r == ledger_.rows.end()) { session::Remove(key); return; }
        session::Create(key);
        session::Put(key, 0, r->second);
    }
    void Learn(const session::Update& u) {
        if (!u.id()) { if (u.removed || u.data.empty() || !Load(u.data[0], listed_)) listed_ = {}; return; }
        Kept k;
        if (u.removed) ledger_.rows.erase(u.id());
        else if (!u.data.empty() && Load(u.data[0], k)) ledger_.rows[u.id()] = k;
    }

    // Guest: the garage lifted and repaired a vehicle. The host hears where it is now, and once more when the elevator is up.
    void Moves(u8* v, u64 now) {
        if (session::Host() || !v || std::any_of(touch_.begin(), touch_.end(), [v](const Moved& x) { return x.v == v; })) return;
        touch_.push_back({v, now + 200, false, {}});
    }
    void Touch(u64 now) {
        for (auto x = touch_.begin(); x != touch_.end();) {
            if (now < x->at_ms) { ++x; continue; }
            if (!Here(x->v)) { x = touch_.erase(x); continue; }
            const double* at = &At<double>(x->v, 0xE8);
            if (x->last) { if (Dist(at, x->pos) > 0.3) Touched(x->v); x = touch_.erase(x); continue; }
            if (!Touched(x->v) && now - x->at_ms < 10000) { ++x; continue; }     // its row is on its way
            *x = {x->v, now + 4000, true, {at[0], at[1], at[2]}};
            ++x;
        }
    }

    // ---- this game's records follow the rows
    static void Free(u8* r) {
        u8* m = *Manager;
        o_free(nullptr, r);
        if (At<u8*>(m, 0x50030) == r) At<u8*>(m, 0x50030) = nullptr;       // the room he is in would bring back what is there next
        std::lock_guard l(g_mutex);
        g_bound.erase(r);
        g_opened.erase(r);
    }
    static u8* Add(const Kept& k) {
        const u64 cid = CidOf(k.place);
        if (cid == kNowhere) return nullptr;
        u8* m = *Manager;
        Srw l(m, true);
        if (At<i32>(m, 0x50018) <= 0) return nullptr;
        u8* r = Allocate(m, &cid);
        alignas(8) u8 desc[0x28]{};
        At<u16>(desc, 0) = k.bits;
        At<u16>(desc, 2) = k.extra;
        At<u32>(desc, 4) = k.colour;
        At<u32>(desc, 8) = k.parts;
        At<u32>(desc, 0xC) = k.likes;
        At<const u8*>(desc, 0x10) = NoText.at;
        CopyDesc(r + 8, desc);
        At<u8>(r, 0x28) = k.state;
        At<u64>(r, 0x30) = k.time;
        At<u8*>(r, 0x38) = nullptr;
        At<u8>(r, 0x40) = k.seen;
        At<u8>(r, 0x41) = 0;
        At<u8>(r, 0x42) = 0;
        SetLikes(r + 0x48, k.likes);
        return r;
    }
    static void Change(u8* r, const Kept& k) {
        Srw l(*Manager, true);
        At<u16>(r, 8) = static_cast<u16>((At<u16>(r, 8) & ~0x3F) | k.bits);
        At<u16>(r, 0xA) = k.extra;
        At<u32>(r, 0xC) = k.colour;
        At<u32>(r, 0x10) = k.parts;
        At<u8>(r, 0x28) = k.state;
    }
    void Baseline(const std::vector<Record>& all) {
        std::vector<const Record*> mine;
        std::vector<Kept> kept;
        for (const Record& r : all) if (Lasting(r.kept.state) && r.kept.place) { mine.push_back(&r); kept.push_back(r.kept); }
        std::map<u8*, Bound> bound;
        if (session::Host()) {                 // the host's save is the new truth
            for (const auto& [id, k] : ledger_.rows) session::Remove(MakeKey(kGarage, id));
            ledger_.rows.clear();
            for (const Record* r : mine) { const u64 id = New(); bound[r->at] = {id, r->kept}; ledger_.rows[id] = r->kept; Write(id); }
            session::Create(MakeKey(kGarage, 0));
            session::Put(MakeKey(kGarage, 0), 0, List{world_, static_cast<u32>(ledger_.rows.size())});
        } else {
            std::vector<u64> ids;
            std::vector<Kept> rows;
            for (const auto& [id, k] : ledger_.rows) { ids.push_back(id); rows.push_back(k); }
            const std::vector<int> of = Pair(kept, rows);
            for (std::size_t i = 0; i < of.size(); ++i) {
                if (of[i] >= 0) bound[mine[i]->at] = {ids[static_cast<std::size_t>(of[i])], mine[i]->kept};
                else { Free(mine[i]->at); ++counters["removed_here"]; }
            }
        }
        std::lock_guard l(g_mutex);
        g_bound = std::move(bound);
        g_opened.clear();
        baseline_ = true;
    }
    bool Busy(u64 id) const {
        if (const auto q = quiet_.find(id); q != quiet_.end() && NowMs() < q->second) return true;
        return std::any_of(said_.open().begin(), said_.open().end(), [&](const auto& o) { return WishOf(o.data).id == id; }) ||
               std::any_of(leaving_.begin(), leaving_.end(), [&](const Leaving& x) { return x.id == id && !x.made; });
    }
    void Settle(const std::vector<Record>& all, u64 now) {
        std::erase_if(quiet_, [now](const auto& q) { return now >= q.second; });
        std::map<u8*, Bound> bound;
        std::map<u8*, Opened> opened;
        {
            std::lock_guard l(g_mutex);
            if (!g_notes.empty()) return;      // something happened since: in the next frame
            std::erase_if(g_bound, [&](const auto& b) { return std::none_of(all.begin(), all.end(), [&](const Record& r) { return r.at == b.first; }); });
            bound = g_bound;
            opened = std::exchange(g_opened, {});
        }
        // What this player did.
        for (const Record& r : all) {
            if (!Lasting(r.kept.state) || r.scrapped || !r.kept.place) continue;
            if (const auto b = bound.find(r.at); b != bound.end()) {
                if (r.kept == b->second.last) continue;
                Do({.what = kChange, .id = b->second.id, .kept = r.kept});
                Bind(r.at, b->second = {b->second.id, r.kept});
                ++counters["changed"];
                continue;
            }
            if (session::Guest() && r.kept.state == kOfOthers) continue;
            Wish w{.what = kPut, .id = New(), .kept = r.kept};
            if (const auto o = opened.find(r.at); o != opened.end()) { w.vehicle = o->second.who.key; w.token = o->second.who.token; }
            const Answer a = Do(w);
            if (a == Answer::later) { std::lock_guard l(g_mutex); g_opened[r.at] = opened[r.at]; continue; }
            if (a == Answer::no) { Free(r.at); ++counters["removed_here"]; continue; }      // a guest put it away before
            Bind(r.at, bound[r.at] = {w.id, r.kept});
            ++counters["put_in"];
        }
        // What the others did.
        std::unordered_set<u64> here;
        for (const auto& [r, b] : bound) {
            here.insert(b.id);
            if (Busy(b.id)) continue;
            const auto row = ledger_.rows.find(b.id);
            if (row == ledger_.rows.end()) { Free(r); ++counters["removed_here"]; continue; }
            if (row->second == b.last || Outside(At<u8>(r, 0x28))) continue;
            if (row->second.place != b.last.place) { Free(r); here.erase(b.id); continue; }  // the game keeps them in the order of the places: made anew below
            Change(r, row->second);
            Bind(r, {b.id, row->second});
            ++counters["changed_here"];
        }
        std::erase_if(leaving_, [](const Leaving& x) { return x.made; });
        unplaced_ = 0;
        for (const auto& [id, k] : ledger_.rows) {
            if (here.contains(id) || Busy(id)) continue;
            if (session::Guest() && k.state == kOfOthers) continue;
            u8* r = Add(k);
            if (!r) { ++unplaced_; continue; }
            Bind(r, {id, k});
            ++counters["added_here"];
        }
        counters["no_such_place"] = unplaced_;
    }
    static void Bind(u8* r, const Bound& b) { std::lock_guard l(g_mutex); g_bound[r] = b; }

    // ---- for tests: the menu's own commands, without the menu
    static u8* Nearest(const void* rtti, const double* from) {
        u8* m = *Entities;                     // its map of all entities by GUID: an elevator has no content id
        Srw l(m + 0x3A8, false);
        u8* best = nullptr;
        double best_m = 400;
        for (u32 i = 0; i < At<u32>(m, 0x3A4); ++i) {
            const u8* x = At<u8*>(m, 0x398) + i * 0x20ull;
            u8* e = At<u32>(x, 0x18) ? At<u8*>(x, 0x10) : nullptr;
            if (!e) continue;
            if (const double d = Dist(&At<double>(e, 0xE8), from); d < best_m && FindComponent(e + 0xA0, rtti)) { best = e; best_m = d; }
        }
        return best;
    }
    static void Push(u8* command) { PushCommand(nullptr, command, 0); }
    std::string Drive(const std::vector<std::string>& a, const std::string& c, const std::vector<Record>& all) {
        if (!Commands || !*Commands || !Entities || !*Entities) return Fail("no menu");
        u8* q = *Commands;
        const std::size_t n = a.size() > 1 ? std::strtoul(a[1].c_str(), nullptr, 10) : ~std::size_t{0};
        if (c == "places") {                   // the facilities of this map, near ones first
            struct Place { u32 id; double pos[3]; int category; bool garage; };
            std::vector<Place> v;
            u8* m = *Constructions;
            Srw l(m + 0x60, false);
            for (i32 i = 0; i < At<i32>(m, 0xB8); ++i) {
                u8* o = At<u8*>(At<u8*>(m, 0xC0), 8ull * static_cast<unsigned>(i));
                if (!o || At<u8>(o, 0x30)) continue;
                u8* e = At<u8*>(o, 0x38) ? At<u8*>(o, 0x38) - 0x20 : nullptr;
                Place x{At<u32>(o, 0x70), {}, At<u8>(o, 0x28), e && FindComponent(e + 0xA0, Reallocation.at)};
                std::copy_n(&At<double>(o, 0x130), 3, x.pos);
                if (At<u16>(o, 0x32) != g_world.area) continue;
                if (x.garage || std::any_of(all.begin(), all.end(), [&](const Record& r) { return r.kept.place == x.id; })) v.push_back(x);
            }
            std::sort(v.begin(), v.end(), [](const Place& x, const Place& y) { return Dist(x.pos, g_world.pos) < Dist(y.pos, g_world.pos); });
            return Ok("\"places\":" + JsonList(v, [](const Place& x) {
                return Json().Int("place", x.id).Int("category", x.category).Bool("loaded", x.garage).Num("x", x.pos[0], 1).Num("y", x.pos[1], 1).Num("z", x.pos[2], 1).Object(); }));
        }
        if (c == "where" || c == "begin") {    // begin: the menu of the nearest garage, or of a facility
            u8* home = nullptr;
            if (n == ~std::size_t{0}) home = Nearest(Reallocation.at, g_world.pos);
            else if (const u8* o = FindById(*Constructions, static_cast<u32>(n)); o && At<u8*>(o, 0x38)) home = At<u8*>(o, 0x38) - 0x20;
            u8* lift = home ? Nearest(Elevator.at, &At<double>(home, 0xE8)) : nullptr;
            if (!home) return Fail("no facility with a garage here");
            if (!lift) return Fail("no elevator within 400 m of facility " + std::to_string(PlaceOf(At<u64>(home, 0x320))));
            const double* p = &At<double>(lift, 0xE8);
            if (c == "begin") {
                if (At<u64>(*Menu, 8) != kNowhere || !Idle(q)) return Fail("it is open");
                At<u8*>(q, 0x38) = home;
                At<u8*>(q, 0x40) = nullptr;
                At<u8*>(q, 0x48) = lift;
                Begin(nullptr, lift, home);
            }
            return Ok(Json().Int("place", PlaceOf(At<u64>(home, 0x320))).Num("x", p[0]).Num("y", p[1]).Num("z", p[2]).Num("m", Dist(p, g_world.pos), 1).Fields());
        }
        if (c == "arrive") {                   // the train stops at a facility: nothing comes while the player stands there
            const u64 cid = n == ~std::size_t{0} ? kNowhere : CidOf(static_cast<u32>(n));
            if (cid == kNowhere) return Fail("no such place");
            return Ok(Json().Bool("came", MoveToField(*Manager, &cid, 0) != 0).Fields());
        }
        if (At<u64>(*Menu, 8) == kNowhere) return Fail("begin first");
        if (c == "close") {                    // what was done counts; call it again until it is closed
            if (!closing_) { Commit(); closing_ = true; }
            if (!Idle(q)) return Ok("\"closed\":false");
            closing_ = false;
            End(*Menu);
            return Ok("\"closed\":true");
        }
        if (n >= all.size()) return Fail("no such record");
        u8* r = all[n].at;
        if (c == "store") Push(StoreCommand(Memory(0x78), r));
        else if (c == "leave") {               // out of the garage, and what stands on the elevator goes in
            for (const Record& x : all) if (x.at != r && x.kept.state == kOut) { Push(StoreCommand(Memory(0x78), x.at)); Push(EntityCommand(Memory(0x80), x.at)); }
            Push(LeaveCommand(Memory(0x78), r));
        } else if (c == "scrap") Push(RemoveCommand(Memory(0x30), r));
        else if (c == "send" && a.size() > 2 && CidOf(static_cast<u32>(std::strtoul(a[2].c_str(), nullptr, 10))) != kNowhere) {      // by the monorail, to a facility
            u8* x = StoreCommand(Memory(0x80), r);
            At<void*>(x, 0) = TransitTable.at;
            At<u64>(x, 0x78) = CidOf(static_cast<u32>(std::strtoul(a[2].c_str(), nullptr, 10)));
            Push(x);
            return Ok();
        } else if (c == "paint" && a.size() > 2) {
            Srw l(*Manager, true);
            At<u32>(r, 0xC) = static_cast<u32>(std::strtoul(a[2].c_str(), nullptr, 10));
        } else return Fail("state | hash | list | places | where [place] | begin [place] | arrive <place> | store <n> | leave <n> | scrap <n> | send <n> <place> | paint <n> <colour> | close");
        Push(EntityCommand(Memory(0x80), r));
        return Ok();
    }

    static inline Garage* g_feature_ = nullptr;
    const u32 run_ = static_cast<u32>(GetTickCount64() * 2654435761u ^ GetCurrentProcessId() ^ 0x47u);
    Ledger ledger_;                            // host: the truth. Guest: his copy of its rows
    things::Said said_;                        // guest: wishes without an answer
    std::vector<Asked> asked_;                 // guest: taken out, not granted yet
    std::vector<Moved> touch_;
    std::vector<Event> later_;                  // taken out, and the game does not list the vehicle yet
    std::vector<Request> inbox_;
    std::vector<Leaving> leaving_;             // host: a guest took it. Its record stays until the vehicle is made, or a save between would have neither
    std::vector<const u8*> hold_;
    std::unordered_set<u64> taken_;
    std::map<u64, u64> quiet_, quiet_vehicles_;
    List listed_;                              // guest
    u64 world_ = 0, closed_ms_ = 0, next_ms_ = 0;
    i64 unplaced_ = 0;
    bool ready_ = false, baseline_ = false, closing_ = false;
} g_feature;
} // namespace
} // namespace st2
