// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about two players in one truck: tests/world_tests.cpp.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace st2::ride {

// What the one at the wheel does, as the vehicle reads it from its controller.
struct Controls {
    float accel = 0, lean = 0, steer = 0, scale = 1, throttle = 0;
    std::uint16_t flags = 0;                   // brake, boost
    bool dark = false;                         // he switched the headlights off
};
#pragma pack(push, 1)
struct ControlsWire {
    std::int8_t accel = 0, lean = 0, steer = 0, throttle = 0;
    std::uint8_t scale = 50, flags = 0;
};
#pragma pack(pop)
inline ControlsWire Pack(const Controls& c) {
    const auto part = [](float v) { return static_cast<std::int8_t>(std::lround(std::isfinite(v) ? std::clamp(v, -1.f, 1.f) * 127 : 0)); };
    ControlsWire w;
    w.accel = part(c.accel);
    w.lean = part(c.lean);
    w.steer = part(c.steer);
    w.throttle = part(c.throttle);
    w.scale = static_cast<std::uint8_t>(std::lround(std::isfinite(c.scale) ? std::clamp(c.scale, 0.f, 5.f) * 50 : 50));
    w.flags = static_cast<std::uint8_t>((c.flags & 0xFF ? 1 : 0) | (c.flags >> 8 ? 2 : 0) | (c.dark ? 4 : 0));
    return w;
}
inline Controls Unpack(const ControlsWire& w) {
    return {w.accel / 127.f, w.lean / 127.f, w.steer / 127.f, w.scale / 50.f, w.throttle / 127.f, static_cast<std::uint16_t>((w.flags & 1) | (w.flags & 2 ? 0x100 : 0)), (w.flags & 4) != 0};
}
// Worth a word: the others hear and see it.
inline bool Differ(const ControlsWire& a, const ControlsWire& b) {
    return std::abs(a.accel - b.accel) > 6 || std::abs(a.lean - b.lean) > 6 || std::abs(a.steer - b.steer) > 6 || std::abs(a.throttle - b.throttle) > 6 || a.scale != b.scale || a.flags != b.flags;
}

// Is there a place beside the driver? Not while he drives: the way into the truck takes two seconds.
constexpr float kSlow = 1.5f;                  // metres per second
inline bool SeatFree(bool truck, bool rider, float speed) { return truck && !rider && speed < kSlow; }

// How much of a movement is done, soft at both ends.
inline float Eased(std::uint64_t since, std::uint64_t from, std::uint64_t to) {
    if (since <= from) return 0;
    if (since >= to) return 1;
    const float t = static_cast<float>(since - from) / static_cast<float>(to - from);
    return t * t * (3 - 2 * t);
}
// A truck has two seats, the driver's on the right, and the game uses only that one: who gets on from the left climbs over the other. A
// passenger stays there.
constexpr float kBeside = -0.8f;               // metres to the right, from the driver's seat to the other one: his is 0.4 m right of the middle
constexpr std::uint64_t kInFrom = 600, kInTo = 1800, kHandsFrom = 1500, kHandsTo = 2300, kOutTo = 900, kHandsOutTo = 300;

// The player's part of a save, as the game writes and reads it.
struct PlayerRecord {
    std::uint8_t head[0x28];
    double pos[3];                             // +0x28
    float axes[9];                             // +0x40
    std::uint8_t between[0x620 - 0x64];
    std::uint64_t vehicle;                     // +0x620, what he sits in: the game puts him at its wheel again after the load. ~0: on foot
};
static_assert(offsetof(PlayerRecord, pos) == 0x28 && offsetof(PlayerRecord, axes) == 0x40 && offsetof(PlayerRecord, vehicle) == 0x620);
// The numbers of other things he can be in start with a 3.
inline bool InVehicle(const PlayerRecord& r) { return r.vehicle != ~0ull && r.vehicle >> 56 != 3; }
// A passenger is saved as somebody who stands beside the left door and looks the way the truck does.
inline void OnFoot(PlayerRecord& r, const double* truck, const float* axes) {
    r.vehicle = ~0ull;
    for (int i = 0; i < 3; ++i) r.pos[i] = truck[i] - 2.1 * axes[i] + axes[3 + i] + (i == 2 ? 0.3 : 0);
    const float flat = std::hypot(axes[3], axes[4]);
    if (!(flat > 0.1f)) return;
    const float x = axes[3] / flat, y = axes[4] / flat, upright[9] = {y, -x, 0, x, y, 0, 0, 0, 1};
    std::copy_n(upright, 9, r.axes);
}

} // namespace st2::ride
