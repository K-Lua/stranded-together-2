// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about the animals in the shelter, broken things of the level, the looks of structures and signs:
// tests/things_tests.cpp.
#include <cmath>
#include <deque>
#include <map>
#include <vector>

#include "../types.hpp"
#include "world_rules.hpp"

namespace st2::things {

// A guest's words to the host. Each is kept until the host has answered its number, and said again after a while or a lost line. Until then, and a
// moment longer, for the host's row may come after his answer, the guest's game stays as its player made it.
class Said {
public:
    struct Open { u32 seq = 0; Bytes data; };
    const Open& Say(Bytes data, u64 now) {
        open_.push_back({++last_, std::move(data)});
        again_ = now + kAgain;
        return open_.back();
    }
    bool Heard(u32 seq, u64 now) {
        const bool any = !open_.empty() && open_.front().seq <= seq;
        for (; !open_.empty() && open_.front().seq <= seq; open_.pop_front()) quiet_ = now + kQuiet;
        return any;
    }
    bool Again(u64 now) {
        if (open_.empty() || now < again_) return false;
        again_ = now + kAgain;
        return true;
    }
    bool Calm(u64 now) const { return open_.empty() && now >= quiet_; }
    const std::deque<Open>& open() const { return open_; }
    void Forget() { open_.clear(); quiet_ = 0; }          // another world: what was said is of the old one. The numbers go on
private:
    static constexpr u64 kAgain = 5000, kQuiet = 1500;
    std::deque<Open> open_;
    u32 last_ = 0;
    u64 again_ = 0, quiet_ = 0;
};
// The host's side: one line of numbers for each run of a guest's game. first: the oldest one he has no answer for. Without it a guest whose first word
// was lost with the line, and who says a second one before he repeats it, would never have the first one counted.
class Ears {
public:
    shared_world::Word Hear(u32 run, u32 first, u32 seq) {
        u32& last = last_.try_emplace(run, first - 1).first->second;
        const shared_world::Word w = shared_world::InOrder(true, last, seq);
        if (w == shared_world::Word::counts) last = seq;
        return w;
    }
    void Forget() { last_.clear(); }
private:
    std::map<u32, u32> last_;
};

// ---- the shelter
// How many animals of a kind are where. list 0 is the shelter, 1 and up the places where they were set free. Two of a kind are the same to everybody.
struct Kind {
    u8 list = 0, species = 0, variant = 0;
    auto operator<=>(const Kind&) const = default;
};
using Animals = std::map<Kind, i32>;
constexpr i32 kShelterFull = 50, kPlaceFull = 9;          // the game's own limits
inline Animals Changed(const Animals& now, const Animals& before) {
    Animals d = now;
    for (const auto& [k, n] : before) d[k] -= n;
    std::erase_if(d, [](const auto& x) { return x.second == 0; });
    return d;
}
// The change in single steps, in an order that never fills the shelter for a moment: who goes first, then who moves out to a free place, then who comes.
struct Step {
    enum What : u8 { remove, move, add } what = add;      // move: from the shelter to k.list
    Kind k;
    bool operator==(const Step&) const = default;
};
inline std::vector<Step> Steps(Animals d) {
    std::vector<Step> gone, moved, come;
    for (auto& [k, n] : d) {
        if (!k.list) continue;
        for (; n < 0; ++n) gone.push_back({Step::remove, k});
        const auto from = d.find({0, k.species, k.variant});
        for (; n > 0; --n) {
            if (from != d.end() && from->second < 0) { ++from->second; moved.push_back({Step::move, k}); }
            else come.push_back({Step::add, k});
        }
    }
    for (auto& [k, n] : d) {
        if (k.list) continue;
        for (; n < 0; ++n) gone.push_back({Step::remove, k});
        for (; n > 0; --n) come.push_back({Step::add, k});
    }
    gone.insert(gone.end(), moved.begin(), moved.end());
    gone.insert(gone.end(), come.begin(), come.end());
    return gone;
}

// Another game wrote it: no more animals than there is room for, or a few bytes would be work for minutes.
inline bool Fits(const Animals& a) {
    i64 all = 0;
    for (const auto& [k, n] : a) {
        if (std::abs(i64{n}) > 2 * kShelterFull) return false;
        all += std::abs(i64{n});
    }
    return all <= 2000;
}
constexpr std::size_t kMostBroken = 90;                   // in one message

// ---- broken things of the level: key -> bit 0 how it is broken, bits 1 to 3 for how many deliveries already
using Broken = std::map<u64, u8>;
constexpr unsigned kBuckets = 128;                        // rows of the table: 1024 things at most, 8 to a row, and a field holds 100
constexpr unsigned kShelterRow = kBuckets + 1;            // the shelter is one row, beside them and their sum
inline unsigned BucketOf(u64 key) { return static_cast<unsigned>((key * 0x9E3779B97F4A7C15ull) >> 57); }
// The whole table as one number: its rows come one by one, and until all are there a guest must not mend what is only missing on the way.
inline u64 SumOf(const Broken& b) {
    u64 h = b.size();
    for (const auto& [k, v] : b) h += (k ^ v * 0x100000001B3ull) * 0x9E3779B97F4A7C15ull;
    return h;
}
struct Mend { std::vector<std::pair<u64, u8>> put; std::vector<u64> away; bool ages = false; };
inline Mend ToMend(const Broken& here, const Broken& table) {
    Mend m;
    for (const auto& [k, v] : table) {
        const auto i = here.find(k);
        if (i == here.end() || (i->second & 1) != (v & 1)) m.put.emplace_back(k, v);
        else if (i->second != v) m.ages = true;
    }
    for (const auto& [k, v] : here) if (!table.contains(k)) m.away.push_back(k);
    return m;
}
// What this player's game broke since it was last looked at. Becoming older is no news.
inline std::vector<std::pair<u64, u8>> NewlyBroken(const Broken& now, const Broken& before) {
    std::vector<std::pair<u64, u8>> v;
    for (const auto& [k, x] : now) {
        const auto i = before.find(k);
        if (i == before.end() || (i->second & 1) != (x & 1)) v.emplace_back(k, static_cast<u8>(x & 1));
    }
    return v;
}

// ---- the looks of a structure
constexpr unsigned kLookKinds = 6;                           // hologram, music, the spring's water, the spring's hologram, two colours of the room
struct Looks {
    u8 set = 0;
    u32 value[kLookKinds]{};
    bool Has(unsigned i) const { return set >> i & 1; }
    // A value that is not set does not count: each game keeps the last one there.
    bool Same(const Looks& o, unsigned i) const { return Has(i) == o.Has(i) && (!Has(i) || value[i] == o.value[i]); }
    bool operator==(const Looks& o) const { for (unsigned i = 0; i < kLookKinds; ++i) if (!Same(o, i)) return false; return true; }
    void Put(unsigned i, bool on, u32 v) { set = static_cast<u8>(on ? set | 1u << i : set & ~(1u << i)); value[i] = on ? v : 0; }
};

// ---- signs
// Each game numbers them for itself, so a sign is known by what it shows and where it stands.
#pragma pack(push, 1)
struct Sign {
    u8 type = 0;
    u16 area = 0;
    double at[3]{};
    float turn[9]{};
};
#pragma pack(pop)
inline bool SameSign(const Sign& a, const Sign& b) {
    return a.type == b.type && a.area == b.area && std::hypot(a.at[0] - b.at[0], a.at[1] - b.at[1], a.at[2] - b.at[2]) < 0.5;
}
inline bool HasSign(const std::vector<Sign>& v, const Sign& s) {
    for (const Sign& x : v) if (SameSign(x, s)) return true;
    return false;
}
// Those of a that b does not have.
inline std::vector<Sign> Without(std::vector<Sign> a, const std::vector<Sign>& b) {
    std::erase_if(a, [&](const Sign& s) { return HasSign(b, s); });
    return a;
}
// The number of its row, never 0. Only the host makes it, so a place that differs by a hair in another game does not matter.
inline u64 SignId(const Sign& s) {
    u64 h = s.type | static_cast<u64>(s.area) << 8;
    for (const double x : s.at) h = (h ^ static_cast<u64>(std::llround(x * 10))) * 0x9E3779B97F4A7C15ull, h ^= h >> 29;
    return (h & 0xFFFFFFFFFFull) + 1;
}

} // namespace st2::things
