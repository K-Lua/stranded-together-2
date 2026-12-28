// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The materials in store at facilities, on the ship, in postboxes and mines. Research: docs/re/world.md 9.1.
//
// The host's stores are everybody's. What a guest's player puts in, takes out or takes back is told to the host as a change, never as a total, so
// that two players at one store do not undo each other. The refill after an order and the gift of a new level happen in every game: a guest's
// are not told, the host's total holds them.
//
// The crystals he carries are his own. The host's world brings the host's with every load, so his are kept here for each campaign and put back, as
// they were when that save was made.
//
// Off unless st2.ini says so for everybody ([stocks] on=1): only the host's half was seen live, and a fault here would be in the host's save.
#include <fstream>

#include "../session_file.hpp"
#include "../transfer.hpp"
#include "../world.hpp"
#include "players_bodies.hpp"
#include "world_common.hpp"
#include "world_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;

bind::Var<u8*> System{"stocks", "RawMaterialSystemPtr"};
bind::Var<u8*> Constructions{"stocks", "ConstructionManagerPtr"};
bind::Fn<u8*(u8* system, u32 id)> Find{"stocks", "Stock_Find"};
bind::Fn<void(u8* record, u64* out)> ReadStock{"stocks", "Stock_Read"};
bind::Fn<void(u8* record, const u64* n)> Add{"stocks", "Stock_Add"};
bind::Fn<void(u8* record, const u64* n)> Take{"stocks", "Stock_Take"};
bind::Fn<void(void* unused, u32 id, u8 level)> LevelUp{"stocks", "Stock_LevelUp"};
bind::Fn<void(u8* command)> ConsumeDo{"stocks", "Stock_ConsumeDo"};
bind::Fn<void(u8* command)> ConsumeUndo{"stocks", "Stock_ConsumeUndo"};
bind::Fn<void(u8* command)> SupplyDo{"stocks", "Stock_SupplyDo"};
bind::Fn<void(u8* command)> SupplyUndo{"stocks", "Stock_SupplyUndo"};
bind::Fn<u8*(void* unused, u32 id)> Info{"stocks", "Construction_Info"};
bind::Fn<u8*(void* container, const void* rtti)> FindComponent{"stocks", "Entity_FindComponent"};
bind::Fn<i32(u8* player)> Crystals{"stocks", "Crystals_Count"};
bind::Fn<i32(u8* player, i32 n, bool shown)> AddCrystals{"stocks", "Crystals_Add"};
bind::Var<u8> MineRtti{"stocks", "MineComponentRtti"};

#pragma pack(push, 1)
struct RowWire { u32 n[6]{}; };
struct ChangeWire { u64 world = 0; u32 run = 0, first = 0, seq = 0, id = 0; i32 n[6]{}; };
struct PlayedWire { u64 world = 0; u32 loaded_s = 0, now_s = 0; };     // seconds of the host's clock: when his world was loaded, and now
struct HeardWire { u32 run = 0, seq = 0; };
#pragma pack(pop)

// ---- the game's records
u32 IdOf(const u8* r, bool built) {
    if (built) return At<u32>(r, 0x60);
    const u8* s = At<u8*>(At<u8*>(*System, 0x20), 8u * static_cast<unsigned>(At<u16>(r, 0x64)));
    const u8* a = At<u8*>(s, 0x20);
    const u8* b = At<u8*>(a, 0x38);
    return b ? At<u32>(b, 0xC0) : At<u32>(a, 0x48);
}
bool Mine(const u8* r) { return ((At<u32>(r, 0x68) - 0x202u) & 0xFFFFFDFEu) == 0; }
// What a mine has is with its entity: there is none while it is far away.
bool Readable(const u8* r) {
    if (!Mine(r)) return true;
    const u8* info = Info(nullptr, At<u32>(r, 0x60));
    if (!info || !Constructions || !*Constructions) return false;
    const i64 content = At<i64>(info, 8);
    if (content >> 56 != 0x1F) return false;
    Srw l(*Constructions + 0x60, false);
    const u8* o = At<u8*>(At<u8*>(*Constructions, 0x48), 8u * static_cast<unsigned>(content >> 41 & 0x7FFF));
    u8* e = o ? At<u8*>(o, 0x38) : nullptr;
    return e && FindComponent(e - 0x20 + 0xA0, MineRtti.at);
}
Amounts Read(u8* r) {
    Amounts a;
    ReadStock(r, reinterpret_cast<u64*>(a.n));
    return a;
}

