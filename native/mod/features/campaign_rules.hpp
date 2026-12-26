#pragma once
// Decisions of the campaign feature that need no game: tests/campaign_tests.cpp runs them.
#include <algorithm>

#include "../../core/bytes.hpp"

namespace st2::campaign {

// Which world this is. A number (transfer::World) names a state of the campaign: a load brings a new one, going to another area does not.
struct Turn {
    enum Kind { same, area, world };
    bool loading = true;      // the number is new and its world does not stand here yet: nothing may be done or decided
    // in: a player stands in a world of the session. host: its number is new as soon as it begins to load, while the old world still stands
    // for a moment. A guest's is 0 until the new world is in.
    Kind Step(u64 now, u64 number, u32 serial, bool in, bool host) {
        const bool other = number != number_, moved = serial != serial_;
        if (other) { number_ = number; loading = true; from_ = serial; }
        if (other || !in) since_ = now;
        serial_ = serial;
        const bool was = loading;
        if (in && (!host || serial != from_ || now - since_ > 10000)) loading = false;     // 10 s: the game did not load after all
        return !(other || moved || was != loading) ? same : was ? world : area;
    }

private:
    u64 number_ = 0, since_ = 0;
    u32 serial_ = 0, from_ = 0;
};

// A whole number that two games raised from the same value counts something: the higher one stands, nobody is set back. Whether two equal
// raises were two events, or one that ran in both games, cannot be told: they count once.
inline bool HigherCount(i32 base, i32 stands, i32 asked) {
    return stands > base && asked > stands && static_cast<i64>(asked) - base <= 100;
}

// Coming back from a death or from the Seam is one to three scenes of any length, with parts of a second between them: they are the player's own.
// It is over once he stands in the world, or in his private room, for a second after the last of them. Without a scene (the last save was
// loaded) it takes 10 s.
struct Waking {
    bool on = false;
    void Step(u64 now, bool dead, bool scene, bool stands) {
        if (dead) { on = true; seen_ = false; dead_ = now; }
        seen_ |= scene;
        if (dead || scene || !stands) stood_ = now;
        if (on && now - stood_ >= 1000 && (seen_ || now - dead_ >= 10000)) on = false;
    }

private:
    bool seen_ = false;
    u64 dead_ = 0, stood_ = 0;
};

// A facility goes to level `to`. From which level on the game shall raise it: the ones up to `top` were reached here and gave their reward.
inline i32 RewardedUpTo(i32 level, i32 top, i32 to) { return std::max(level, std::min(top, to)); }

} // namespace st2::campaign
