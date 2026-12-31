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
struct OwnedHead { u32 mark = 0x424F5453, size = sizeof(Owned), count = 0; u64 campaign = 0, life = 0, sum = 0; };   // life: which world of which start of the host's game the numbers are from
#pragma pack(pop)
constexpr std::size_t kMostOwned = 256;

inline Bytes PackOwned(OwnedHead h, const std::vector<Owned>& all) {
    h.count = static_cast<u32>(all.size());
    h.sum = Hash(all.data(), all.size() * sizeof(Owned), h.campaign ^ h.life);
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
    if (h.sum != Hash(all.data(), all.size() * sizeof(Owned), h.campaign ^ h.life)) return {};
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

// take: it lies there, and goes back to him. make: it is not in this world, for the save is older than it. leave: somebody has it, or it is used up.
enum class Back { take, make, leave };
// now: the piece in the table, if there is one of that number and kind. same_life: no load since. saved: numbers below it are the save's.
inline Back HowBack(const Owned& o, const State* now, bool same_life, u64 saved) {
    constexpr u64 kSerial = (1ull << 41) - 1;
    if (o.st.flags & kGearCopy) return Back::make;            // in no save
    if (same_life || (o.kind.host_id && (o.kind.host_id & kSerial) < saved)) return now && now->where == kGround ? Back::take : Back::leave;
    return (o.kind.mission & 0x1FFFFFFF) && (o.kind.mission >> 32 & 0x3F) ? Back::leave : Back::make;      // an order's pieces are the mission's to make
}

} // namespace st2::cargo
