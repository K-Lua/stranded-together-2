// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
#include <algorithm>
#include <cmath>

#include "../types.hpp"

namespace st2::tar {

#pragma pack(push, 1)
struct Wire { double pos[3]{}; float range = 0; u16 area = 0; };
#pragma pack(pop)
static_assert(sizeof(Wire) == 30);

constexpr double kShown = 250, kKept = 300;         // metres: made within the first, taken away beyond the second
constexpr int kMostEach = 8;                        // pools of one player: each is an entity in every game near him
constexpr u64 kFade = 4000;                         // ms between the word that it is over and the end of it

// Another game wrote it.
inline bool Sane(const Wire& w) { return std::all_of(w.pos, w.pos + 3, [](double v) { return std::abs(v) < 1e5; }) && w.range > 0.2f && w.range < 80; }
// The radius the game gives a pool of that range (0x141ab5fb7).
inline float Radius(float range) { return range * 0.05f * 0.3f + range; }
inline bool Told(const Wire& a, const Wire& b) { return a.area != b.area || std::abs(a.range - b.range) > 0.1f || std::hypot(a.pos[0] - b.pos[0], a.pos[1] - b.pos[1], a.pos[2] - b.pos[2]) > 0.25; }

} // namespace st2::tar
