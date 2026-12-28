// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about places and craters: tests/world_tests.cpp.
#include <algorithm>
#include <cmath>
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

// Host: whose a structure is. The save's have no creator in the table; the ones the host's own game calls its own are the host's.
inline PlayerId CreatorOf(PlayerId known, bool own_here, PlayerId host) { return known == kNobody && own_here ? host : known; }

} // namespace shared_world
} // namespace st2
