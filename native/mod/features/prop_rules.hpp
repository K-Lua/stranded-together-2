// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Things of a player that fly about without a bang, on the line, without the game.
#include <cmath>
#include <cstring>
#include <deque>

#include "cargo_flight_rules.hpp"

namespace st2::props {

// The Dollman, the blood boomerangs, the disc, an electric pile. The game makes these with the weapon they come from, so they cannot be made anew like a grenade:
// the others see a copy that is led along the way. The catapult's shell (322) and 254 are of the same kind; their copies were never seen, so they are left out.
constexpr bool Flies(u16 projectile) {
    return projectile == 251 || projectile == 252 || projectile == 321 || projectile == 331 || projectile == 332;
}
constexpr std::size_t kMost = 8;             // of one player
constexpr double kSight = 200;               // metres

#pragma pack(push, 1)
struct PlaceWire { double ms = 0; double pos[3]{}; u32 turn = 0; };
#pragma pack(pop)

inline cargo::Moment ToMoment(const PlaceWire& w) {
    cargo::Moment m;
    m.ms = w.ms;
    std::copy(w.pos, w.pos + 3, m.pos);
    cargo::UnpackTurn(w.turn, m.rot);
    return m;
}
inline bool Read(const Bytes& b, PlaceWire& w) {
    if (b.size() != sizeof w) return false;
    std::memcpy(&w, b.data(), sizeof w);
    return std::isfinite(w.ms) && std::all_of(w.pos, w.pos + 3, [](double v) { return std::fabs(v) <= 1e6; });
}

// The way it went, shown a little later than it was told.
class Track {
public:
    void Add(const cargo::Moment& m) {
        if (at_.empty() || m.ms > at_.back().ms) at_.push_back(m);
        if (at_.size() > 64) at_.pop_front();
    }
    bool empty() const { return at_.empty(); }
    double last() const { return at_.empty() ? 0 : at_.back().ms; }
    // False: it is not there yet.
    bool At(double ms, cargo::Moment& out) {
        if (at_.empty() || ms < at_.front().ms) return false;
        while (at_.size() > 1 && at_[1].ms <= ms) at_.pop_front();
        // Lying still is not told again: what comes next begins where it lay, not half way there already.
        const bool still = at_.size() > 1 && at_[1].ms - at_[0].ms > 500;
        out = at_.size() == 1 || still ? at_.front() : cargo::Between(at_[0], at_[1], ms);
        if (still && ms > at_[1].ms - 50) { cargo::Moment from = at_[0]; from.ms = at_[1].ms - 50; out = cargo::Between(from, at_[1], ms); }
        return true;
    }
private:
    std::deque<cargo::Moment> at_;
};

} // namespace st2::props