// ---- the detours
thread_local bool g_quiet = false;              // what happens now happens in every game, or is the host's word
thread_local Amounts g_change;                  // what the last call changed
std::atomic<int> g_side{0};                     // 0 not in a session's world, 1 host, 2 guest
std::mutex g_mutex;
std::vector<std::pair<u32, Amounts>> g_notes;   // guest: what his player did
std::map<u8*, Amounts> g_commands;              // what a command of the terminal changed, should he take it back
decltype(Add)::Ptr o_add = nullptr;
decltype(Take)::Ptr o_take = nullptr;
decltype(LevelUp)::Ptr o_level = nullptr;
decltype(ConsumeDo)::Ptr o_consume = nullptr, o_unconsume = nullptr, o_supply = nullptr, o_unsupply = nullptr;

void Note(u8* r, const Amounts& change) {
    if (g_side != 2 || !change.any()) return;
    const u8* first = At<u8*>(*System, 0x30);
    const bool built = !(r >= first && r < first + 0x70 * static_cast<i64>(At<i32>(*System, 0x28)));
    std::lock_guard l(g_mutex);
    if (g_notes.size() < 1024) g_notes.emplace_back(IdOf(r, built), change);
}
void Change(decltype(Add)::Ptr f, u8* r, const u64* n) {
    if (!g_side || g_quiet || !r || !Readable(r)) { f(r, n); return; }
    const Amounts before = Read(r);
    f(r, n);
    st2::shared_world::Amounts change = Less(Read(r), before);
    g_change = change;
    Note(r, change);
}
void OnAdd(u8* r, const u64* n) { Change(o_add, r, n); }
void OnTake(u8* r, const u64* n) { Change(o_take, r, n); }
void OnLevelUp(void* unused, u32 id, u8 level) {
    const bool was = std::exchange(g_quiet, true);
    o_level(unused, id, level);
    g_quiet = was;
}
void Bring(u8* r, const Amounts& want) {
    if (!Mine(r)) { std::memcpy(r, want.n, sizeof want.n); return; }
    const Amounts d = Less(want, Read(r));
    Amounts up, down;
    for (int i = 0; i < 6; ++i) (d.n[i] > 0 ? up : down).n[i] = d.n[i] > 0 ? d.n[i] : -d.n[i];
    if (up.any()) o_add(r, reinterpret_cast<const u64*>(up.n));
    if (down.any()) o_take(r, reinterpret_cast<const u64*>(down.n));
}
void Do(decltype(ConsumeDo)::Ptr f, u8* c) {
    g_change = {};
    f(c);
    if (!g_side) return;
    std::lock_guard l(g_mutex);
    if (g_commands.size() > 256) g_commands.clear();
    g_commands[c] = g_change;
}
void Undo(decltype(ConsumeDo)::Ptr f, u8* c, unsigned record) {
    u8* r = At<u8*>(c, record);
    Amounts change;
    {
        std::lock_guard l(g_mutex);
        const auto i = g_commands.find(c);
        if (i != g_commands.end()) { change = i->second; g_commands.erase(i); }
        else r = nullptr;
    }
    if (!g_side || !r || !Readable(r)) { f(c); return; }
    const Amounts now = Read(r);
    f(c);
    const Amounts want = Undone(now, change);
    Bring(r, want);
    Note(r, Less(want, now));
}
void OnConsume(u8* c) { Do(o_consume, c); }
void OnSupply(u8* c) { Do(o_supply, c); }
void OnUnconsume(u8* c) { Undo(o_unconsume, c, 0x80); }
void OnUnsupply(u8* c) { Undo(o_unsupply, c, 0x50); }

constexpr u32 kPlayed = 0xFFFFFFFF;             // a row that is no store
template <class T> Bytes BytesOf(const T& v) { const auto* p = reinterpret_cast<const u8*>(&v); return Bytes(p, p + sizeof v); }

