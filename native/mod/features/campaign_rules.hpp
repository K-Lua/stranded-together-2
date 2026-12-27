// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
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

// The first look at a loaded world comes seconds after it began. Is what a fact holds then news for the others, who have what the save said?
// had: the save has it. One it does not have was written since; at zero it says no more than one that is not there.
inline bool NewsSinceLoad(bool saved, bool had, bool as_in_save, bool zero) { return saved && (had ? !as_in_save : !zero); }

// Heading out from a terminal takes a scene of a few seconds; what he left on the shelf goes at its end.
inline bool LeftOnShelf(u64 now, u64 at_terminal) { return at_terminal && now - at_terminal < 20000; }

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

// A scene of the story that waits for its place shows a black screen until that is loaded, and a place loads only around Sam. The game brings him
// there first; when the order was another player's work he can be anywhere: then the dark would never end.
struct Dark {
    enum Act { wait, fetch, jump, back, stop };
    struct Sight {
        bool place = false;       // the place is one of the map he is on
        bool free = false;        // alive and in the open: he can be taken somewhere
        bool others = false;      // the others' scene is on, on this map and far from him
        bool ended = false;       // he missed it, and where the story stands after it is known
        bool known = false;       // where the story stood before it is known
    };
    // back: to where the story stood before; if it leads into the dark again at once: stop, until he can see the scene or the others are through.
    Act Step(u64 now, const Sight& s) {
        if (!since_) since_ = now;
        if (s.ended) return Leave(now, jump);
        if (now - since_ < 2000) return wait;
        if (s.place && s.free && s.others && !fetched_) { fetched_ = true; return fetch; }
        // A place of this map may be the right one and only load slowly. Not on this map: a journey of the story may be about to begin, which takes everything of this map away.
        if (now - since_ < (!s.place ? 10000u : s.free ? 60000u : 30000u)) return wait;
        const bool again = left_ && since_ - left_ < 120000;
        return Leave(now, s.known && !again ? back : stop);
    }
    void Over() { since_ = 0; fetched_ = false; }      // no scene waits any more
    u64 since() const { return since_; }
    u64 left() const { return left_; }

private:
    Act Leave(u64 now, Act a) { left_ = now; Over(); return a; }
    u64 since_ = 0, left_ = 0;
    bool fetched_ = false;
};

// The others' scene is on, and a network here waits in the dark for its place. Is that the same event, so that he is taken to where they are?
// His own next scene can wait while they still watch one that began long ago somewhere else.
inline bool SameEvent(bool same_network, u64 announced, u64 waits_since) { return same_network || announced + 5000 >= waits_since; }

// A scene began elsewhere t ms ago and does not play here yet. How long do the others wait for this player? They cannot skip meanwhile.
struct Expected {
    bool map = false;         // he is on the other map
    bool remote = false;      // it is a small one, and he is not near it
    bool away = false;        // dead, in his room, or in a load
    bool cut = false;         // a scene shows here
    bool same = false;        // that very one
    bool dark = false;        // only its black screen, until its place is loaded
};
inline bool NotExpected(u64 t, const Expected& e) {
    if (e.map) return true;
    if (e.cut) return !e.same && t > (e.dark ? 15000u : 8000u);      // another one, of any length. Should this one still follow, he watches it then
    return t > 8000 || (e.away && t > 1000) || e.remote;
}

// A facility goes to level `to`. From which level on the game shall raise it: the ones up to `top` were reached here and gave their reward.
inline i32 RewardedUpTo(i32 level, i32 top, i32 to) { return std::max(level, std::min(top, to)); }

} // namespace st2::campaign
