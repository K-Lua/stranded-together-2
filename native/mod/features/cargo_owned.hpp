// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What a guest carries and wears, kept by the host for the time he is not here: the file, and what becomes of each piece when he is back.
// tests/cargo_tests.cpp.
#include <optional>
#include <string>

#include "cargo_rules.hpp"

namespace st2::cargo {

#pragma pack(push, 1)
struct Owned { u64 net = 0; State st; Kind kind; };
struct LeftAt { double pos[3]{}; u16 area = 0; u8 known = 0; };
// life: which world of which start of the host's game the numbers are from. at: where his things lie in a save: of his last visit, and since he left.
struct OwnedHead { u32 mark = 0x434F5453, size = sizeof(Owned), count = 0; u64 campaign = 0, life = 0; LeftAt at[2]; u64 sum = 0; };
#pragma pack(pop)
constexpr std::size_t kMostOwned = 256;

inline u64 SumOf(OwnedHead h, const std::vector<Owned>& all) { h.sum = 0; return Hash(all.data(), all.size() * sizeof(Owned), Hash(&h, sizeof h)); }
inline Bytes PackOwned(OwnedHead h, const std::vector<Owned>& all) {
    h.count = static_cast<u32>(all.size());
    h.sum = SumOf(h, all);
    Bytes b(sizeof h + all.size() * sizeof(Owned));
    std::memcpy(b.data(), &h, sizeof h);
    if (!all.empty()) std::memcpy(b.data() + sizeof h, all.data(), all.size() * sizeof(Owned));
    return b;
}
inline std::optional<std::vector<Owned>> UnpackOwned(const Bytes& b, OwnedHead& h) {
    const OwnedHead good;
    if (b.size() < sizeof h) return {};
    std::memcpy(&h, b.data(), sizeof h);
    if (h.mark != good.mark || h.size != good.size || h.count > kMostOwned || b.size() != sizeof h + h.count * sizeof(Owned)) return {};
    std::vector<Owned> all(h.count);
    if (h.count) std::memcpy(all.data(), b.data() + sizeof h, h.count * sizeof(Owned));
    if (h.sum != SumOf(h, all)) return {};
    return all;
}
// Without what changes all the time: the condition of his boots is no reason to write a file.
inline u64 OwnedMark(const std::vector<Owned>& all) {
    u64 h = 1;
    for (const Owned& o : all) {
        const u64 k[] = {o.net, o.kind.name, o.kind.host_id, o.st.slot, o.st.flags, Hash(o.st.ammo, sizeof o.st.ammo)};
        h = Hash(k, sizeof k, h);
    }
    return h;
}
inline State InHisHands(State st, PlayerId who, u16 area) {
    st.where = kPlayer;
    st.holder = who;
    st.area = area;
    st.carrier = 0;
    st.ctype = st.reason = 0;
    st.driver = kNobody;
    if (st.slot == 8 || st.slot == 9) st.slot = 1;           // out of a hand that holds nothing it would fall at once
    return st;
}

// While he is away his things are in the hands of a player who does not exist: every game puts away what is in somebody else's hands, one of an older version
// too, and nobody can take it. `pos` is then where it lies in a save. No player gets this number (Node::Config::max_players).
constexpr PlayerId kStowed = 0xFE;
inline bool Stowed(const State& s) { return s.where == kPlayer && s.holder == kStowed; }
inline State Stow(State s, const double (&pos)[3], u16 area) {
    s.where = kPlayer;
    s.holder = kStowed;
    s.area = area;
    s.carrier = 0;
    s.order = 0;
    s.ctype = s.reason = s.open = 0;
    s.driver = kNobody;
    std::copy_n(pos, 3, s.pos);
    std::fill_n(s.rot, 9, i16{0});
    return s;
}
inline State LaidOut(State s) {
    s.where = kGround;
    s.holder = s.slot = s.ctype = 0;
    s.order = 0;
    return s;
}
inline bool OfAnOrder(const Kind& k) { return (k.mission & 0x1FFFFFFF) && (k.mission >> 32 & 0x3F); }
// Which of the pieces that lie on the ground are still the heap he left behind? What the host has carried elsewhere, all of it or some, is where he wants it.
constexpr double kHeapReach = 10;           // metres: they are laid out in rings
inline std::vector<bool> Heap(const std::vector<State>& all, const LeftAt (&at)[2]) {
    std::vector<bool> in(all.size());
    for (std::size_t i = 0; i < all.size(); ++i) in[i] = std::any_of(at, at + 2, [&](const LeftAt& l) {
        const double pos[3] = {l.pos[0], l.pos[1], l.pos[2]};      // the file's are packed
        return l.known && l.area == all[i].area && Dist(all[i].pos, pos) < kHeapReach;
    });
    return in;
}

// take: it lies there or is put away, and goes back to him. make: it is not in this world, for the save is older than it. leave: somebody has it, or it is used up.
enum class Back { take, make, leave };
// now: the piece in the table, if there is one of that number and kind. same_life: no load since. saved: numbers below it are the save's.
inline Back HowBack(const Owned& o, const State* now, bool same_life, u64 saved) {
    constexpr u64 kSerial = (1ull << 41) - 1;
    if (o.st.flags & kGearCopy) return Back::make;            // in no save
    if (now && Stowed(*now)) return Back::take;
    if (same_life || (o.kind.host_id && (o.kind.host_id & kSerial) < saved)) return now && now->where == kGround ? Back::take : Back::leave;
    return OfAnOrder(o.kind) ? Back::leave : Back::make;      // an order's pieces are the mission's to make
}

} // namespace st2::cargo