class Stocks : public Feature {
public:
    Stocks() : Feature("stocks", 45) {}
    void Types() override {
        TypeInfo t;
        t.interval_ms = 250;
        session::Define(kStock, "stock", t);
        session::OnEvent(kEvStock, false, [this](PlayerId from, Reader& r) {
            if (!ready_) return;                          // switched off here and not there
            if (session::Host()) { const ChangeWire w = r.Pod<ChangeWire>(); if (r.done()) Hear(from, w); return; }
            const HeardWire w = r.Pod<HeardWire>();
            if (!r.done() || from != kHost || w.run != run_) return;
            for (; !open_.empty() && open_.front().seq <= w.seq; open_.pop_front()) quiet_[open_.front().id] = NowMs() + 1500;      // the row follows in a moment
        });
    }
    void Setup() override {
        if (!g_set.on("stocks.on", false)) { state = FeatureState::off; return; }
        ready_ = hook::Install(Add, &OnAdd, &o_add) && hook::Install(Take, &OnTake, &o_take) && hook::Install(LevelUp, &OnLevelUp, &o_level) &&
                 hook::Install(ConsumeDo, &OnConsume, &o_consume) && hook::Install(ConsumeUndo, &OnUnconsume, &o_unconsume) &&
                 hook::Install(SupplyDo, &OnSupply, &o_supply) && hook::Install(SupplyUndo, &OnUnsupply, &o_unsupply);
        if (!ready_) { state = FeatureState::failed; Feature::Note("a hook is missing: every game has its own stores"); }
    }
    void Stopped() override { g_side = 0; }
    void SessionStart() override {
        rows_.clear();
        for (const session::Update& u : session::All(kStock)) Learn(u);
        next_say_ = 0;
    }

