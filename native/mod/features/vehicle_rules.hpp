#pragma once
// What needs no game to be decided about vehicles: tests/world_tests.cpp.
#include <cmath>

namespace st2::shared_world {

constexpr double kOnTop = 0.6;                 // metres above the vehicle's origin, which is on the ground while it stands
constexpr float kNudge = 2;                    // metres per second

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

} // namespace st2::shared_world
