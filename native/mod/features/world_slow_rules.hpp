// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
#include <algorithm>
#include <cmath>

#include "../common.hpp"

// Slow motion of another player's game. tests/world_tests.cpp.
namespace st2::slow {

#pragma pack(push, 1)
// A request of the game's (0x140d712d0) without what is only true on that machine. Curves and sound by their names: the same files in every game.
struct Wire {
    float scale[3]{1, 1, 1};            // the world's, the player's, the camera's; where there is a curve, that one counts
    float seconds = 0, in = 0, out = 0;
    Guid curves[3]{}, sound{};
    u32 name = 0;                       // all ones: none
    i32 priority = 0;
    u8 flags[5]{};
    double pos[3]{};
    u16 area = 0;
};
struct End { u32 name = 0; float out = 0; };
#pragma pack(pop)

constexpr double kNear = 80;            // metres between the two
constexpr float kLongest = 12;          // seconds. What the player may hold as long as he likes (the choice of a weapon: 10000) is his alone
constexpr u32 kNoName = 0xFFFFFFFF;

// Worth telling: it ends by itself, and time is what it changes.
inline bool Shared(float seconds, const float* scale, bool curve) { return seconds > 0 && seconds <= kLongest && (curve || scale[0] < 0.99f || scale[1] < 0.99f); }
// Another game wrote it.
inline bool Sane(const Wire& w) {
    const auto in = [](float v, float lo, float hi) { return v >= lo && v <= hi; };
    return std::all_of(w.scale, w.scale + 3, [&](float v) { return in(v, 0.01f, 2); }) && in(w.seconds, 0.01f, kLongest) && in(w.in, 0, 5) && in(w.out, 0, 5) &&
           w.priority >= 0 && w.priority <= 1000 && std::all_of(w.flags, w.flags + 5, [](u8 f) { return f <= 1; }) &&
           std::all_of(w.pos, w.pos + 3, [](double v) { return std::fabs(v) < 1e6; });
}


// A friend's is over. due: what he began and this game has not begun yet.
template <class Due, class Id> void NotBegun(Due& due, Id from, u32 name) { std::erase_if(due, [&](const auto& d) { return d.first == from && d.second.name == name; }); }
// The local player begins one of this name, and the game has one of each: a friend's end of it is not about his. Those without a name stay apart.
template <class Theirs> void Ours(Theirs& theirs, u32 name) { if (name != kNoName) std::erase_if(theirs, [&](const auto& t) { return t.first.second == name; }); }

} // namespace st2::slow