    void Before(float) override {
        if (!ready_) return;
        if (session::Guest()) for (const session::Update& u : session::Updates(kStock)) Learn(u);
        const u64 world = transfer::World(), now = NowMs();
        if (world != world_) {
            world_ = world;
            open_.clear();
            quiet_.clear();
            heard_.clear();
            owed_.clear();
            if (session::Host()) { for (const auto& [id, n] : rows_) session::Remove(MakeKey(kStock, id)); rows_.clear(); }
            std::lock_guard l(g_mutex);
            g_notes.clear();
            g_commands.clear();
        }
        const bool there = g_world.in && System && *System;
        // A guest whose line is down still stands in the session's world: what he does there is told when it is back.
        g_side = !there ? 0 : session::Host() ? 1 : session::GuestRole() && world ? 2 : 0;
        std::vector<std::pair<u32, Amounts>> notes;
        { std::lock_guard l(g_mutex); notes.swap(g_notes); }
        for (const auto& [id, n] : notes) {
            ChangeWire w{world, run_, open_.empty() ? said_ + 1 : open_.front().seq, said_ + 1, id, {}};
            ++said_;
            for (int i = 0; i < 6; ++i) w.n[i] = static_cast<i32>(std::clamp<i64>(n.n[i], -1000000, 1000000));
            if (open_.empty()) next_say_ = now + 5000;
            open_.push_back(w);
            if (session::Guest()) session::Send(kHost, kEvStock, BytesOf(w));
            ++counters["told"];
        }
        if (!Acting() || !there) return;
        if (session::Guest() && !open_.empty() && now >= next_say_) {
            next_say_ = now + 5000;
            for (ChangeWire& w : open_) {
                w.first = open_.front().seq;
                session::Send(kHost, kEvStock, BytesOf(w));
            }
        }
        if (now < next_ms_) return;
        next_ms_ = now + 500;
        if (session::Host()) TellPlayed(); else OwnCrystals(now);
        if (session::Host()) Publish(); else Follow(now);
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (!g_world.in || !System || !*System) return Fail("no world");
        const std::string c = a.empty() ? "state" : a[0];
        if (c == "state" || c == "hash") {
            std::vector<std::pair<u32, Amounts>> v;
            Each([&](u32 id, u8* r) { if (Readable(r)) v.emplace_back(id, Read(r)); });
            std::sort(v.begin(), v.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
            u64 h = Hash(nullptr, 0);
            std::size_t same = 0;
            for (const auto& [id, n] : v) { h = Hash(&n, sizeof n, Hash(&id, sizeof id, h)); same += rows_.contains(id) && rows_[id] == n; }
            Json j;
            j.Raw("hash", Hex(h)).Int("count", static_cast<i64>(v.size())).Int("rows", static_cast<i64>(rows_.size())).Int("as_the_table", static_cast<i64>(same)).Int("unconfirmed", static_cast<i64>(open_.size()));
            if (u8* p = Player()) j.Int("crystals", Crystals(p)).Bool("crystals_own", own_ == g_world.serial);
            if (c == "hash") return Ok(j.Fields());
            return Ok("\"stores\":" + JsonList(v, [](const auto& s) { return Json().Int("id", s.first).Raw("n", List(s.second)).Object(); }) + "," + j.Fields());
        }
        if ((c == "show" || c == "put" || c == "take" || c == "swap") && a.size() >= 2) {     // put, take: what the terminal does. swap: takes, and takes it back after the others had time
            const u32 id = static_cast<u32>(std::strtoul(a[1].c_str(), nullptr, 10));
            u8* r = Find(*System, id);
            if (!r || !Readable(r)) return Fail("no store there");
            Amounts n;
            for (std::size_t i = 0; i < 6 && i + 2 < a.size(); ++i) n.n[i] = std::clamp<i64>(std::strtoll(a[i + 2].c_str(), nullptr, 10), 0, 100000);
            const Amounts was = Read(r);
            if (c == "put") Add(r, reinterpret_cast<const u64*>(n.n));
            if (c == "take") Take(r, reinterpret_cast<const u64*>(n.n));
            if (c == "swap") {
                static u8 command[0x100];                          // the terminal's, as far as its two functions read it
                if (At<u8*>(command, 0x80)) { ConsumeUndo(command); std::memset(command, 0, sizeof command); }
                else { At<u8*>(command, 0x80) = r; std::memcpy(command + 0x20, n.n, sizeof n.n); ConsumeDo(command); }
            }
            return Ok(Json().Int("id", id).Raw("was", List(was)).Raw("n", List(Read(r))).Raw("row", rows_.contains(id) ? List(rows_[id]) : "null").Fields());
        }
        if (c == "crystals" && a.size() == 2) {              // what a pick-up or a payment does
            u8* p = Player();
            return p ? Ok(Json().Int("crystals", AddCrystals(p, std::atoi(a[1].c_str()), false)).Fields()) : Fail("no player");
        }
        return Fail("crystals <change> | state | hash | show <id> | put <id> <6 amounts> | take <id> <6 amounts> | swap <id> <6 amounts>");
    }

private:
    static std::string List(const Amounts& a) {
        std::string s;
        for (const i64 n : a.n) s += (s.empty() ? "[" : ",") + std::to_string(n);
        return s + "]";
    }
    static u8* Player() { return g_world.in && bodies::Usable(g_world.entity) ? At<u8*>(g_world.entity, 0x56D0) : nullptr; }
    static std::filesystem::path KeptFile() { return std::filesystem::path(Dir()) / Wide(Fmt("crystals-%016llx.st2", static_cast<unsigned long long>(transfer::Player()))); }
    void TellPlayed() {
        const u32 now_s = static_cast<u32>(std::max(0., At<double>(*game::GameModule, 0x160)));
        if (played_.world != world_) played_ = {world_, now_s, 0};
        if (played_.now_s == now_s) return;
        played_.now_s = now_s;
        const ObjKey key = MakeKey(kStock, kPlayed);
        session::Create(key);
        session::Put(key, 0, played_);
    }
    // Twice a second.
    void OwnCrystals(u64 now) {
        const u64 campaign = transfer::Campaign();
        u8* p = campaign && transfer::Player() && played_.world == world_ ? Player() : nullptr;
        if (!p) return;
        const i32 n = Crystals(p);
        const bool still = std::exchange(seen_, {g_world.serial, n}) == std::pair{g_world.serial, n};
        if (!std::exchange(read_, true)) {
            std::ifstream in(KeptFile(), std::ios::binary);
            if (in) if (auto k = Purses::Parse({std::istreambuf_iterator<char>(in), {}})) purses_ = *k; else LogError("stocks: the file with this player's crystals is damaged and not used");
        }
        Purse& mine = purses_.of[campaign];
        const i32 had = mine.Now(world_, played_.loaded_s);
        if (own_ != g_world.serial) {
            if (!still) return;                                    // the save's are not on him yet
            if (had != n && AddCrystals(p, had - n, false) != had) return;      // the game allows no change now
            own_ = g_world.serial;
            ++counters["crystals_put_back"];
            return;
        }
        if (had != n || mine.had.empty()) {
            mine.Note(world_, played_.loaded_s, played_.now_s + 1, n);
            // Paid ones at once: a crash must not bring them back.
            if (n < had || !write_ms_) write_ms_ = n < had ? now : now + 5000;
        }
        if (!write_ms_ || now < write_ms_) return;
        write_ms_ = 0;
        if (!kept::WriteWhole(KeptFile(), {purses_.Text()})) LogError("stocks: this player's crystals could not be kept");
    }
    template <class F> static void Each(F f) {
        for (const unsigned at : {0x28u, 0x38u}) {
            u8* r = At<u8*>(*System, at + 8);
            for (i32 i = 0; r && i < At<i32>(*System, at) && i < 4096; ++i, r += 0x70) f(IdOf(r, at == 0x38), r);
        }
    }
    void Learn(const session::Update& u) {
        if (static_cast<u32>(u.id()) == kPlayed) { if (!u.removed && !u.data.empty()) Load(u.data[0], played_); return; }
        if (u.removed) { rows_.erase(static_cast<u32>(u.id())); return; }
        RowWire w;
        if (u.data.empty() || !Load(u.data[0], w)) return;
        Amounts& a = rows_[static_cast<u32>(u.id())];
        for (int i = 0; i < 6; ++i) a.n[i] = w.n[i];
    }
    void Publish() {
        Each([&](u32 id, u8* r) {
            if (!Readable(r)) return;
            if (const auto o = owed_.find(id); o != owed_.end()) {
                if (const Amounts pay = Settle(Read(r), o->second); pay.any()) o_take(r, reinterpret_cast<const u64*>(pay.n));
                if (!o->second.any()) owed_.erase(o);
            }
            const Amounts n = Read(r);
            const auto [row, fresh] = rows_.try_emplace(id, n);
            if (!fresh && row->second == n) return;
            row->second = n;
            Write(id, n);
        });
    }
    void Write(u32 id, const Amounts& n) {
        RowWire w;
        for (int i = 0; i < 6; ++i) w.n[i] = static_cast<u32>(std::clamp<i64>(n.n[i], 0, 0xFFFFFFFF));
        const ObjKey key = MakeKey(kStock, id);
        session::Create(key);
        session::Put(key, 0, w);
    }
    void Follow(u64 now) {
        std::erase_if(quiet_, [&](const auto& q) { return now >= q.second; });
        for (const auto& [id, n] : rows_) {
            if (quiet_.contains(id) || std::any_of(open_.begin(), open_.end(), [&](const ChangeWire& w) { return w.id == id; })) continue;
            u8* r = Find(*System, id);
            if (!r || !Readable(r) || Read(r) == n) continue;
            Bring(r, n);
            ++counters["set"];
        }
    }
    // Host: what a guest's player did.
    void Hear(PlayerId from, const ChangeWire& w) {
        if (w.world != transfer::World() || !Acting() || !System || !*System) return;      // he says it again, or stands in another world soon
        const Word word = InOrder(true, HeardBefore(heard_, w.run, w.first), w.seq);
        if (word == Word::early) return;
        if (word == Word::counts) {
            heard_[w.run] = w.seq;
            u8* r = Find(*System, w.id);
            if (r && Readable(r)) {
                Amounts change;
                for (int i = 0; i < 6; ++i) change.n[i] = std::clamp(w.n[i], -1000000, 1000000);
                Amounts up, down;
                for (int i = 0; i < 6; ++i) (change.n[i] > 0 ? up : down).n[i] = change.n[i] > 0 ? change.n[i] : -change.n[i];
                if (up.any()) o_add(r, reinterpret_cast<const u64*>(up.n));                 // within what fits there
                if (down.any()) {
                    owed_[w.id] = Plus(owed_[w.id], down);
                    down = Settle(Read(r), owed_[w.id]);
                    o_take(r, reinterpret_cast<const u64*>(down.n));
                }
                const Amounts n = Read(r);
                rows_[w.id] = n;
                Write(w.id, n);
                ++counters["by_guests"];
            } else ++counters["no_store"];
        }
        session::Send(from, kEvStock, BytesOf(HeardWire{w.run, w.seq}));
    }

    const u32 run_ = static_cast<u32>(GetTickCount64() * 2654435761u ^ GetCurrentProcessId() ^ 0x51u);
    u32 said_ = 0;
    std::deque<ChangeWire> open_;                 // guest: not confirmed yet
    std::map<u32, u64> quiet_;                    // guest: confirmed just now, and the row is still on its way
    std::map<u32, u32> heard_;                    // host: the last word of each guest's game
    std::map<u32, Amounts> owed_;                 // host: taken by two at once, and not there any more
    std::map<u32, Amounts> rows_;
    PlayedWire played_;
    Purses purses_;
    u64 write_ms_ = 0;                            // when the file is due
    bool read_ = false;
    u64 own_ = 0;                                 // guest: the world in which he has his own crystals
    std::pair<u64, i32> seen_{};
    u64 world_ = 0, next_ms_ = 0, next_say_ = 0;
    bool ready_ = false;
} g_feature;
} // namespace
} // namespace st2
