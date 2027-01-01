// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Broken things of the level: crates, lamps, barriers. Research: docs/re/world.md 17.
//
// The game remembers up to 1024 of them by a number out of the level's data, the same in every game, and makes one broken whenever it streams in.
// Every delivery makes all of them one older; after five a thing is whole again. That is counted on the host only, for the deliveries of everybody.
// The memory is shared, and with it a thing that is loaded in another game breaks there as well, without the pieces flying about.
#include "world_things.hpp"

namespace st2 {
namespace {
using namespace shared_world;
using namespace things;

bind::Var<u8*> Mgr{"broken", "GimmickManagerPtr"};
bind::Fn<void(u8* memory, u8 unused, u8* map)> Age{"broken", "Broken_Age"};
bind::Fn<void(u8* memory, u64 key, u32 how)> Note_{"broken", "Broken_Note"};
bind::Fn<void(u8* thing, u8* group)> Restore{"broken", "Gimmick_Restore"};
bind::Fn<void(u8* thing, u8* group)> Break{"broken", "Gimmick_Break"};
bind::Fn<void(u8* thing)> Swap{"broken", "Gimmick_Swap"};

constexpr u32 kSlots = 0x400;
constexpr u32 kHead = kBuckets;                              // the row that says when the others are all there
constexpr u8 kForget = 4 << 1;                               // the oldest there is: the next delivery makes it whole
#pragma pack(push, 1)
struct Entry { u64 key = 0; u8 v = 0; };
struct HeadWire { u64 world = 0, sum = 0; };
#pragma pack(pop)

std::atomic<bool> g_guest{false};
std::atomic<u32> g_deliveries{0};                            // guest: not told yet
decltype(Age)::Ptr o_age = nullptr;
void OnAge(u8* memory, u8 unused, u8* map) {
    if (g_guest) ++g_deliveries; else o_age(memory, unused, map);
}

struct Memory {
    u8* m = *Mgr + 0x1230;
    u64& key(u32 i) const { return At<u64>(m, 8u * i); }
    u8 get(u32 i) const { return static_cast<u8>(At<u32>(m, 0x2000 + (i >> 3) * 4) >> (i & 7) * 4 & 15); }
    void set(u32 i, u8 v) const { u32& w = At<u32>(m, 0x2000 + (i >> 3) * 4); w = (w & ~(15u << (i & 7) * 4)) | static_cast<u32>(v & 15) << (i & 7) * 4; }
    u32& next() const { return At<u32>(m, 0x2200); }
    u8* map() const { return m + 0x2208; }
    void* lock() const { return m + 0x2218; }
};
Broken Read() {
    const Memory m;
    HoldSrw l(m.lock(), HoldSrw::shared);
    Broken b;
    for (u32 i = 0; i < kSlots; ++i) if (m.key(i)) b[m.key(i)] = m.get(i);
    return b;
}
// The game's own way to make a thing whole again is a delivery: these are made the oldest for a moment, and all others the youngest.
void Forget(const std::vector<u64>& keys) {
    if (keys.empty()) return;
    const Memory m;
    HoldSrw l(m.lock(), HoldSrw::exclusive);
    u8 was[kSlots];
    for (u32 i = 0; i < kSlots; ++i) {
        was[i] = m.get(i);
        if (m.key(i)) m.set(i, std::find(keys.begin(), keys.end(), m.key(i)) != keys.end() ? kForget | (was[i] & 1) : was[i] & 1);
    }
    o_age(m.m, 0, m.map());
    for (u32 i = 0; i < kSlots; ++i) if (m.key(i)) m.set(i, was[i]);
}
template <class F> void EachLoaded(F f) {
    u8** groups = At<u8**>(*Mgr, 0x11D8);
    for (i32 g = 0; groups && g < At<i32>(*Mgr, 0x11D0); ++g) {
        u8* group = groups[g];
        const u8* place = group ? At<u8*>(group, 0x20) : nullptr;
        u8** things = group ? At<u8**>(group, 0x30) : nullptr;
        for (i32 i = 0; place && things && i < At<i32>(group, 0x28); ++i) {
            u8* t = things[i];
            if (!t || !At<Guid>(t, 8) || !At<u8*>(t, 0x30)) continue;
            const i32 n = At<i32>(t, 0x28);
            if (n < 0 || n >= At<i32>(place, 0x90)) continue;
            f(t, group, static_cast<u64>(At<u32>(place, 0xC0)) << 32 | At<u32>(At<u8**>(place, 0x98)[n], 0xA0));
        }
    }
}
bool IsBroken(const u8* t) { return At<u32>(t, 0xC4) & 1; }
// The game remembers only some types (0x141e3a1b0). All others are whole again when they stream in, in every game by itself.
bool Kept(const u8* group) { const u8 type = At<u8>(At<u8*>(At<u8*>(group, 0x20), 0x78), 0x24); return (type >= 2 && type <= 9) || type == 0x11; }
void Remember(const std::vector<std::pair<u64, u8>>& put) {
    if (put.empty()) return;
    const Memory m;
    for (const auto& [k, v] : put) {
        {   // The game writes the next one over the oldest. While there is room nothing has to go for it.
            HoldSrw l(m.lock(), HoldSrw::exclusive);
            for (u32 i = 0; i < kSlots && m.key(m.next()); ++i) m.next() = (m.next() + 1) % kSlots;
        }
        Note_(m.m, k, v & 1);
    }
    EachLoaded([&](u8* t, u8* group, u64 key) {
        if (!IsBroken(t) && std::any_of(put.begin(), put.end(), [&](const auto& p) { return p.first == key; })) Restore(t, group);
    });
}
void SetAges(const Broken& table) {
    const Memory m;
    HoldSrw l(m.lock(), HoldSrw::exclusive);
    for (u32 i = 0; i < kSlots; ++i) if (const auto t = table.find(m.key(i)); m.key(i) && t != table.end()) m.set(i, t->second);
}

class BrokenThings : public Feature {
public:
    BrokenThings() : Feature("broken", 47) {}
    void Types() override {
        TypeInfo t;
        t.interval_ms = 500;
        t.priority = 0;
        session::Define(kBroken, "broken", t);
        line_.Open([this](PlayerId, Reader& r) {               // host: what a guest's player broke, or that he delivered something
            const u8 deliveries = r.U8();
            std::vector<std::pair<u64, u8>> put;
            if (r.left() > kMostBroken * sizeof(Entry)) return;
            while (r.left()) { const Entry e = r.Pod<Entry>(); if (!r.ok() || !e.key) return; put.emplace_back(e.key, e.v); }
            if (!Mgr || !*Mgr) return;
            Remember(put);
            const Memory m;
            for (u8 i = 0; i < deliveries; ++i) { HoldSrw l(m.lock(), HoldSrw::exclusive); o_age(m.m, 0, m.map()); }
            counters["by_guests"] += static_cast<i64>(put.size());
            counters["deliveries"] += deliveries;
            Publish();
        });
    }
    void Setup() override {
        if (!hook::Install(Age, &OnAge, &o_age)) { state = FeatureState::failed; Feature::Note("a hook is missing: every game remembers its own"); }
    }
    void Stopped() override { g_guest = false; }
    void SessionStart() override {
        rows_.clear();
        head_ = {};
        for (const session::Update& u : session::All(kBroken)) Learn(u);
    }
    void Before(float) override {
        if (session::Guest()) for (const session::Update& u : session::Updates(kBroken)) Learn(u);
        fresh_ |= line_.Turned();
        const Words::Side side = line_.side();
        g_guest = side == Words::guest;
        const u64 now = NowMs();
        if (side == Words::nowhere || !Mgr || !*Mgr || now < next_ms_) return;
        next_ms_ = now + 500;
        if (side == Words::host) { Publish(); return; }
        const Broken here = Read();
        if (std::exchange(fresh_, false)) g_deliveries = 0;
        else Tell(here);
        last_ = here;
        if (!line_.Calm() || head_.world != line_.world()) return;
        Broken table;
        for (const auto& [n, row] : rows_) table.insert(row.begin(), row.end());
        if (SumOf(table) != head_.sum) return;                 // some rows are still on their way
        const Mend mend = ToMend(here, table);
        if (mend.put.empty() && mend.away.empty() && !mend.ages) return;
        Forget(mend.away);
        Remember(mend.put);
        SetAges(table);
        last_ = Read();
        counters["broken_by_others"] += static_cast<i64>(mend.put.size());
        counters["whole_again"] += static_cast<i64>(mend.away.size());
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (!g_world.in || !Mgr || !*Mgr) return Fail("no world");
        const std::string c = a.empty() ? "state" : a[0];
        if (c == "state") {
            const Broken b = Read();
            Json j;
            j.Int("n", static_cast<i64>(b.size())).Raw("hash", Hex(SumOf(b))).Int("rows", static_cast<i64>(session::Count(kBroken))).Int("unconfirmed", static_cast<i64>(line_.open()));
            int loaded = 0, right = 0;
            EachLoaded([&](const u8* t, u8*, u64 key) { if (b.contains(key)) { ++loaded; right += IsBroken(t); } });
            return Ok(j.Int("loaded", loaded).Int("shown", right).Fields());
        }
        if (c == "near") {                                     // the loaded things around this player that the game remembers
            const double reach = a.size() > 1 ? std::strtod(a[1].c_str(), nullptr) : 30;
            const Broken b = Read();
            std::vector<std::pair<double, std::string>> v;
            EachLoaded([&](const u8* t, u8* group, u64 key) {
                if (!Kept(group)) return;
                const double* pos = &At<double>(t, 0x40);
                const double d = Dist(pos, g_world.pos);
                if (d > reach) return;
                const auto i = b.find(key);
                v.emplace_back(d, Json().Raw("key", Hex(key)).Int("type", At<u8>(At<u8*>(At<u8*>(group, 0x20), 0x78), 0x24)).Num("metres", d, 1).Raw("pos", Fmt("[%.2f,%.2f,%.2f]", pos[0], pos[1], pos[2]))
                                .Bool("broken", IsBroken(t)).Int("remembered", i == b.end() ? -1 : i->second).Object());
            });
            std::sort(v.begin(), v.end());
            if (v.size() > 200) v.resize(200);
            return Ok("\"things\":" + JsonList(v, [](const auto& x) { return x.second; }));
        }
        if (c == "break" && a.size() == 2) {                   // what a hit does
            const u64 key = std::strtoull(a[1].c_str(), nullptr, 16);
            bool any = false;
            EachLoaded([&](u8* t, u8* group, u64 k) { if (k == key && !any) { any = true; Break(t, group); Swap(t); } });
            return any ? Ok() : Fail("not loaded here");
        }
        if (c == "deliver") {                                  // what every hand-in at a terminal does
            const Memory m;
            HoldSrw l(m.lock(), HoldSrw::exclusive);
            Age(m.m, 0, m.map());
            return Ok();
        }
        return Fail("state | near <metres> | break <key> | deliver");
    }

private:
    void Learn(const session::Update& u) {
        const u32 n = static_cast<u32>(u.id());
        if (n == kShelterRow) return;
        if (u.removed) { if (n == kHead) head_ = {}; else rows_.erase(n); return; }
        if (u.data.empty()) return;
        if (n == kHead) { Load(u.data[0], head_); return; }
        Broken b;
        Reader r(u.data[0]);
        while (r.left()) { const Entry e = r.Pod<Entry>(); if (!r.ok()) return; b[e.key] = e.v; }
        rows_[n] = std::move(b);
    }
    void Tell(const Broken& here) {
        const auto fresh = NewlyBroken(here, last_);
        u32 deliveries = g_deliveries.exchange(0);
        for (std::size_t i = 0; i < fresh.size() || deliveries; ) {
            Bytes b;
            const u8 d = static_cast<u8>(std::min(deliveries, 5u));      // five make everything whole
            things::Add(b, d);
            deliveries = 0;
            for (const std::size_t end = std::min(fresh.size(), i + kMostBroken); i < end; ++i) things::Add(b, Entry{fresh[i].first, fresh[i].second});
            line_.Say(std::move(b));
            ++counters["told"];
        }
    }
    void Publish() {
        const Broken b = Read();
        const HeadWire head{line_.world(), SumOf(b)};
        const ObjKey hkey = MakeKey(kBroken, kHead);
        session::Update u;
        HeadWire was;
        if (session::Get(hkey, u) && !u.data.empty() && Load(u.data[0], was) && was.world == head.world && was.sum == head.sum) return;
        std::map<u32, Bytes> rows;
        for (const auto& [k, v] : b) if (Bytes& r = rows[BucketOf(k)]; r.size() + sizeof(Entry) <= 900) things::Add(r, Entry{k, v});
        for (const session::Update& o : session::All(kBroken)) if (o.id() < kBuckets && !rows.contains(static_cast<u32>(o.id()))) session::Remove(o.key);
        for (const auto& [n, r] : rows) { session::Create(MakeKey(kBroken, n)); session::Set(MakeKey(kBroken, n), 0, r); }
        session::Create(hkey);
        session::Put(hkey, 0, head);
    }

    Words line_{kEvBroken};
    std::map<u32, Broken> rows_;                               // guest: the host's table
    HeadWire head_;
    Broken last_;
    u64 next_ms_ = 0;
    bool fresh_ = true;
} g_feature;
} // namespace
} // namespace st2
