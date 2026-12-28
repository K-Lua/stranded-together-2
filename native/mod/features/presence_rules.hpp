// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about a player's place: tests/map_tests.cpp.
#include <algorithm>
#include <cmath>

#include "../types.hpp"

namespace st2::presence {

inline bool Place(const double* p) { return std::all_of(p, p + 3, [](double v) { return std::abs(v) < 1e5; }); }

// Fills in where the player was last seen out in the session's world. last: how it was 200 ms ago. In a private room, dead or loading, his place is
// not one of the map; he says himself where he was, so that who joins meanwhile knows it as well.
inline void Remember(PresenceWire& w, const PresenceWire& last) {
    const Phase phase = static_cast<Phase>(w.phase);
    const bool out = (phase == Phase::world || phase == Phase::cutscene) && !(w.bits[0] & (1ull << 3 | 1ull << 10));    // a scene in the private room or the Seam is not out
    w.last_area = last.last_area;
    std::copy_n(last.last_pos, 3, w.last_pos);
    if (out && w.flags & kInSession && Place(w.pos)) {
        w.last_area = w.area;
        std::copy_n(w.pos, 3, w.last_pos);
    } else if (phase == Phase::boot || phase == Phase::title || (phase != Phase::loading && w.area != w.last_area)) {
        w.last_area = 0;
        std::fill_n(w.last_pos, 3, 0.0);
    }
}

} // namespace st2::presence
