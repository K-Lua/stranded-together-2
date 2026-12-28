// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about vehicles: tests/world_tests.cpp.
#include <cmath>
#include <cstdint>

namespace st2::shared_world {

// Complete, but never seen in the real game: off, so vehicles do as in 0.4.0. What each is and how to test it: docs/live-world.md, "Switched off".
constexpr bool kShareHits = false;             // the owner is told of hits, a copy itself takes none
constexpr bool kShareLamps = false;            // the driver's headlight switch, on the others' copies
constexpr bool kOneOfTwo = false;              // a vehicle made twice for one request: the second goes
constexpr bool kTellTakenDown = false;         // a vehicle a guest took apart while his line was down is gone for all afterwards

constexpr double kOnTop = 0.6;                 // metres above the vehicle's origin, which is on the ground while it stands
constexpr float kNudge = 2;                    // metres per second

// Does a contact with a copy that somebody else's game moves count? A friend's vehicle goes through the player from the first one on. An
// enemy's hits him as in the game alone, but once: the copy gets its speed anew in every frame, so it would push him along as well.
constexpr std::uint64_t kHitMs = 60;
inline bool Counts(bool enemys, std::uint64_t since_first) { return enemys && since_first < kHitMs; }

// Does a player stand on a vehicle, not beside it? axes: its rotation, right, forward and up. On a slope the height in the world says nothing:
// who stands before a truck that comes uphill is higher than its origin, who stands at the back of its bed may be lower. So it is measured along
// the vehicle's own up axis, as long as that points up. One that lies on its side has its origin half its width above the ground, one on its
// roof all of its height: there the height in the world counts, from a limit that goes down as the vehicle turns over.
inline bool OnTop(const double* player, const double* origin, const float* axes) {
    const double x = player[0] - origin[0], y = player[1] - origin[1], z = player[2] - origin[2];
    return axes[8] > 0.7 ? x * axes[6] + y * axes[7] + z * axes[8] > kOnTop : z > kOnTop * axes[8];
}

// Is a player where a vehicle is, whatever its kind? A truck is about 6 m long and 2.4 m wide; some room for what it moves within a frame.
inline bool Within(const double* player, const double* origin, const float* axes) {
    const double x = player[0] - origin[0], y = player[1] - origin[1], z = player[2] - origin[2];
    return std::fabs(x * axes[0] + y * axes[1] + z * axes[2]) < 1.8 && std::fabs(x * axes[3] + y * axes[4] + z * axes[5]) < 4 &&
           std::fabs(x * axes[6] + y * axes[7] + z * axes[8]) < 3;
}

// Does he stand on its roof or load, with his feet over it?
inline bool Aboard(const double* player, const double* origin, const float* axes) {
    const double x = player[0] - origin[0], y = player[1] - origin[1], z = player[2] - origin[2], up = x * axes[6] + y * axes[7] + z * axes[8];
    return axes[8] > 0.7 && std::fabs(x * axes[0] + y * axes[1] + z * axes[2]) < 1.3 && std::fabs(x * axes[3] + y * axes[4] + z * axes[5]) < 3.2 && up > 1.2 && up < 4;
}
// Where he is after it moved and turned from `from` to `to`, in the same place on it.
inline void Along(const double* from, const float* from_axes, const double* to, const float* to_axes, double* player) {
    double d[3]{}, in[3]{};
    for (int i = 0; i < 3; ++i) d[i] = player[i] - from[i];
    for (int k = 0; k < 3; ++k) for (int i = 0; i < 3; ++i) in[k] += d[i] * from_axes[3 * k + i];
    for (int i = 0; i < 3; ++i) { player[i] = to[i]; for (int k = 0; k < 3; ++k) player[i] += in[k] * to_axes[3 * k + i]; }
}

// A copy that stands: is it to be put at its place? At once for a new place. On a slope it can come to rest a metre away after that, and once the
// game has parked it nothing moves it any more: three more times then, for on some ground it will not stay. Far away it is always wrong.
inline bool RestAgain(bool fresh, double off, float turn, std::uint64_t since_last, int tries) {
    if (fresh) return off > 0.4 || turn > 0.12f;
    return off > 4 ? since_last > 30000 : off > 0.3 && since_last > 4000 && tries < 3;
}

// This game took life from a vehicle that another player's game keeps. He is told of what his own game does not see: a hit by the player here, and any
// hit while he himself is too far away for the vehicle to be loaded there.
constexpr double kSees = 200;                  // metres
inline bool Told(bool mine, bool owner_sees) { return mine || !owner_sees; }

// The enemies tell which vehicle they put right in this frame, and how fast it goes. Game thread.
void Led(const std::uint8_t* vehicle, const double* pos, const float* axes, const float* speed);

} // namespace st2::shared_world
