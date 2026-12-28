// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The decisions about enemies that need no game. tests/enemies_tests.cpp.
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

#include "../../core/replica.hpp"
#include "../common.hpp"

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

// Two players fight one enemy: he goes to the other as soon as that one is clearly nearer. Clearly, or he would go back and forth, and forget
// each time what he was about.
constexpr bool ClearlyNearer(double owner, double other, u64 held) { return held > 8000 && other + 5 < owner && other < owner * 0.6; }

// Whom an enemy would turn to if he saw everybody. He sees only the player whose game thinks for him, so the host judges in his place, by what
// each player's game says: how near, whether he was hit from there, whether that player stands before his eyes, and whether he has noticed
// the one he is with. That one keeps him unless somebody else is clearly the better aim: he would go back and forth, and begin anew each time.
struct Aim { PlayerId who; bool can, hit, seen; double metres; };
constexpr int kWary = 2;                   // from this level on he has noticed somebody (0 calm .. 4 alarmed)
constexpr double Pull(const Aim& a, bool noticed) { return (a.metres + 2) * (a.hit ? 0.5 : 1) * (a.seen ? 0.7 : 1) * (noticed ? 0.7 : 1); }   // the less, the more
inline PlayerId TurnsTo(const std::vector<Aim>& all, PlayerId owner, int level, u64 held) {
    if (held < (level >= kWary ? 5000u : 1500u)) return kNobody;
    double mine = 1e18, best = 1e18;
    for (const Aim& a : all) if (a.who == owner && a.can) mine = Pull(a, level >= kWary);
    PlayerId to = kNobody;
    for (const Aim& a : all) if (a.who != owner && a.can && (a.hit || a.seen || a.metres < 8)) if (const double p = Pull(a, false); p < best) { best = p; to = a.who; }
    return best < mine * 0.7 ? to : kNobody;
}

// A boss goes for one player: the one whose game leads it. Who gets it next, or nobody: it stays. Everybody who fights it or stands near has
// his turn, whoever waited longest first, so that none of them is safe beside it; a player who is dead or gone gives it up at once.
struct Turn { PlayerId who; bool can, fights; double metres; u64 last_ms; };   // last_ms: when he had it last, 0 never
constexpr u64 kBossTurn = 15000, kBossIdle = 3000;   // idle: with a player who is far away and does nothing to it
inline PlayerId NextTurn(const std::vector<Turn>& all, PlayerId owner, u64 held) {
    bool stays = false, idle = false;
    for (const Turn& t : all) if (t.who == owner && t.can) { stays = true; idle = !t.fights && t.metres > 50; }
    if (stays && held < (idle ? kBossIdle : kBossTurn)) return kNobody;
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

// What this game asked for a camp, kept until the line has surely carried it: a line that is dead but not given up yet loses an event without a
// word. After a reconnect the latest are said again, and whoever hears them knows each by its number.
class Asked {
public:
    static constexpr u64 kKeep = 60000;        // a line is given up after 10 s of silence, and is mostly back within the minute
    void Add(u64 number, Bytes data, u64 now) { Drop(now); v_.push_back({number, now, std::move(data)}); }
    std::vector<Bytes> Again(u64 now) { Drop(now); std::vector<Bytes> out; for (const One& x : v_) out.push_back(x.data); return out; }
    void Clear() { v_.clear(); }
private:
    struct One { u64 number, ms; Bytes data; };
    void Drop(u64 now) { std::erase_if(v_, [&](const One& x) { return now - x.ms > kKeep; }); }
    std::vector<One> v_;
};
class Heard {                                  // the other side of it
public:
    bool New(u64 number) {
        if (std::find(v_.begin(), v_.end(), number) != v_.end()) return false;
        if (v_.size() >= 256) v_.erase(v_.begin());
        v_.push_back(number);
        return true;
    }
private:
    std::vector<u64> v_;
};

// Enemies a game made in the middle of play, as the host keeps them. An alarm rings in every game, and each may send its own reinforcements:
// what two games made from the same thing, about the same time and place, is one enemy with a body in both, and is not made a second time.
#pragma pack(push, 1)
struct Claim { PlayerId who; Guid body; };     // which entity is this one in that player's game
struct MadeWire { u8 type = 0; PlayerId by = kNobody; Guid setup, body; float pos[3]{}; };
#pragma pack(pop)
struct MadeRec {
    MadeWire w;
    std::vector<Claim> claims;                 // of the others: whose own game made it too
    u64 ms = 0;
    Guid BodyIn(PlayerId p) const { for (const Claim& c : claims) if (c.who == p) return c.body; return p == w.by ? w.body : Guid{}; }
    // By the body alone, those are never the same in two games: a player who comes back may have another number, and somebody else his old one.
    bool Is(const Guid& body) const { return body == w.body || std::any_of(claims.begin(), claims.end(), [&](const Claim& c) { return c.body == body; }); }
};
constexpr u64 kTogether = 20000;
constexpr double kNearby = 80;                 // m: the games' spawn points for one alarm are around one camp
constexpr u64 kOwnFirst = 3000;                // so long a game waits for its own before it makes a copy of another's
template <class Rows> u64 Twin(const Rows& rows, const MadeWire& w, u64 now) {
    u64 best = 0;
    double bd = kNearby;
    for (const auto& [id, r] : rows) {
        if (r.w.type != w.type || r.w.setup != w.setup || now - r.ms > kTogether || r.BodyIn(w.by)) continue;
        const double d = std::hypot(static_cast<double>(r.w.pos[0]) - w.pos[0], static_cast<double>(r.w.pos[1]) - w.pos[1], static_cast<double>(r.w.pos[2]) - w.pos[2]);
        if (d < bd) { bd = d; best = id; }
    }
    return best;
}

} // namespace st2::npc
