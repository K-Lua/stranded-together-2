// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Decisions of the campaign feature that need no game: tests/campaign_tests.cpp runs them.
#include <algorithm>
#include <array>
#include <bit>
#include <map>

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

// A fact that stands for a step of an order. The step begins only when its section is switched while the order runs; a fact that is there already keeps it
// from ever beginning. So the fact is written only where that can harm nothing, or when the game had 15 s and two tries and did not do it. Only time in
// which it could have done it counts: a scene, a menu or a terminal can take minutes, and the step still has to begin after it.
enum class StepAct { change, wait, write };
struct StepSight {
    bool runs_here = false, runs_there = false;      // the order, in this game and for the others
    bool delayed = false;                            // the game would only put the switch off
    bool open = true;                                // the step around it is on: else a begin does nothing
};
class StepWait {
public:
    StepAct Look(u64 now, const StepSight& s) {
        const u64 passed = last_ ? std::min<u64>(now - last_, 500) : 0;      // he may have been away since the last look
        last_ = now;
        if (!s.runs_here) return s.runs_there ? StepAct::wait : StepAct::write;
        if (s.delayed) return StepAct::wait;
        waited_ += passed;
        if (waited_ > 15000 && (tries_ >= 2 || !s.open)) return StepAct::write;
        if (!s.open || (tries_ && now - tried_ < 3000)) return StepAct::wait;
        return StepAct::change;
    }
    void Tried(u64 now) { tried_ = now; ++tries_; }

private:
    u64 last_ = 0, waited_ = 0, tried_ = 0;
    unsigned tries_ = 0;
};

// The scripts of an order run in every game, so each comes to the same step by itself, the slower player later: out of a scene, a menu or a terminal that
// put it off, or because he walks there later. The others may have finished the step by then. Its begin is no news any more, and it does not begin here either.
// Whether it is late or meant to begin a second time cannot always be told, and a script may ask only once. So a refused begin stays owed: when the order then
// stands still, with no step begun since, it was meant, and is made up for. It is forgotten when the order goes on.
class StepOnce {
public:
    // Where the table stands when a world begins; here: the step is on in this game too.
    void Base(bool on, u32 begins, bool here) { *this = {}; on_ = on; begins_ = knew_ = begins; behind_ = on && !here; had_ = on && here; }
    // What the table says now, and how often the step has begun for all. runs: the order runs here. True: it has begun once more.
    bool Table(u64 now, bool on, u32 begins, bool runs) {
        const bool more = begins != begins_;
        if (more) {
            had_ = ahead_;
            behind_ = !ahead_;
            ahead_ = owed_ = granted_ = false;
            next_run_ = !runs;
            begins_ = begins;
            began_ = now;
        }
        if (!on && (on_ || more)) ended_ = now;
        on_ = on;
        return more;
    }
    // The order starts here. What the others began before that belongs to this run; the rest to one that is over.
    void OrderStarts() { if (!next_run_) behind_ = ahead_ = had_ = false; next_run_ = owed_ = granted_ = false; refused_ = 0; }
    // The game keeps the script's begin in its queue: a scene or a menu is in the way.
    void PutOff(u64 now) { if (now - queued_ > 2000) asked_ = now; queued_ = now; }
    // This game's own script begins it. False: it is over already. That counts once: when the script comes to it again, a while later, the step is
    // meant to begin a second time.
    bool Script(u64 now) {
        if (!on_ && !granted_ && (behind_ || (refused_ && now - refused_ < 10000))) {
            const bool late = queued_ && now - queued_ < 2000 && asked_ <= ended_;      // asked for before the others were through
            if (!late && !owed_) owed_ = true, still_ = 0, last_ = now;
            behind_ = false;
            refused_ = now;
            return false;
        }
        behind_ = owed_ = granted_ = false;
        refused_ = 0;
        if (on_) had_ = true;
        else ahead_ = true, knew_ = begins_;
        return true;
    }
    // Another step of the order has begun: the order goes on. One that the same script begins along with this one says nothing.
    void Moved(u64 now) { if (now - refused_ > 3000) owed_ = false; }
    // Seen while it is owed. waits: a step that has begun since is on, or the game cannot begin one now. True: begin it.
    bool MakeUp(u64 now, bool runs, bool waits) {
        if (!owed_) return false;
        if (!runs || on_) { owed_ = false; return false; }
        still_ = waits ? 0 : still_ + std::min<u64>(now - last_, 1000);
        last_ = now;
        if (still_ < 15000) return false;
        owed_ = false;
        return granted_ = true;
    }
    void Followed(bool on) { if (on) had_ = true; else ahead_ = false; }      // it was switched here because the table says so
    // It is on for all, and this game was through it already: that it is over here is news, not the other way round.
    bool Through() const { return on_ && had_; }
    bool owed() const { return owed_; }
    bool OnSince(const StepOnce& o) const { return on_ && began_ && began_ + 2000 > o.ended_; }      // this one is on, and began when that one was over
    u32 knew() const { return knew_; }      // how many begins this game knew of when its script began it

private:
    bool on_ = false, behind_ = false, ahead_ = false, had_ = false, next_run_ = false;     // behind: the last begin was the others', this game's script has not come to it
    bool owed_ = false, granted_ = false;
    u32 begins_ = 0, knew_ = 0;
    u64 refused_ = 0, began_ = 0, ended_ = 0, asked_ = 0, queued_ = 0, still_ = 0, last_ = 0;
};
// Host: a player's game asks for a step to be on. It did not know of the last begin, and that one is over: it is the same one, late.
inline bool LateBegin(bool on_now, u32 begins, u32 knew) { return !on_now && knew < begins; }

