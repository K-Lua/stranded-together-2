// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Shots on the line, without the game.
#include <cmath>
#include <cstring>
#include <vector>

#include "../../core/bytes.hpp"

namespace st2::shots {

#pragma pack(push, 1)
struct Bullet { float at[3]{}, v[3]{}; };                 // from the shooter's place; m/s, the spread is in it
struct Burst {                                            // what one shooter fired with one weapon in one frame
    double ms = 0;
    u64 enemy = 0;                                        // its name in the table; 0: the player who sends it
    double from[3]{};                                     // where the shooter stood
    float muzzle[3]{};                                    // from there
    u16 area = 0, weapon = 0, ammo = 0, attack = 0;
    u32 flash = 0;                                        // the effect at the muzzle, 0: none
    u8 piece = 0;                                         // the weapon among what the player wears
    u8 silenced = 0, line = 0, line2 = 0, impact = 0;     // the game's kinds of tracer and hit
    float life = 0, straight = 0, drop[2]{};
};
#pragma pack(pop)

constexpr u8 kLines = 0x46, kImpacts = 0x29;              // the game has no kinds beyond, and looks them up unasked
constexpr unsigned kMostBullets = 16;                     // the game takes 32 a frame from everybody together
constexpr double kEarshot = 400, kFarPellets = 150;       // metres
constexpr double kStale = 700;                            // ms: a shot heard later than that is worse than none

inline bool Finite(const float* p, unsigned n) { for (unsigned i = 0; i < n; ++i) if (!std::isfinite(p[i])) return false; return true; }

inline Bytes Write(const Burst& b, const std::vector<Bullet>& bullets) {
    const std::size_t n = std::min<std::size_t>(bullets.size(), kMostBullets);
    Bytes out(sizeof b + n * sizeof(Bullet));
    std::memcpy(out.data(), &b, sizeof b);
    std::memcpy(out.data() + sizeof b, bullets.data(), n * sizeof(Bullet));
    return out;
}
// False: nothing a game of ours sends. Without a bullet it is a launcher: flash and sound alone, what flies is told by throws.cpp.
inline bool Read(const u8* p, std::size_t n, Burst& b, std::vector<Bullet>& bullets) {
    bullets.clear();
    if (n < sizeof b || (n - sizeof b) % sizeof(Bullet) || (n - sizeof b) / sizeof(Bullet) > kMostBullets) return false;
    std::memcpy(&b, p, sizeof b);
    if (!std::isfinite(b.ms) || !Finite(b.muzzle, 3) || std::hypot(b.muzzle[0], b.muzzle[1], b.muzzle[2]) > 50) return false;
    if (n > sizeof b && (!b.attack || b.line >= kLines || b.line2 >= kLines || b.impact >= kImpacts || !(b.life > 0 && b.life < 60) || !(b.straight >= 0) || !Finite(&b.straight, 3))) return false;
    for (const double v : b.from) if (!(std::fabs(v) < 1e5)) return false;
    bullets.resize((n - sizeof b) / sizeof(Bullet));
    std::memcpy(bullets.data(), p + sizeof b, bullets.size() * sizeof(Bullet));
    for (const Bullet& u : bullets) {
        if (!Finite(u.at, 6)) return false;
        const float speed = std::hypot(u.v[0], u.v[1], u.v[2]);
        if (std::hypot(u.at[0], u.at[1], u.at[2]) > 50 || speed < 1 || speed > 5000) return false;
    }
    return true;
}
enum class When { wait, now, never };
// `late`: how far behind its sender the shooter is drawn here.
inline When Due(double shot_ms, double now, double late) {
    const double since = now - shot_ms - late;
    return since < 0 ? (since < -2000 ? When::never : When::wait) : since > kStale ? When::never : When::now;
}

// The number that marks a bullet of ours in the game's own records; the game counts its attacks up from 1.
constexpr u32 kMark = 0x53540000;
constexpr bool Ours(u32 serial) { return (serial & 0xFFFF0000) == kMark; }

} // namespace st2::shots
