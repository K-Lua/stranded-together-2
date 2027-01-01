// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about places and craters: tests/world_tests.cpp.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "../common.hpp"

namespace st2 {

// Both maps of the game use the same numbers for their places. Two things are only near each other when they are in the same area.
constexpr double kElsewhere = 1e9;
template <class A, class B> double Apart(u16 area_a, const A* a, u16 area_b, const B* b) {
    if (area_a != area_b) return kElsewhere;
    return std::hypot(static_cast<double>(a[0]) - b[0], static_cast<double>(a[1]) - b[1], static_cast<double>(a[2]) - b[2]);
}

namespace shared_world {

constexpr u8 kCrater = 46;                      // the craters' table, by the hash of the place's GUID; the structures read it as well
#pragma pack(push, 1)
struct CraterWire {
    Guid place;
    double pos[3]{};
    float radius = 0, angle = 0, birth = 0;     // birth: game days
    u16 map = 0, campaign = 0;                  // the area, and what the game's record has instead of it
    u8 kind = 0, open = 0, gone = 0;            // gone: a mission took it away
};
#pragma pack(pop)

constexpr float kHeld = 2;                      // seconds: a closed crater is given this much again every frame
// Before the game's update, for each of its craters. all: the game is about to open every one, because its player comes back from the Seam.
inline void Hold(bool open, float& delay, bool closed, bool all) {
    if (open) return;
    if (closed) delay = std::max(delay, kHeld);
    else if (all) delay = 0;
}
// Two games may have made the same crater at the same time, each with an angle by chance: the table's counts, as long as no hole is there.
inline bool MakeAlike(const CraterWire& table, bool open, float& angle, float& birth) {
    if (open || (angle == table.angle && birth == table.birth)) return false;
    angle = table.angle;
    birth = table.birth;
    return true;
}
// A game says that an opening crater took a structure away. That cannot be while every crater of the table that reaches it is closed.
// The reach is generous: a structure goes when any part of it is inside.
inline bool TakenTooEarly(const std::vector<CraterWire>& craters, u16 area, const double* pos) {
    bool closed = false;
    for (const CraterWire& c : craters) {
        if (c.gone || Apart(area, pos, c.map, c.pos) > c.radius + 30) continue;
        if (c.open) return false;
        closed = true;
    }
    return closed;
}

// A train of the monorail. Each line has some in either direction; at its end a train begins again at the first stop, so its way is a circle.
struct Train {
    float at = 0, speed = 0, waited = 0;        // metres along the line, metres a second, seconds at the stop it stands at
};
// How far `to` is ahead of `from`, the short way round. Backwards the distance along the line falls.
inline float Ahead(float from, float to, float round, bool backwards) {
    float d = backwards ? from - to : to - from;
    if (round > 1) d -= round * std::round(d / round);
    return d;
}
inline float Later(const Train& t, bool backwards, float seconds) { return t.at + (backwards ? -1 : 1) * t.speed * seconds; }
// Seconds that `mine` is behind `theirs`.
inline float Behind(const Train& mine, const Train& theirs, float round, bool backwards, float cruise) {
    const float d = Ahead(mine.at, theirs.at, round, backwards);
    return d / std::max(cruise, 1.f) + (std::fabs(d) < 1 && mine.speed == 0 && theirs.speed == 0 ? theirs.waited - mine.waited : 0);
}
// Which of theirs each of mine is. Both are looked at in their order along the line, and turned until they lie closest. Empty: not the same number.
inline std::vector<int> SameTrains(const std::vector<Train>& mine, const std::vector<Train>& theirs, float round, bool backwards) {
    const std::size_t n = mine.size();
    if (n != theirs.size()) return {};
    const auto order = [](const std::vector<Train>& v) {
        std::vector<int> o(v.size());
        for (std::size_t i = 0; i < o.size(); ++i) o[i] = static_cast<int>(i);
        std::sort(o.begin(), o.end(), [&](int a, int b) { return v[static_cast<std::size_t>(a)].at < v[static_cast<std::size_t>(b)].at; });
        return o;
    };
    const std::vector<int> a = order(mine), b = order(theirs);
    std::vector<int> best(n);
    float least = 1e30f;
    for (std::size_t turn = 0; turn < n; ++turn) {
        float sum = 0;
        for (std::size_t i = 0; i < n; ++i) sum += std::fabs(Ahead(mine[static_cast<std::size_t>(a[i])].at, theirs[static_cast<std::size_t>(b[(i + turn) % n])].at, round, backwards));
        if (sum >= least) continue;
        least = sum;
        for (std::size_t i = 0; i < n; ++i) best[static_cast<std::size_t>(a[i])] = b[(i + turn) % n];
    }
    return best;
}
// How fast its time runs until it is where theirs is. Never 0: at a stop the game does some things in every frame in which it has not waited yet.
inline float TrainPace(float behind, bool ridden) {
    if (std::fabs(behind) < 0.3f) return 1;
    return std::clamp(1 + behind / 4, ridden ? 0.6f : 0.1f, ridden ? 1.4f : 3.f);
}

// A section of a road, or of a monorail (which is never "not done"). Rain wears it from 100 down; at 0 the game takes a road away again.
struct Track {
    bool done = false;
    float condition = 0;
};
constexpr float kFullTrack = 100;
enum class TrackDo : u8 {
    nothing,
    tell_done, tell_mended,            // this player's game did it, and the host does not know yet
    finish, take_back, wear            // the game has to come to what is wanted
};
// Guest. here: as it is; last: as it was when it was looked at before, or was set to; want: the table's row, or, while there is none, what the world
// was loaded with; waiting: a word of this player about it is on its way, so the table is not up to date. Rain wears it in every game, but only the
// host's counts. Nothing but this player's work makes it better.
inline TrackDo GuestTrack(const Track& here, const Track& last, const Track& want, bool waiting) {
    if (here.done && !last.done && !want.done) return TrackDo::tell_done;
    if (here.done && last.done && here.condition > last.condition + 0.5f) return TrackDo::tell_mended;
    if (waiting) return TrackDo::nothing;
    if (here.done != want.done) return want.done ? TrackDo::finish : TrackDo::take_back;
    return here.done && std::fabs(here.condition - want.condition) > 1 ? TrackDo::wear : TrackDo::nothing;
}
// Host: worth telling?
inline bool TrackMoved(const Track& here, const Track& told) { return here.done != told.done || (here.done && std::fabs(here.condition - told.condition) >= 2); }
inline float Mended(float condition, float by) { return std::clamp(condition + by, 0.f, kFullTrack); }

// The six materials in store at one place.
struct Amounts {
    i64 n[6]{};
    bool operator==(const Amounts&) const = default;
    bool any() const { return *this != Amounts{}; }
};
inline Amounts Less(const Amounts& a, const Amounts& b) { Amounts r; for (int i = 0; i < 6; ++i) r.n[i] = a.n[i] - b.n[i]; return r; }
inline Amounts Plus(const Amounts& a, const Amounts& b) { Amounts r; for (int i = 0; i < 6; ++i) r.n[i] = std::max<i64>(0, a.n[i] + b.n[i]); return r; }
// A player takes back at the terminal what he took out or put in. The game puts the whole store back as it was before; what others did there since
// has to stay.
inline Amounts Undone(const Amounts& now, const Amounts& change) { return Plus(now, Less({}, change)); }
// Host: two players took the same materials before they heard of each other, so more is gone than was there. That is owed, and the next that comes in
// pays for it: nothing is ever there twice. What to take out now.
inline Amounts Settle(const Amounts& stock, Amounts& owed) {
    Amounts pay;
    for (int i = 0; i < 6; ++i) owed.n[i] -= pay.n[i] = std::clamp<i64>(owed.n[i], 0, std::max<i64>(0, stock.n[i]));
    return pay;
}
// The crystals a guest carries. The host's world has the host's on his Sam: paid into a store they would be there twice. When the host goes back to
// an older save the stores do, too, and with them what a guest took out or paid in: so his count goes back to what it was then.
struct Purse {
    struct Had { u64 world = 0; u32 play_s = 0; i32 n = 0; };         // from this second on of the host's clock
    std::vector<Had> had;
    // Whether that happened in the world played now, which was loaded at that second.
    static bool Holds(const Had& h, u64 world, u32 loaded_s) { return h.world == world || h.play_s <= loaded_s; }
    i32 Now(u64 world, u32 loaded_s) const {
        for (auto h = had.rbegin(); h != had.rend(); ++h) if (Holds(*h, world, loaded_s)) return h->n;
        return 0;                                                       // here for the first time: the host still has those on his Sam
    }
    void Note(u64 world, u32 loaded_s, u32 play_s, i32 n) {
        std::erase_if(had, [&](const Had& h) { return !Holds(h, world, loaded_s); });
        if (had.size() >= 200) had.erase(had.begin());
        had.push_back({world, play_s, n});
    }
};
struct Purses {                                                         // one for each campaign
    std::map<u64, Purse> of;
    std::string Text() const {
        std::string s = "st2 crystals 1\n";
        for (const auto& [campaign, p] : of) for (const Purse::Had& h : p.had) s += std::to_string(campaign) + " " + std::to_string(h.world) + " " + std::to_string(h.play_s) + " " + std::to_string(h.n) + "\n";
        return s + "end\n";
    }
    static std::optional<Purses> Parse(const std::string& text) {
        std::istringstream in(text);
        std::string line;
        if (!std::getline(in, line) || line != "st2 crystals 1") return {};
        Purses p;
        while (std::getline(in, line)) {
            if (line == "end") return p;
            unsigned long long campaign = 0, world = 0;
            Purse::Had h;
            if (std::sscanf(line.c_str(), "%llu %llu %u %d", &campaign, &world, &h.play_s, &h.n) != 4 || h.n < 0) return {};
            h.world = world;
            p.of[campaign].had.push_back(h);
        }
        return {};
    }
};
// Host: the words of one guest's game count once and in their order. known: one of them came before.
enum class Word : u8 { counts, again, early };
inline Word InOrder(bool known, u32 last, u32 seq) { return !known || seq == last + 1 ? Word::counts : seq <= last ? Word::again : Word::early; }
// The last one before it, of a game the host has not heard yet: first is the oldest word that game has no answer for. Any number taken as the first
// would drop those before it, lost on the way or said while the host loaded.
inline u32 HeardBefore(const std::map<u32, u32>& heard, u32 run, u32 first) { const auto i = heard.find(run); return i == heard.end() ? first - 1 : i->second; }

// A copy that fell over or was built by itself: does it stand where the original does? pos in metres, rows: its three axes.
inline bool SamePlace(const double* a, const float* rows_a, const double* b, const float* rows_b) {
    if (std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) > 0.15) return false;
    for (int i = 0; i < 9; ++i) if (!(std::fabs(rows_a[i] - rows_b[i]) <= 0.04f)) return false;
    return true;
}

// Host: whose a structure is. The save's have no creator in the table; the ones the host's own game calls its own are the host's.
inline PlayerId CreatorOf(PlayerId known, bool own_here, PlayerId host) { return known == kNobody && own_here ? host : known; }

// Host: is a structure that is being built to count as done, though its builder never said so? He is gone and the copy here has come to rest, or there was
// no word of it for two minutes: a shelter takes 13 s, and who walks about with a rope in his hand tells of it all the time.
inline bool LeftUnfinished(bool builder_here, bool grows_here, u64 silent_ms) { return silent_ms >= 120000 || (!builder_here && !grows_here); }

} // namespace shared_world
} // namespace st2
