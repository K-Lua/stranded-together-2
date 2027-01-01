// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The decisions about cargo that need neither the game nor the line: tests/cargo_tests.cpp.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../core/replica.hpp"

namespace st2::cargo {

constexpr u8 kCargoHead = 11;   // object 0: how many pieces there are, so that a guest knows when he has them all
enum Where : u8 { kGround, kPlayer, kCarrier, kGone, kParked, kAbsent };   // the last two only in a game's own view
enum Reason : u8 { kNoReason, kVanished, kDelivered, kLeft };
enum Flags : u8 { kGearCopy = 1 };       // a guest's own copy of the host's equipment: goes when he goes
enum CarrierType : u8 { kCart = 4, kGroundMenu = 15, kShelf = 16, kWarehouse = 17, kBackup = 18, kOtherAreaBandit = 26, kElevator = 28 };

#pragma pack(push, 1)
struct State {
    u32 rev = 0;
    u8 where = kAbsent, holder = 0, slot = 0, ctype = 0;
    u16 area = 0;
    u8 reason = 0, flags = 0;
    u64 carrier = 0;         // the carrier's common name, see CarrierNames
    double pos[3]{};         // ground: world; carrier: where the carrier stood; player: relative to the body
    i16 rot[9]{};
    u16 order = 0;
    float cond[3]{};         // case, contents, amount
    u8 open = 0;             // ground: how a floating carrier (cart) stands there, as CartPose
    PlayerId driver = kNobody;   // carrier: who drives it, while somebody does. `pos` is old then
    u8 ammo[30]{};           // a weapon's: kind, magazine and rest of up to six sorts, as the game saves them. A field of its own on the line, few pieces have it
    bool armed() const { for (const u8 a : ammo) if (a) return true; return false; }
};
constexpr std::size_t kPlainState = offsetof(State, ammo);
enum CartPose : u8 { kUnfolded = 1, kTied = 2 };    // tied: its load is held by a strand and does not fall off
struct Kind { u32 name = 0; u64 mission = 0, second = 0, host_id = 0, look[2]{}; u32 birth = 0; };   // look: the colour of its case, for games that have no record of it
enum OpKind : u8 { kOpNew = 1, kOpSet = 2, kOpAnswer = 3 };     // kEvCargo: a guest's question, the host's answer
struct Op { u8 op = 0; u32 seq = 0; u64 net = 0; u32 base = 0; State st; Kind kind; };
struct Answer { u8 op = kOpAnswer; u32 seq = 0; u64 net = 0; u8 ok = 0; u32 rev = 0; };
#pragma pack(pop)

// What came from another game. False: it says nothing that could be true. A number that is none becomes 0: the piece itself is still meant.
inline bool Mend(State& s) {
    if (s.where > kGone) return false;
    for (double& p : s.pos) if (!(std::fabs(p) <= 1e6)) p = 0;
    for (float& c : s.cond) if (!(std::fabs(c) <= 1e7f)) c = 0;
    return true;
}
inline double Dist(const double* a, const double* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
inline u64 Hash(const void* p, std::size_t n, u64 h = 14695981039346656037ull) {
    for (const u8* b = static_cast<const u8*>(p); n--; ++b) h = (h ^ *b) * 1099511628211ull;
    return h;
}
inline bool PlaceDiffers(const State& a, const State& b, double tolerance) {
    if (a.where != b.where) return true;
    switch (a.where) {
        case kGround: return a.area != b.area || a.open != b.open || Dist(a.pos, b.pos) > tolerance;
        case kPlayer: return a.holder != b.holder || a.slot != b.slot;
        case kCarrier: return a.ctype != b.ctype || a.slot != b.slot || a.carrier != b.carrier;
        default: return false;
    }
}
inline bool Npc(u8 ctype) { return ctype == 2 || ctype == 3 || ctype == 9 || ctype == 13 || ctype == 22; }
inline bool Wheels(u8 ctype) { return ctype >= 4 && ctype <= 6; }
inline bool Global(u8 ctype) { return ctype >= kShelf && ctype <= kBackup; }    // one per game
// Every game makes loads of its own for its porters and bandits and deletes the ones it finds there: that says nothing about the host's.
inline bool NpcLoad(const State& s) { return s.where == kCarrier && Npc(s.ctype); }
// One piece of the table as a number, to compare games. Porters walk all day and their loads' places are told now and then: two games asked one after the
// other would differ again and again without any fault, so what lies on a porter counts by its slot alone.
inline u64 RowHash(u64 net, const Kind& kind, const State& w) {
    struct { u64 net, carrier, mission; i64 pos[3]; u32 name, rev; u16 area; u8 where, holder, slot, ctype; } k{};
    static_assert(sizeof k == 64);
    k.net = net; k.carrier = w.carrier; k.mission = kind.mission; k.name = kind.name;
    k.where = w.where; k.holder = w.holder; k.slot = w.slot; k.ctype = w.ctype;
    if (!NpcLoad(w)) {
        k.rev = w.rev;
        k.area = w.area;
        for (int i = 0; i < 3; ++i) k.pos[i] = std::llround(w.pos[i] * 100);
    }
    return Hash(&k, sizeof k);
}

// Host: does a change of place take the piece away from where others see it? One that still falls or rolls near `at` (where it was put)
// does not: who picks it up meanwhile is not late.
inline bool Moved(const State& was, const State& now, const double* at) {
    return !(was.where == kGround && now.where == kGround && was.area == now.area && Dist(at, now.pos) < 2);
}

// The table has news of a piece (where it came to rest, its condition), but the player here picked it up since this game last looked at it.
// He keeps it; putting it back would undo his grab before anybody heard of it.
inline bool JustTaken(const State& want, const State& had, const State& now) {
    if (now.where != kPlayer || had.where != want.where) return false;
    return had.where == kGround ? !Moved(had, want, had.pos) : had.where == kCarrier && !PlaceDiffers(had, want, 0);
}

// What a guest's game made goes by a name with his player number in it. When he comes back under another number he knows it by this mark: whose
// game (`salt`: random, one for each start), which of its worlds, which piece.
inline u32 BirthMark(u64 salt, u32 load, u64 id) {
    const u64 h = Hash(&id, sizeof id, Hash(&load, sizeof load, Hash(&salt, sizeof salt)));
    return static_cast<u32>(h ^ h >> 32) | 1;
}

// While the line is down nobody hears of what a guest does. His word counts when he is back, unless the table moved the piece meanwhile.
// `asked_from`: what the table had when he asked for a change and got no answer.
inline bool StillStands(const State& want, const State& asked_from) { return want.where != kGone && !PlaceDiffers(want, asked_from, 0.1); }
// A change he sees meanwhile is his when he has or had the piece, or when it happens beside him; the rest is this game's own doing.
inline bool ByHand(const State& had, const State& now, bool near_me) {
    if (had.where > kCarrier || now.where > kCarrier || (now.where == kCarrier && Npc(now.ctype)) || !PlaceDiffers(had, now, 0.5)) return false;
    return now.where == kPlayer || had.where == kPlayer || near_me;
}

// The carriers of a kind in this game, seen from what a state says of one: which is it? `here`: the number it is known by, or 0.
// While somebody drives it, the place in the state is old: it is what he drives here as well.
struct Seen { u64 id = 0; bool driven = false; double off = 0; };       // driven: by the one whom the state names
inline int Which(const std::vector<Seen>& all, u64 here, const State& s, bool& sure) {
    int best = -1;
    double best_d = Wheels(s.ctype) ? 8 : 3, next_d = 1e9;
    sure = false;
    for (int i = 0; i < static_cast<int>(all.size()); ++i) if (here && all[i].id == here) return i;
    for (int i = 0; i < static_cast<int>(all.size()); ++i) {
        const Seen& c = all[i];
        if (c.driven && s.driver != kNobody) { sure = true; return i; }
        if (c.off < best_d) { next_d = best >= 0 ? best_d : next_d; best = i; best_d = c.off; }
        else next_d = std::min(next_d, c.off);
    }
    sure = best >= 0 && s.driver == kNobody && best_d < 3 && next_d > best_d + 1.5;
    return best;
}

// A guest looks at his world for the first time in a session. His copies of the equipment ended in the table with his place there, or
// with the host's old session, but may still be on him.
inline bool CopyEnded(const State& want, bool listed, bool removed) {
    return (want.flags & kGearCopy) && (listed ? want.where == kGone && want.reason == kLeft : removed);
}
inline bool CopyStands(const State& want, bool listed, u64 net, PlayerId self) {
    return (want.flags & kGearCopy) && listed && want.where != kGone && MadeBy(net) == self;
}
inline bool EndsWithPlayer(const State& want, u64 net, PlayerId who) { return (want.flags & kGearCopy) && want.where != kGone && IsMade(net) && MadeBy(net) == who; }

// What a carrier is called in the table. A number that came with the host's save means the same in every game, and so do the host's own.
// What was built or driven up since has another number in each game, and equal numbers can mean two different trucks: a guest calls his
// by a name of his own (`salt`: any random number), and every game remembers which of its carriers a name turned out to be.
class CarrierNames {
public:
    void Reset(bool host, u64 salt) { host_ = host; salt_ = salt; common_.clear(); here_.clear(); name_.clear(); }
    void Common(u64 id) { if (!name_.contains(id)) common_.insert(id); }
    u64 NameOf(u64 id, u8 type) {
        if (const auto it = name_.find(id); it != name_.end()) return it->second;
        if (Plain(id, type)) return id;
        const u64 name = Own(id);
        Learn(name, id);
        return name;
    }
    u64 HereOf(u64 name, u8 type) const {        // its number in this game, 0: not known yet
        const auto it = here_.find(name);
        return it != here_.end() ? it->second : Plain(name, type) ? name : 0;
    }
    void Learn(u64 name, u64 id) {
        here_[name] = id;
        name_.try_emplace(id, name);
    }
    // Two games may have named one carrier at the same time. A piece keeps the name the table has for it as long as it stays there.
    void Keep(const State& table, State& now) const {
        if (now.where != kCarrier || table.where != kCarrier || now.ctype != table.ctype || now.carrier == table.carrier) return;
        const u64 a = HereOf(now.carrier, now.ctype);
        if (a && a == HereOf(table.carrier, table.ctype)) now.carrier = table.carrier;
    }
    bool Mine(u64 name, u8 type) const { const u64 id = HereOf(name, type); return id && name == Own(id); }
private:
    u64 Own(u64 id) const { return Hash(&salt_, sizeof salt_, Hash(&id, sizeof id)); }
    bool Plain(u64 id, u8 type) const { return host_ || Npc(type) || Global(type) || common_.contains(id); }
    bool host_ = false;
    u64 salt_ = 0;
    std::unordered_set<u64> common_;
    std::unordered_map<u64, u64> here_, name_;
};

// A load waits for the models of the saved pieces, without an end: one that never comes, and the save cannot be played any more. True: the pieces without a
// model are given up. Only when nothing but them is left, none was placed any more and the game has loaded nothing for three
// minutes: the piece is gone from the save for good, and a slow disk must not cost one.
class LoadStuck {
public:
    static constexpr u64 kPatience = 180000;
    bool Step(u64 ms, int waiting, int without_model, bool loading) {
        const bool same = waiting > 0 && waiting == without_model && waiting == waiting_ && !loading;
        waiting_ = waiting;
        quiet_ = same ? quiet_ + std::min<u64>(ms, 100) : 0;       // a game that stood still has not looked either
        if (quiet_ < kPatience) return false;
        quiet_ = 0;
        return true;
    }
private:
    u64 quiet_ = 0;
    int waiting_ = 0;
};

} // namespace st2::cargo
