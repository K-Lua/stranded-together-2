// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Grenades and rockets on the line, without the game.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "../../core/bytes.hpp"
#include "rate.hpp"

namespace st2::throws {

#pragma pack(push, 1)
struct Launch {
    u8 what = 1, level = 0;
    u16 seq = 0;                                          // its name, together with who sends it
    double ms = 0;
    u64 enemy = 0;                                        // who threw it, by its name in the table; 0: the player who sends it
    double from[3]{};                                     // where the thrower stood
    float at[3]{}, rot[9]{}, v[3]{};                      // from there; m/s
    float factors[3]{1, 1, 1}, a = 0, b = 0, c = -1;      // the game's: of size and damage, and three that the weapon sets
    u16 area = 0, weapon = 0, ammo = 0, projectile = 0;
};
struct End {
    u8 what = 2, bang = 0;                                // bang 0: it is gone without
    u16 seq = 0;
    double ms = 0;
    double pos[3]{};
    float rot[9]{};
};
struct Course {                                           // where one that steers is and goes, ten times a second; several in a row
    u8 what = 3, none = 0;
    u16 seq = 0;
    double ms = 0;
    double pos[3]{};
    float v[3]{};
};
#pragma pack(pop)

constexpr double kSight = 300, kStale = 1500, kEarly = 2000;                  // metres, ms
constexpr double kReach = 400;                            // metres from the thrower: a rocket splits far from him
constexpr std::size_t kMostWaiting = 64;                  // of one player
constexpr unsigned kMostCopies = 32, kMostEach = 12;      // in the air, and as many that lie and wait
constexpr std::size_t kMostCourses = 16;                  // in one packet

// What is only a flying thing and a bang: launchers' grenades, rockets and what they split into, grenades thrown by hand, and those that lie and wait for a signal
// (216 to 218). Not what carries cargo, calls a BT or belongs to the story.
constexpr bool Rod(u16 projectile) { return projectile >= 232 && projectile <= 246; }
constexpr bool Shared(u16 projectile) { return (projectile >= 138 && projectile <= 201) || (projectile >= 202 && projectile <= 212) || (projectile >= 215 && projectile <= 218) || Rod(projectile) || projectile == 264; }

template <class T> bool Fine(const T* p, int n, double most) { for (int i = 0; i < n; ++i) if (!(std::fabs(p[i]) <= most)) return false; return true; }
inline bool Sane(const Launch& l) {
    return l.what == 1 && std::isfinite(l.ms) && Shared(l.projectile) && l.weapon && l.ammo && Fine(l.from, 3, 1e5) && Fine(l.at, 3, kReach) && Fine(l.rot, 9, 1.01) && Fine(l.v, 3, 300) &&
           Fine(l.factors, 3, 10) && std::all_of(l.factors, l.factors + 3, [](float f) { return f >= 0; }) && Fine(&l.a, 3, 1e4);
}
inline bool Sane(const End& e) { return e.what == 2 && e.bang <= 1 && std::isfinite(e.ms) && Fine(e.pos, 3, 1e5) && Fine(e.rot, 9, 1.01); }

constexpr bool Steers(u16 projectile) { return projectile >= 176 && projectile <= 201; }

inline bool Sane(const Course& c) { return c.what == 3 && std::isfinite(c.ms) && Fine(c.pos, 3, 1e5) && Fine(c.v, 3, 300); }
// The speed that brings a copy back onto its course within a fifth of a second.
inline void Steer(const Course& c, const double* at, double late_ms, float* v) {
    double n = 0;
    for (int i = 0; i < 3; ++i) { const double x = c.v[i] + 5 * (c.pos[i] + c.v[i] * late_ms / 1000 - at[i]); v[i] = static_cast<float>(x); n += x * x; }
    if (n = std::sqrt(n); n > 300) for (int i = 0; i < 3; ++i) v[i] = static_cast<float>(v[i] * 300 / n);
}

template <class T> Bytes Write(const T& v) { Bytes b(sizeof v); std::memcpy(b.data(), &v, sizeof v); return b; }
inline Bytes Write(const std::vector<Course>& v) { Bytes b(v.size() * sizeof(Course)); std::memcpy(b.data(), v.data(), b.size()); return b; }
inline bool Read(const u8* p, std::size_t n, std::vector<Course>& v) {
    if (!n || n % sizeof(Course) || n / sizeof(Course) > kMostCourses) return false;
    v.resize(n / sizeof(Course));
    std::memcpy(v.data(), p, n);
    return std::all_of(v.begin(), v.end(), [](const Course& c) { return Sane(c); });
}
template <class T> bool Read(const u8* p, std::size_t n, T& v) { if (n != sizeof v) return false; std::memcpy(&v, p, n); return Sane(v); }

} // namespace st2::throws