// Host: how many facts that his world never had each guest may bring: they stay in the save for good. A question that has to wait is looked at again in
// every frame, so only what was taken counts.
class BroughtFacts {
public:
    static constexpr u32 kMost = 2000;
    bool Room(u8 who) const { const auto i = n_.find(who); return i == n_.end() || i->second < kMost; }
    void Took(u8 who) { ++n_[who]; }
    void Clear() { n_.clear(); }
private:
    std::map<u8, u32> n_;
};

// An order for lost cargo. The game numbers them from one on, 28 bits: the top four say here whose game made it up, so that none comes twice.
inline bool IsLost(u64 id) { return (id >> 32 & 0x3F) == 7 && (id & 0x1FFFFFFF) && !(id >> 47); }
inline u8 LostRange(u64 id) { return id >> 24 & 15; }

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
// quiet: how long nothing has kept him that can lead into it: no other scene, no world that went dark for a moment.
inline bool NotExpected(u64 t, u64 quiet, const Expected& e) {
    if (e.map) return true;
    if (e.cut) return !e.same && (e.dark ? quiet > 15000 : t > 8000);      // another one, of any length. Should this one still follow, he watches it then
    return quiet > 8000 || (e.away && quiet > 1000) || e.remote;
}

// The world of a player in a scene goes dark for some seconds where the scene takes him to its place. He is in it all the same, and is asked before
// the others skip. since_picture: how long ago he saw the last of it.
inline bool DarkForAMoment(bool in_it, bool same_map, u64 since_picture) { return in_it && same_map && since_picture < 15000; }

// Nobody waits for him any more. Is the scene lost for him, so that his game goes on from its end? Who is only slower than the others, still in the scene
// before or just out of it, comes to it later and sees it from its start. Who has seen it follows his own game.
inline bool Missed(bool in_scene, u64 since_picture, bool seen) { return !in_scene && since_picture > 8000 && !seen; }

// Does a scene that the mod started here hold the player for good? Its picture stands still for half a minute, or it goes round and round for 90 s while
// nobody else is in it any more: it waits for something that only the game it began in has. One that waits for a button goes round as well, so he gets that long
// to press it. At a choice it waits for him, and may.
struct HeldScene {
    void Begin(u64 now) { what_ = 0; frame_ = last_ = -1; round_ = false; moved_ = alone_ = now; }
    bool Step(u64 now, u64 what, int frame, bool paused, bool others, bool choice) {
        if (what != what_ || paused) { Begin(now); what_ = what; frame_ = last_ = frame; return false; }
        if (frame != frame_) moved_ = now;
        if (frame >= 0) { round_ |= frame < last_; last_ = frame; }      // -1: between two rounds there may be no picture
        frame_ = frame;
        if (others || choice) alone_ = now;
        return now - moved_ >= 30000 || (round_ && now - alone_ >= 90000);
    }

private:
    u64 what_ = 0, moved_ = 0, alone_ = 0;
    int frame_ = -1, last_ = -1;
    bool round_ = false;
};

