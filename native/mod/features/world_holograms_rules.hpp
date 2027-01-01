// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
#include <algorithm>
#include <cmath>

#include "players_pose.hpp"

// Who talks as a hologram at another player's terminal. tests/world_tests.cpp.
namespace st2::holo {

#pragma pack(push, 1)
// Which one: by its name, or, should that be another one in the other game, by what it is made of and where it stands.
struct Who {
    Guid id{}, looks{};
    double pos[3]{};
    u16 area = 0;
    bool operator==(const Who&) const = default;
};
struct Line { Guid sentence{}; Who who; double ms = 0; };     // no sentence: cut in the middle
// Where it stands now. A scene takes it out of its place at the terminal, to where it is to be seen.
struct At { double pos[3]{}; float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; bool operator==(const At&) const = default; };
#pragma pack(pop)

constexpr unsigned kFields = 4;              // of an object: who, the joints in two parts, and where
constexpr int kMostEach = 3;                 // holograms at one terminal
constexpr double kNear = 15;                 // metres from the player who talks to them
constexpr double kShown = 60, kKept = 70;    // and from the one who only looks on: shown within the first, until beyond the second
constexpr double kSameSpot = 1.5;

inline bool Sane(const Who& w) { return w.id && w.looks && std::all_of(w.pos, w.pos + 3, [](double v) { return std::fabs(v) < 1e5; }); }
// Somewhere about the terminal, and turned, not stretched.
inline bool Sane(const At& a, const Who& w) {
    if (!(std::hypot(a.pos[0] - w.pos[0], a.pos[1] - w.pos[1], a.pos[2] - w.pos[2]) < 30)) return false;
    for (int i = 0; i < 3; ++i) if (!(std::fabs(std::hypot(a.rot[3 * i], a.rot[3 * i + 1], a.rot[3 * i + 2]) - 1) < 0.05f)) return false;
    return true;
}
inline bool SameSpot(const double* a, const double* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]) < kSameSpot; }

// The whole body, as what is not at rest.
inline pose::PiecePose PoseOf(const pose::Joint* now, const pose::Joint* rest, int joints) {
    pose::PiecePose p;
    p.joints = static_cast<u8>(joints);
    for (int i = 0; i < joints; ++i) {
        pose::Joint turned = now[i], moved = now[i];
        turned.pos = rest[i].pos;
        moved.rot = rest[i].rot;
        if (pose::Differ(turned, rest[i])) p.rot.push_back({static_cast<u8>(i), now[i].rot});
        if (pose::Differ(moved, rest[i])) p.pos.push_back({static_cast<u8>(i), now[i].pos});
    }
    return p;
}

} // namespace st2::holo
