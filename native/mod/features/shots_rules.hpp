// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Shots on the line, without the game.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <string_view>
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
constexpr u32 kEnemyMark = 0x53550000;     // an enemy's: its own game aims it at the player there, but whoever stands in its way is hit in his
constexpr bool Ours(u32 serial) { return (serial & 0xFFFE0000) == kMark; }
constexpr bool Harmless(u32 serial, bool own_sam) { return Ours(serial) && !(own_sam && (serial & 0xFFFF0000) == kEnemyMark); }

// ---- empty shells: thrown out by the shot, or all at once from an open drum
#pragma pack(push, 1)
struct Shell { float at[3]{}, v[3]{}; };                  // as the weapon lies, from its place
struct Shells {
    double ms = 0;
    u64 enemy = 0;                                        // as in Burst
    u16 area = 0, weapon = 0, ammo = 0;
    u8 piece = 0;
};
#pragma pack(pop)
constexpr std::size_t kMostShells = 8;                    // of the 16 a frame that the game takes: the player's own need theirs
constexpr double kShellSight = 15, kShellTell = 25;       // metres
inline Bytes Write(const Shells& s, const std::vector<Shell>& v) {
    const std::size_t n = std::min(v.size(), kMostShells);
    Bytes b(sizeof s + n * sizeof(Shell));
    std::memcpy(b.data(), &s, sizeof s);
    if (n) std::memcpy(b.data() + sizeof s, v.data(), n * sizeof(Shell));
    return b;
}
inline bool Read(const u8* p, std::size_t n, Shells& s, std::vector<Shell>& v) {
    v.clear();
    if (n < sizeof s + sizeof(Shell) || (n - sizeof s) % sizeof(Shell) || (n - sizeof s) / sizeof(Shell) > kMostShells) return false;
    std::memcpy(&s, p, sizeof s);
    if (!std::isfinite(s.ms) || !s.weapon || !s.ammo || (!s.enemy && !s.piece)) return false;
    v.resize((n - sizeof s) / sizeof(Shell));
    std::memcpy(v.data(), p + sizeof s, v.size() * sizeof(Shell));
    return std::ranges::all_of(v, [](const Shell& x) { return Finite(x.at, 6) && std::hypot(x.at[0], x.at[1], x.at[2]) < 5 && std::hypot(x.v[0], x.v[1], x.v[2]) < 50; });
}
// Into the frame of three axes, and out of it.
inline void Into(const float* axes, const double* v, float* out) {
    for (int k = 0; k < 3; ++k) out[k] = static_cast<float>(v[0] * axes[k * 3] + v[1] * axes[k * 3 + 1] + v[2] * axes[k * 3 + 2]);
}
inline void OutOf(const float* axes, const float* v, double* out) {
    for (int i = 0; i < 3; ++i) out[i] = double{v[0]} * axes[i] + double{v[1]} * axes[3 + i] + double{v[2]} * axes[6 + i];
}

// ---- what goes on at a weapon for longer than a shot: fire, gas and water that come out of it, a charge, the trail of a blade
#pragma pack(push, 1)
struct Flare {
    u32 effect = 0;                                       // the game's hash of its name
    u8 turn = 0;                                          // another one: it began anew
    bool operator==(const Flare&) const = default;
};
struct Glow {                                             // all of one weapon, told when it changes, and once a second as long as there is any
    double ms = 0;
    u64 enemy = 0;                                        // as in Burst
    u16 area = 0, weapon = 0;
    u8 piece = 0;
};
#pragma pack(pop)
constexpr std::size_t kMostFlares = 12;
constexpr double kGlowAgain = 1000, kGlowSilent = 3000;   // ms: told again, and taken for over when nothing comes
constexpr double kGlowSight = 150;                        // metres

inline Bytes Write(const Glow& g, const std::vector<Flare>& v) {
    Bytes b(sizeof g + v.size() * sizeof(Flare));
    std::memcpy(b.data(), &g, sizeof g);
    if (!v.empty()) std::memcpy(b.data() + sizeof g, v.data(), v.size() * sizeof(Flare));
    return b;
}
inline bool Read(const u8* p, std::size_t n, Glow& g, std::vector<Flare>& v) {
    v.clear();
    if (n < sizeof g || (n - sizeof g) % sizeof(Flare) || (n - sizeof g) / sizeof(Flare) > kMostFlares) return false;
    std::memcpy(&g, p, sizeof g);
    if (!std::isfinite(g.ms) || !g.weapon || (!g.enemy && !g.piece)) return false;
    v.resize((n - sizeof g) / sizeof(Flare));
    if (!v.empty()) std::memcpy(v.data(), p + sizeof g, v.size() * sizeof(Flare));
    return std::ranges::all_of(v, [](const Flare& f) { return f.effect != 0; });
}
// The flash of a shot is told with the shot.
inline bool OfAShot(std::string_view name) { return name.find("MuzzleFlash") != name.npos; }

// What plays at one weapon, looked at every frame: by its hash, and which one of that name it is.
class Watched {
public:
    using Now = std::vector<std::pair<u32, const void*>>;
    // True: it has to be told.
    bool Look(const Now& now, double ms) {
        std::vector<Flare> v;
        std::vector<const void*> which;
        for (const auto& [effect, one] : now) {
            if (v.size() == kMostFlares) break;
            const auto old = std::ranges::find(flares_, effect, &Flare::effect);
            const std::size_t i = static_cast<std::size_t>(old - flares_.begin());
            u8 turn = 0;
            if (old != flares_.end()) turn = static_cast<u8>(old->turn + (which_[i] != one));
            else if (const auto last = turns_.find(effect); last != turns_.end()) turn = static_cast<u8>(last->second + 1);
            turns_[effect] = turn;
            v.push_back({effect, turn});
            which.push_back(one);
        }
        const bool tell = v != flares_ || (!v.empty() && ms - told_ >= kGlowAgain);
        flares_ = std::move(v);
        which_ = std::move(which);
        if (!flares_.empty()) seen_ = ms;
        if (tell) told_ = ms;
        return tell;
    }
    const std::vector<Flare>& flares() const { return flares_; }
    bool Quiet(double ms) const { return flares_.empty() && ms - seen_ > kGlowSilent; }
    double told() const { return told_; }
    explicit Watched(double ms = 0) : seen_(ms) {}
private:
    std::vector<Flare> flares_;
    std::vector<const void*> which_;
    std::map<u32, u8> turns_;
    double told_ = 0, seen_ = 0;
};
// From what plays at a friend's weapon to what should: what to end, what to begin.
struct Change { std::vector<u32> end, begin; };
inline Change Between(const std::vector<Flare>& has, const std::vector<Flare>& wants) {
    Change c;
    for (const Flare& f : has) if (std::ranges::find(wants, f.effect, &Flare::effect) == wants.end()) c.end.push_back(f.effect);
    for (const Flare& f : wants) if (std::ranges::find(has, f) == has.end()) c.begin.push_back(f.effect);
    return c;
}

} // namespace st2::shots
