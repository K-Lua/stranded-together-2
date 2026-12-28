// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The decisions about enemies that need no game. tests/enemies_tests.cpp.
#include <map>
#include <vector>

#include "../../core/replica.hpp"

namespace st2::npc {

enum Defeat : u8 { kDead = 0, kFaint = 1, kSleep = 2, kRestrained = 3, kAlive = 0xFF };   // 4 dying, 5 captured, 6 destroyed: gone as well

// How far down that is. Who lies knocked out can still be tied up or killed, so only the deeper word of two is news.
constexpr int Depth(u8 defeat) { return defeat == kAlive ? 0 : defeat == kFaint || defeat == kSleep ? 1 : defeat == kRestrained ? 2 : 3; }

// How much news of an enemy is worth to a player so far away from it (world_rules.hpp, Apart: in the other area nothing is near).
constexpr float Worth(double metres) { return metres < 60 ? 1.0f : metres < 150 ? 0.6f : metres < 400 ? 0.3f : 0.03f; }

// A BT out in the world is at the player of this game, and catches him wherever it is drawn: it stays with him until it is well away again.
constexpr bool AtPlayer(bool was, double metres) { return metres < (was ? 4 : 2); }

// May an enemy leave its owner, who has had it for so long, for a player who fights it? Not while the owner fights it himself. One that
// thinks in every game (plain) is with whoever it is at, even if the owner has it in sight.
constexpr bool Leaves(bool plain, bool owner_fights, bool owner_sees, u64 held) { return !owner_fights && (plain ? held > 500 : !owner_sees && held > 3000); }

// Two players fight one enemy: he sees only the one whose game thinks for him. So he goes to the other as soon as that one is clearly nearer,
// as he would turn to him if he saw both. Clearly, or he would go back and forth, and forget each time what he was about.
constexpr bool TurnsTo(double owner, double other, u64 held) { return held > 8000 && other + 5 < owner && other < owner * 0.6; }

// A boss goes for one player: the one whose game leads it. Who gets it next, or nobody: it stays. Everybody who fights it or stands near has
// his turn, whoever waited longest first, so that none of them is safe beside it; a player who is dead or gone gives it up at once.
struct Turn { PlayerId who; bool can, fights; double metres; u64 last_ms; };   // last_ms: when he had it last, 0 never
constexpr u64 kBossTurn = 15000;
inline PlayerId NextTurn(const std::vector<Turn>& all, PlayerId owner, u64 held) {
    bool stays = false;
    for (const Turn& t : all) stays |= t.who == owner && t.can;
    if (stays && held < kBossTurn) return kNobody;
    const Turn* best = nullptr;
    for (const Turn& t : all) {
        if (t.who == owner || !t.can || (stays && !t.fights && t.metres > 50)) continue;
        if (!best || t.last_ms < best->last_ms || (t.last_ms == best->last_ms && t.metres < best->metres)) best = &t;
    }
    return best ? best->who : kNobody;
}

// One enemy here against the table's word on it. Every change of the word has a new serial, one higher.
enum class Word { same, tell, fell, wait, stale };   // tell: this game knows better. stale: down here since before we knew it, alive in the table
struct Fate {
    static constexpr u64 kHeard = 15000;   // a word of ours that the table has kept this long was heard: a line is given up after 10 s of silence
    bool up = false;             // what it is here came about here, from the table's life `up_serial`
    bool down = false;           // it was as far down here as the table said at `down_serial`, or further: then `as`
    u8 as = kAlive;
    u32 up_serial = 0, down_serial = 0;
    u64 rise_ms = 0;
    bool given = false;          // the owner's word, written by this game into the table: the host may have taken the enemy away before he heard it
    u8 gave = kAlive;
    u32 gave_serial = 0;
    u64 gave_ms = 0;

    Word Look(u8 table, u32 serial, u8 here, bool mine, u64 now) {
        if (given) {
            // The table is back where it was, or somebody else's shallower word came first: ours was refused, and is still news.
            if (serial - gave_serial <= 1 && Depth(table) < Depth(gave) && Depth(here) > Depth(table)) {
                given = down = false;
                up = true;
                up_serial = serial;
            } else if (serial - gave_serial > 1 || now - gave_ms > kHeard) given = false;
        }
        const Word w = Judge(table, serial, here, mine, now);
        if (w == Word::tell && mine) { given = true; gave = here; gave_serial = serial; gave_ms = now; }
        return w;
    }

private:
    Word Judge(u8 table, u32 serial, u8 here, bool mine, u64 now) {
        if (table == kAlive) {
            down = false;
            rise_ms = 0;
            if (here != kAlive) return mine || (up && up_serial == serial) ? Word::tell : Word::stale;
            up = true;
            up_serial = serial;
            return Word::same;
        }
        if (Depth(here) >= Depth(table)) {
            // Further down than the table has it: only what happened here since is news, not what an old world brought along.
            const u8 from = down && down_serial == serial ? as : up && serial - up_serial <= 1 ? table : here;
            const bool news = Depth(here) > Depth(from);
            down = true;
            down_serial = serial;
            as = from;
            rise_ms = 0;
            up = news;
            up_serial = serial + 1;   // should it be let up before the news is heard, it is still news
            return news || (mine && Depth(here) > Depth(table)) ? Word::tell : Word::same;
        }
        if (down && down_serial == serial) {   // it came round, or the game revived it
            if (mine) return Word::tell;
            if (!rise_ms) rise_ms = now;
            if (now - rise_ms < 5000) return Word::wait;   // the owner's will do so any moment
            down = false;
        }
        return Word::fell;
    }
};

// A step of a mission runs in every game, in some of them much later, and asks once from each. The first to ask is served; the others' first
// question after that is the same one, unless an order was started meanwhile (order_ms: when the newest one was): then it may be that one's.
class Served {
public:
    static constexpr u64 kSame = 10 * 60 * 1000, kTwice = 2000, kStart = 5000;   // kStart: a step may ask before the table shows its order as started
    bool New(PlayerId who, u64 now, u64 order_ms = 0) {
        std::erase_if(v_, [&](const One& x) { return now - x.ms > kSame; });
        for (One& x : v_) if (order_ms > x.ms + kStart) continue; else if (const auto [i, first] = x.by.try_emplace(who, now); first || now - i->second < kTwice) return false;
        v_.push_back({now, {{who, now}}});
        return true;
    }
private:
    struct One { u64 ms; std::map<PlayerId, u64> by; };
    std::vector<One> v_;
};

} // namespace st2::npc
