// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A guest arrives in the host's own save, and so on the host's own feet. Where he stands instead: a step beside, on the same ground, with
// nothing in between. Knows the world only through a line that hits something or not.
#include <array>
#include <cmath>
#include <functional>
#include <vector>

#include "../common.hpp"

namespace st2::beside {

using Point = std::array<double, 3>;
struct Hit { Point at{}; double up = 1; };       // up: how much the surface faces upwards, 1 = level
using Line = std::function<bool(const Point& from, const Point& to, Hit& hit)>;

inline constexpr double kNear = 0.9;             // two bodies closer than this stand in each other
inline constexpr double kStep = 0.3;             // so much higher or lower the ground may be
inline constexpr double kWide = 0.35;            // a body needs this much room around its middle

inline double Flat(const Point& a, const Point& b) { return std::hypot(a[0] - b[0], a[1] - b[1]); }

// Behind his right shoulder is the camera. Without room for it the game moves it into his head, and he does not see himself.
inline bool CameraFits(const Point& at, double right, const Line& line) {
    const double x = std::cos(right), y = std::sin(right);
    const Point head{at[0], at[1], at[2] + 1.6}, side{head[0] + x * 1.1, head[1] + y * 1.1, head[2]}, back{side[0] + y * 2.8, side[1] - x * 2.8, side[2] + 0.3};
    Hit hit;
    return !line(head, side, hit) && !line(side, back, hit);
}

// right: the direction of his right hand, radians. To his sides first, so that both see the same, and rather with room for the camera.
// False: no such place, he stays where he is.
inline bool Find(const Point& own, double right, const std::vector<Point>& others, const Line& line, Point& out) {
    constexpr double kTurns[] = {0, 3.14159265, 2.35619449, 0.78539816, -0.78539816, -2.35619449, -1.57079633, 1.57079633};
    bool found = false;
    for (const double away : {1.3, 1.9, 2.6, 3.4}) for (const double turn : kTurns) {
        const double x = std::cos(right + turn), y = std::sin(right + turn);
        const Point to{own[0] + x * away, own[1] + y * away, own[2]};
        bool free = true;
        for (const Point& o : others) free = free && !(std::fabs(o[2] - own[2]) < 2 && Flat(o, to) < kNear);
        Hit hit;
        for (const double high : {0.5, 1.0, 1.6}) for (const double side : {-kWide, 0.0, kWide}) {
            if (!free) break;
            const Point a{own[0] - y * side, own[1] + x * side, own[2] + high};
            free = !line(a, {a[0] + x * (away + kWide), a[1] + y * (away + kWide), a[2]}, hit);
        }
        double ground = 0;
        // Under his middle and around it, and once on the way: no gap, no edge, no slope to slide down.
        const Point spots[] = {to, {to[0] + kWide, to[1], 0}, {to[0] - kWide, to[1], 0}, {to[0], to[1] + kWide, 0}, {to[0], to[1] - kWide, 0}, {own[0] + x * away / 2, own[1] + y * away / 2, 0}};
        for (const Point& s : spots) {
            if (!free) break;
            free = line({s[0], s[1], own[2] + 0.5}, {s[0], s[1], own[2] - 1}, hit) && std::fabs(hit.at[2] - own[2]) <= kStep && hit.up > 0.85;
            if (&s == spots) ground = hit.at[2];
        }
        if (!free) continue;
        const Point here{to[0], to[1], ground};
        const bool good = CameraFits(here, right, line);
        if (good || !found) out = here;
        found = true;
        if (good) return true;
    }
    return found;
}

} // namespace st2::beside
