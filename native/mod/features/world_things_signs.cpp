// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Signs a player put up: the same for everybody, whoever takes one away again. Research: docs/re/world.md 19.
//
// Everybody has all of them as signs of his own. So the host's save keeps them, and any player may take any away. The level's signs are there in
// every game, those of other people come from the game's own service, and the ones that ask for help belong to orders: none of these are touched.
#include "world_things.hpp"

namespace st2 {
namespace {
using namespace shared_world;
using namespace things;

bind::Var<u8*> Mgr{"signs", "SignManagerPtr"};
bind::Fn<void(void* unused, const void* record)> Queue{"signs", "Sign_QueueCreate"};
bind::Fn<void(void* unused, u8* sign, u8, u8)> Remove{"signs", "Sign_Remove"};
bind::Var<char> EmptyText{"signs", "EmptyStringText"};
bind::Var<u8*> PlayRecord{"signs", "DSPlayRecordManagerPtr"};
bind::Fn<u32(u8* mgr, u16 i)> CountOf{"signs", "PlayRecord_GetU32"};

constexpr u8 kOwn = 2;                                      // whose a sign is: 1 the level's, 2 this player's, 3 other people's, 5 asks for help
constexpr u8 kTypes = 0x47;
constexpr u16 kPutUp = 0x60;                                // how many signs he put up, in his play record

#pragma pack(push, 1)
struct RowWire { u64 world = 0; Sign s; };
struct HeadWire { u64 world = 0, sum = 0; };
struct WordWire { u8 there = 0; Sign s; };
#pragma pack(pop)

Sign Read(const u8* o) {
    Sign s;
    s.type = At<u8>(o, 0x58);
    s.area = At<u16>(o, 0x5A);
    std::memcpy(s.at, o + 8, sizeof s.at);
    std::memcpy(s.turn, o + 0x20, sizeof s.turn);
    return s;
}
// f(sign's object), of all that stand, with the game's lock held.
template <class F> void Each(F&& f) {
    u8* m = *Mgr;
    Srw l(m + 0x1E0, false);
    const i32 n = At<i32>(m, 0xA8);
    u8** p = At<u8**>(m, 0xB0);
    if (p && n > 0 && n < 5000) for (i32 i = 0; i < n; ++i) if (p[i] && !(At<u8>(p[i], 0xA2) & 2)) f(p[i]);     // that bit: on its way out
}
std::vector<Sign> Own() {
    std::vector<Sign> v;
    Each([&](const u8* o) { if (At<u8>(o, 0x59) == kOwn) v.push_back(Read(o)); });
    return v;
}
// As the game does for its own player, but wherever it is: it stands there with the next frame.
void PutUp(const Sign& s) {
    alignas(16) u8 r[0x90]{};
    r[0] = s.type;
    r[1] = kOwn;
    std::memcpy(r + 8, s.at, sizeof s.at);
    std::memcpy(r + 0x20, s.turn, sizeof s.turn);
    At<u16>(r, 0x48) = s.area;
    At<u32>(r, 0x60) = 1;                                   // the user: this one
    At<const void*>(r, 0x68) = &*EmptyText;
    r[0x73] = 1;                                            // no questions about the place: they were asked where it was put up
    At<i32>(r, 0x7C) = -1;
    Queue(nullptr, r);
}
void TakeAway(const Sign& s) {
    u8* found = nullptr;
    Each([&](u8* o) { if (At<u8>(o, 0x59) == kOwn && SameSign(Read(o), s)) found = o; });
    if (found) Remove(nullptr, found, 0, 0);
}
// The game counted a friend's sign as this player's work. Its counter only goes up, so the difference goes in behind its mask.
void Uncount() {
    u8* m = PlayRecord ? *PlayRecord : nullptr;
    const u32 n = m ? CountOf(m, kPutUp) : 0;
    if (n) At<u32>(At<u8*>(m, 0x18), 0x40 + kPutUp * 4) ^= n ^ (n - 1);
}
bool Sane(const Sign& s) {
    for (const double x : s.at) if (!(std::fabs(x) < 1e6)) return false;
    for (const float x : s.turn) if (!(std::fabs(x) <= 1.01f)) return false;
    return s.type < kTypes;
}

class Signs : public Feature {
public:
    Signs() : Feature("signs", 49) {}
    void Types() override {
        TypeInfo t;
        t.interval_ms = 500;
        t.priority = 0;
        session::Define(kSigns, "signs", t);
        line_.Open([this](PlayerId, Reader& r) {               // host: what a guest's player put up or took away
            const WordWire w = r.Pod<WordWire>();
            if (!r.done() || !Sane(w.s) || !Mgr || !*Mgr) return;
            if (!w.there) { TakeAway(w.s); std::erase_if(coming_, [&](const Coming& c) { return SameSign(c.s, w.s); }); }
            else if (!HasSign(Own(), w.s)) Bring(w.s);
            ++counters["by_guests"];
            Publish();
        });
    }
    void SessionStart() override {
        rows_.clear();
        head_ = {};
        for (const session::Update& u : session::All(kSigns)) Learn(u);
    }
    void Before(float) override {
        if (session::Guest()) for (const session::Update& u : session::Updates(kSigns)) Learn(u);
        if (line_.Turned()) { fresh_ = true; coming_.clear(); refused_.clear(); }
        const Words::Side side = line_.side();
        const u64 now = NowMs();
        if (side == Words::nowhere || !Mgr || !*Mgr || now < next_ms_) return;
        next_ms_ = now + 500;
        const std::vector<Sign> here = Own();
        Arrived(here, now);
        if (side == Words::host) { Publish(); return; }
        const std::vector<Sign> coming = Awaited();
        if (!std::exchange(fresh_, false)) {
            for (const Sign& s : Without(here, last_)) Say(s, true);
            for (const Sign& s : Without(Without(last_, here), coming)) Say(s, false);
        }
        last_ = here;
        last_.insert(last_.end(), coming.begin(), coming.end());
        if (!line_.Calm() || head_.world != line_.world()) return;
        std::vector<Sign> table;
        u64 sum = 0;
        for (const auto& [id, r] : rows_) if (r.world == line_.world()) { table.push_back(r.s); sum += id; }
        if (sum != head_.sum) return;                          // some rows are still on their way
        for (const Sign& s : Without(here, table)) { TakeAway(s); ++counters["taken_away"]; }
        for (const Sign& s : Without(Without(Without(table, here), coming), refused_)) { Bring(s); last_.push_back(s); }
        std::erase_if(last_, [&](const Sign& s) { return !HasSign(table, s); });
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (!g_world.in || !Mgr || !*Mgr) return Fail("no world");
        const std::string c = a.empty() ? "state" : a[0];
        if (c == "state") {
            std::vector<Sign> v = Own();
            std::sort(v.begin(), v.end(), [](const Sign& x, const Sign& y) { return SignId(x) < SignId(y); });
            std::map<int, int> whose, level;
            Each([&](const u8* o) { ++whose[At<u8>(o, 0x59)]; if (At<u8>(o, 0x59) == 1) ++level[At<u8>(o, 0x58)]; });
            Json j;
            j.Int("n", static_cast<i64>(v.size())).Int("rows", static_cast<i64>(session::Count(kSigns))).Int("unconfirmed", static_cast<i64>(line_.open()));
            j.Int("put_up", PlayRecord && *PlayRecord ? CountOf(*PlayRecord, kPutUp) : 0);
            j.Raw("whose", JsonList(whose, [](const auto& x) { return Fmt("[%d,%d]", x.first, x.second); }));
            j.Raw("level_types", JsonList(level, [](const auto& x) { return std::to_string(x.first); }));
            j.Raw("signs", JsonList(v, [](const Sign& s) { return Json().Int("type", s.type).Int("area", s.area).Raw("at", Fmt("[%.2f,%.2f,%.2f]", s.at[0], s.at[1], s.at[2])).Object(); }));
            return Ok(j.Fields());
        }
        if (c == "put" && a.size() >= 2) {                     // put <type> [metres ahead] [metres to the right]: what the player's menu does
            Sign s;
            s.type = static_cast<u8>(std::strtoul(a[1].c_str(), nullptr, 10));
            s.area = g_world.area;
            std::memcpy(s.at, g_world.entity + 0xE8, sizeof s.at);
            std::memcpy(s.turn, g_world.entity + 0xE8 + 24, sizeof s.turn);
            const double ahead = a.size() > 2 ? std::atof(a[2].c_str()) : 3, right = a.size() > 3 ? std::atof(a[3].c_str()) : 0;
            for (int i = 0; i < 3; ++i) s.at[i] += ahead * s.turn[3 + i] + right * s.turn[i];
            if (!Sane(s)) return Fail("no such sign");
            PutUp(s);
            return Ok();
        }
        if (c == "take" && a.size() == 2) {                    // take <type>: the first of that kind
            for (const Sign& s : Own()) if (s.type == std::strtoul(a[1].c_str(), nullptr, 10)) { TakeAway(s); return Ok(); }
            return Fail("none of that type");
        }
        return Fail("state | put <type> [ahead] [right] | take <type>");
    }

private:
    struct Coming { Sign s; u64 until = 0; };
    void Bring(const Sign& s) {
        PutUp(s);
        coming_.push_back({s, NowMs() + 5000});
        ++counters["put_up"];
    }
    std::vector<Sign> Awaited() const {
        std::vector<Sign> v;
        for (const Coming& c : coming_) v.push_back(c.s);
        return v;
    }
    void Arrived(const std::vector<Sign>& here, u64 now) {
        std::erase_if(coming_, [&](const Coming& c) {
            if (HasSign(here, c.s)) { Uncount(); return true; }
            if (now < c.until) return false;
            refused_.push_back(c.s);                           // this game does not take it: not asked for ever
            ++counters["refused"];
            return true;
        });
    }
    void Say(const Sign& s, bool there) {
        Bytes b;
        things::Add(b, WordWire{there, s});
        line_.Say(std::move(b));
        ++counters["told"];
    }
    void Learn(const session::Update& u) {
        if (!u.id()) { if (u.removed || u.data.empty() || !Load(u.data[0], head_)) head_ = {}; return; }
        RowWire w;
        if (u.removed || u.data.empty() || !Load(u.data[0], w) || !Sane(w.s)) rows_.erase(u.id()); else rows_[u.id()] = w;
    }
    // Also those that a guest put up and that stand here with the next frame, else his would be taken away again.
    void Publish() {
        std::map<u64, Sign> v;
        for (const Sign& s : Own()) v.emplace(SignId(s), s);
        for (const Coming& c : coming_) v.emplace(SignId(c.s), c.s);
        HeadWire head{line_.world(), 0};
        for (const auto& [id, s] : v) head.sum += id;
        const ObjKey hkey = MakeKey(kSigns, 0);
        session::Update u;
        HeadWire was;
        if (session::Get(hkey, u) && !u.data.empty() && Load(u.data[0], was) && was.world == head.world && was.sum == head.sum) return;
        for (const session::Update& o : session::All(kSigns)) if (o.id() && !v.contains(o.id())) session::Remove(o.key);
        for (const auto& [id, s] : v) { session::Create(MakeKey(kSigns, id)); session::Put(MakeKey(kSigns, id), 0, RowWire{head.world, s}); }
        session::Create(hkey);
        session::Put(hkey, 0, head);
    }

    Words line_{kEvSigns};
    std::map<u64, RowWire> rows_;                               // guest: the host's table
    HeadWire head_;
    std::vector<Sign> last_, refused_;                          // guest: his game when it was last looked at
    std::vector<Coming> coming_;                                // asked for, and not there yet
    u64 next_ms_ = 0;
    bool fresh_ = true;
} g_feature;
} // namespace
} // namespace st2
