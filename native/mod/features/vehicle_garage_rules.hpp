// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about the garages: tests/garage_tests.cpp.
#include <deque>
#include <map>
#include <optional>
#include <vector>

#include "../types.hpp"
#include "world_rules.hpp"

namespace st2::garage {

// The states of the game's record of a vehicle. 2 and 6 are made when the menu opens and are gone when it closes: the vehicle stands in the world.
enum State : u8 { kStored = 0, kOfOthers = 1, kOut = 2, kOnTrain = 3, kFree = 4, kSentTo = 5, kNear = 6 };
constexpr bool Lasting(u8 s) { return s == kStored || s == kOfOthers || s == kOnTrain || s == kSentTo; }
constexpr bool Outside(u8 s) { return s == kOut || s == kNear; }

#pragma pack(push, 1)
struct Kept {
    u32 place = 0;               // the facility's number: its content id is another one in every game
    u16 bits = 0, extra = 0;     // kind and origin; what a generator charged above the maximum
    u32 colour = 0, parts = 0, likes = 0;
    u64 time = 0;
    u8 state = kStored, seen = 0;
    int kind() const { return bits & 0xF; }
    // The time and the likes are not worth a word: every game counts them for itself.
    bool operator==(const Kept& o) const { return place == o.place && bits == o.bits && extra == o.extra && colour == o.colour && parts == o.parts && state == o.state; }
};
// A player's deed. id: the vehicle's in the garage, given by whose game put it there first. vehicle, token: the one in the world.
enum Deed : u8 { kPut = 1, kTake, kDrop, kChange };
struct Wish {
    u64 world = 0;
    u32 run = 0, first = 0, seq = 0;     // first: the oldest one he has no answer for
    u8 what = 0;
    u64 id = 0;
    Kept kept;
    u64 vehicle = 0;
    u32 token = 0;
};
struct Reply { u32 run = 0, seq = 0; u8 yes = 0; };
#pragma pack(pop)

// Every vehicle in a garage, and what may be done with it. The host's is the truth. A guest's deed is a wish: it counts once, however often it is
// said, and is answered the same way each time. Of two players who take the same one the first gets it.
enum class Answer : u8 { no, yes, later };
class Ledger {
public:
    std::map<u64, Kept> rows;
    // away: takes a vehicle out of the world. later: it is not known yet, but was heard of.
    template <class Away> Answer Do(const Wish& w, Away away) {
        const auto r = rows.find(w.id);
        switch (w.what) {
        case kPut: {
            if (!w.id || !Lasting(w.kept.state) || w.kept.kind() < 1 || w.kept.kind() > 3) return Answer::no;
            if (r != rows.end()) return Answer::yes;
            if (w.vehicle || w.token) if (const Answer a = away(w.vehicle, w.token); a != Answer::yes) return a;      // another player was there first
            rows[w.id] = w.kept;
            return Answer::yes;
        }
        case kTake: return rows.erase(w.id) ? Answer::yes : Answer::no;
        case kDrop:
            if (w.id) return rows.erase(w.id) ? Answer::yes : Answer::no;
            return away(w.vehicle, w.token);
        case kChange:
            if (r == rows.end() || !Lasting(w.kept.state) || w.kept.kind() != r->second.kind()) return Answer::no;
            r->second = w.kept;
            return Answer::yes;
        }
        return Answer::no;
    }
    // Nothing: no answer yet. He says it again. fresh: it counted just now.
    template <class Away> std::optional<bool> Hear(const Wish& w, Away away, bool& fresh) {
        fresh = false;
        Heard& h = heard_.try_emplace(w.run, Heard{w.first - 1, {}}).first->second;
        const shared_world::Word word = shared_world::InOrder(true, h.last, w.seq);
        if (word == shared_world::Word::early) return {};
        if (word == shared_world::Word::again) {
            const auto a = h.said.find(w.seq);
            return a != h.said.end() && a->second;
        }
        const Answer a = Do(w, away);
        if (a == Answer::later) return {};
        fresh = true;
        h.last = w.seq;
        h.said[w.seq] = a == Answer::yes;
        while (h.said.size() > 256) h.said.erase(h.said.begin());
        return a == Answer::yes;
    }
    void Forget() { rows.clear(); heard_.clear(); }
private:
    struct Heard { u32 last = 0; std::map<u32, bool> said; };
    std::map<u32, Heard> heard_;
};

// Whose record is which row, after a load: this game's come from the host's save, which is a little older than his table. For each record the
// number of its row, or -1. First those that are equal in all, then those that were painted or refitted since. Never one of another kind.
inline std::vector<int> Pair(const std::vector<Kept>& records, const std::vector<Kept>& rows) {
    std::vector<int> of(records.size(), -1);
    std::vector<bool> used(rows.size());
    for (int pass = 0; pass < 3; ++pass) {
        for (std::size_t i = 0; i < records.size(); ++i) {
            for (std::size_t k = 0; of[i] < 0 && k < rows.size(); ++k) {
                const Kept &a = records[i], &b = rows[k];
                if (used[k] || a.kind() != b.kind()) continue;
                if (pass == 0 ? !(a == b && a.time == b.time) : pass == 1 ? !(a == b) : a.place != b.place) continue;
                of[i] = static_cast<int>(k);
                used[k] = true;
            }
        }
    }
    return of;
}

} // namespace st2::garage