// The game's menus. Whoever opens a terminal's pages holds two flags until he is through with them, and shutting them has steps: in the second one it waits
// for the one flag, which the game takes back itself, but only when the other is gone and no step is left. Is he who held them gone by then, a scene that was
// stopped or begun in between, it waits for itself for good: the mouse is free and the player cannot do a thing (seen in a real game over Steam).
struct Menus {
    static constexpr u16 kHeld = 0xA;       // 2 and 8
    u16 flags = 0;
    i32 pages = 0;
    u8 step = 0, after = 0;                 // after: a load or the title waits for the pages to be shut
    bool Idle() const { return !(flags & kHeld) && !step; }
    bool OnScreen() const { return pages > 0 && (flags & kHeld); }
    bool Locked() const { return pages <= 0 && (flags & kHeld) == kHeld && step == 2 && !after; }
};
// True: they wait for themselves, and nobody is there who could still end it. free: the player stands in the world, in no scene and at no terminal.
struct LockedMenus {
    bool Step(u64 now, const Menus& m, bool free) {
        if (!free || !m.Locked()) { since_ = 0; return false; }
        if (!since_) since_ = now;
        return now - since_ >= 10000;
    }
private:
    u64 since_ = 0;
};
// The game has a state for the time between a beaten boss and the scene after it, in which the player may do nothing. Left in between, nobody ends it: he
// stands in the world and cannot move (seen in the same game). Only after a scene that the mod left, and when no other has come in the meantime.
struct LeftLocked {
    static constexpr unsigned kAfterBoss = 17;
    void Left() { left_ = true; since_ = 0; }
    bool Step(u64 now, bool on, bool free) {
        if (!left_ || !free) { since_ = 0; return false; }
        if (!on) { left_ = false; return false; }
        if (!since_) since_ = now;
        if (now - since_ < 10000) return false;
        left_ = false;
        return true;
    }
private:
    u64 since_ = 0;
    bool left_ = false;
};
// A scene holds him (HeldScene). With a page before him he may take his time; if the menus are only busy, they get a while to come to an end.
struct LeaveScene {
    bool Step(u64 now, bool held, const Menus& m) {
        if (!held || m.OnScreen()) { since_ = 0; return false; }
        if (!since_) since_ = now;
        return m.Idle() || now - since_ >= 90000;
    }
private:
    u64 since_ = 0;
};

// What a player says about a scene holds only while his game goes on: with every word comes a beat, a new one every 2 s. The line has a thread of its own
// and stays up when the game stands still. Time in which this game itself stood still and read nothing does not count against him.
struct Pulse {
    void Step(u64 ms, u64 word) { quiet_ = word == word_ ? quiet_ + std::min<u64>(ms, 500) : 0; word_ = word; }
    bool alive() const { return quiet_ < 10000; }

private:
    u64 word_ = 0, quiet_ = 0;
};

// One bit for each of the at most 800 entries of the corpus.
using CorpusBits = std::array<u8, 100>;
inline int CorpusCount(const CorpusBits& b) { int n = 0; for (const u8 x : b) n += std::popcount(x); return n; }
inline bool CorpusNews(const CorpusBits& here, const CorpusBits& table) { for (std::size_t i = 0; i < here.size(); ++i) if (here[i] & ~table[i]) return true; return false; }

// What a guest says he earned at once, or where his scene is: no game of the mod's says more, and a changed one is not believed. Points can be taken away too.
inline bool SaneEarned(i32 add) { return add >= -1000000 && add <= 1000000; }
inline bool SanePlace(const double (&p)[3]) { return std::all_of(p, p + 3, [](double v) { return v > -1e5 && v < 1e5; }); }

// A facility goes to level `to`. From which level on the game shall raise it: the ones up to `top` were reached here and gave their reward.
inline i32 RewardedUpTo(i32 level, i32 top, i32 to) { return std::max(level, std::min(top, to)); }

} // namespace st2::campaign
