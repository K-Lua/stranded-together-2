// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A piece that flies, falls or rolls: what its mover tells, and how the others' own physics are led along the same way.
// Knows no game: tests/cargo_tests.cpp.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <vector>

#include "cargo_rules.hpp"

namespace st2::cargo {

constexpr u8 kCargoFlight = 12;          // made(mover, n): one piece on its way; the object ends with the way

struct Moment {
    double ms = 0;                       // the session's clock
    double pos[3]{};
    float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1};   // the rows are the axes
    float vel[3]{}, spin[3]{};           // metres and radians per second
};

#pragma pack(push, 1)
struct PackedMoment { u16 before = 0; i16 off[3]{}; u32 rot = 0; i16 vel[3]{}; signed char spin[3]{}; };      // tenths of a ms, mm, 1/256 m/s, 1/4 radian/s
struct FlightWire {
    static constexpr int kMoments = 12;
    u64 net = 0;
    u16 area = 0;
    u8 count : 7 = 0, ended : 1 = 0;     // ended: the last moment is where it lies, or where somebody took it
    double ms = 0;                       // of the newest moment
    i32 pos[3]{};                        // mm
    PackedMoment at[kMoments];           // the oldest first, from ms and pos
    std::size_t size() const { return sizeof(FlightWire) - (kMoments - count) * sizeof(PackedMoment); }
};
#pragma pack(pop)
static_assert(sizeof(PackedMoment) == 21 && sizeof(FlightWire) == 31 + 12 * 21);

inline void Upright(float* r) {          // rows 0 and 1 to a rotation
    const auto unit = [](float* v) { const float n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (n < 1e-4f) return false; for (int i = 0; i < 3; ++i) v[i] /= n; return true; };
    bool ok = unit(r);
    if (ok) { const float d = r[0] * r[3] + r[1] * r[4] + r[2] * r[5]; for (int i = 0; i < 3; ++i) r[3 + i] -= d * r[i]; ok = unit(r + 3); }
    if (!ok) { constexpr float one[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; std::copy_n(one, 9, r); return; }
    r[6] = r[1] * r[5] - r[2] * r[4]; r[7] = r[2] * r[3] - r[0] * r[5]; r[8] = r[0] * r[4] - r[1] * r[3];
}
// A rotation in 32 bits: the largest part of its quaternion is left out. Right to a quarter of a degree.
inline u32 PackTurn(const float* r) {
    const float w = r[0] + r[4] + r[8];
    float q[4] = {1 + w, 1 + r[0] - r[4] - r[8], 1 - r[0] + r[4] - r[8], 1 - r[0] - r[4] + r[8]};      // four times the squares
    const int most = static_cast<int>(std::max_element(q, q + 4) - q);
    const float sum[4][4] = {{0, r[7] - r[5], r[2] - r[6], r[3] - r[1]}, {r[7] - r[5], 0, r[1] + r[3], r[2] + r[6]},
                             {r[2] - r[6], r[1] + r[3], 0, r[5] + r[7]}, {r[3] - r[1], r[2] + r[6], r[5] + r[7], 0}};
    const float scale = 0.5f / std::sqrt(std::max(q[most], 1.0f));
    u32 out = static_cast<u32>(most);
    for (int i = 0; i < 4; ++i) if (i != most) out = out << 10 | static_cast<u32>(std::lround(std::clamp(sum[most][i] * scale * 1.41421356f, -1.0f, 1.0f) * 511) + 511);
    return out;
}
inline void UnpackTurn(u32 v, float* r) {
    const int most = static_cast<int>(v >> 30);
    float q[4]{}, left = 1;
    for (int i = 3; i >= 0; --i) if (i != most) { q[i] = (static_cast<float>(v & 1023) - 511) / 511 * 0.70710678f; left -= q[i] * q[i]; v >>= 10; }
    q[most] = std::sqrt(std::max(left, 0.0f));
    const float w = q[0], x = q[1], y = q[2], z = q[3];
    const float m[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
                        2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)};
    std::copy_n(m, 9, r);
    Upright(r);
}
inline float Turned(const float* a, const float* b) { float t = 0; for (int i = 0; i < 9; ++i) t += a[i] * b[i]; return std::acos(std::clamp((t - 1) / 2, -1.0f, 1.0f)); }

// The way from one moment to a later one.
inline Moment Between(const Moment& a, const Moment& b, double ms) {
    const double s = (b.ms - a.ms) / 1000;
    const float t = static_cast<float>((ms - a.ms) / (b.ms - a.ms)), t2 = t * t, t3 = t2 * t;
    Moment out;
    out.ms = ms;
    // Of a flight the speeds tell the curve. Where it hit something in between they do not: straight on.
    double off = 0;
    for (int k = 0; k < 3; ++k) off = std::max(off, std::abs((a.vel[k] + b.vel[k]) / 2 - (b.pos[k] - a.pos[k]) / s));
    const bool curve = off < 0.75;
    for (int k = 0; k < 3; ++k) {
        const double d = b.pos[k] - a.pos[k];
        out.pos[k] = curve ? a.pos[k] + (3 * t2 - 2 * t3) * d + s * ((t3 - 2 * t2 + t) * a.vel[k] + (t3 - t2) * b.vel[k]) : a.pos[k] + t * d;
        out.vel[k] = curve ? a.vel[k] + (b.vel[k] - a.vel[k]) * t : static_cast<float>(d / s);
        out.spin[k] = a.spin[k] + (b.spin[k] - a.spin[k]) * t;
    }
    for (int k = 0; k < 6; ++k) out.rot[k] = a.rot[k] + (b.rot[k] - a.rot[k]) * t;
    Upright(out.rot);
    return out;
}

// How long a way waits before it is told again, in ms. The host's line carries every piece to every other player, whoever threw it, at 150 bytes a time;
// a line of 2 Mbit/s has 250 kB a second for everything.
inline double Pause(std::size_t pieces, std::size_t receivers) { return std::clamp(static_cast<double>(pieces * receivers) * 150 / 100, 50.0, 250.0); }

// What its mover tells of a piece's way. Of a free flight a few moments say it all, around a hit it takes more: only those are told without which the others
// would see it elsewhere. Each time it goes back to before the last time, so one lost packet leaves no hole. The first one has the swing of the arm.
class Tale {
public:
    void Add(const Moment& m) { way_.push_back(m); if (way_.size() > kKept) way_.pop_front(); }
    bool empty() const { return way_.empty(); }
    const Moment& last() const { return way_.back(); }
    bool Due(double ms, double pause) const { return ms - told_ms_ > pause - 4; }      // frames never fall just right
    FlightWire Tell(u64 net, u16 area, double ms, bool ended) {
        FlightWire w;
        w.net = net;
        w.area = area;
        w.ended = ended;
        if (way_.empty()) return w;
        w.ms = last().ms;
        for (int k = 0; k < 3; ++k) w.pos[k] = Mm(last().pos[k]);
        std::size_t from = 0, middle = 0;
        while (from + 1 < way_.size() && (way_[from].ms < before_ || !Near(w, way_[from]))) ++from;
        while (middle + 1 < way_.size() && way_[middle].ms < newest_) ++middle;
        for (const std::size_t i : Needed(from, middle, newest_ > 0 ? 6 : FlightWire::kMoments)) {
            const Moment& m = way_[i];
            PackedMoment& p = w.at[w.count];
            w.count = w.count + 1;
            p.before = static_cast<u16>(std::lround((w.ms - m.ms) * 10));
            p.rot = PackTurn(m.rot);
            for (int k = 0; k < 3; ++k) {
                p.off[k] = static_cast<i16>(Mm(m.pos[k]) - w.pos[k]);
                p.vel[k] = static_cast<i16>(std::lround(std::clamp(m.vel[k] * 256, -32767.0f, 32767.0f)));
                p.spin[k] = static_cast<signed char>(std::lround(std::clamp(m.spin[k] * 4, -127.0f, 127.0f)));
            }
        }
        before_ = newest_;
        newest_ = w.ms;
        told_ms_ = ms;
        return w;
    }
private:
    static constexpr std::size_t kKept = 32;
    static i32 Mm(double v) { return static_cast<i32>(std::lround(std::clamp(v, -1e6, 1e6) * 1000)); }
    static bool Near(const FlightWire& w, const Moment& m) {
        for (int k = 0; k < 3; ++k) if (std::abs(Mm(m.pos[k]) - w.pos[k]) > 32000) return false;
        return w.ms - m.ms < 6500;
    }
    std::vector<std::size_t> Needed(std::size_t from, std::size_t middle, std::size_t most) const {
        std::vector<std::size_t> out;
        for (float loose = 1;; loose *= 2) {
            out.assign(1, from);
            for (std::size_t i = from; i + 1 < way_.size(); i = out.back()) {
                std::size_t to = i + 1;
                while (to + 1 < way_.size() && to != middle && Says(i, to + 1, loose)) ++to;
                out.push_back(to);
            }
            if (out.size() <= most) return out;
        }
    }
    bool Says(std::size_t a, std::size_t b, float loose) const {
        for (std::size_t i = a + 1; i < b; ++i) {
            const Moment m = Between(way_[a], way_[b], way_[i].ms);
            if (Dist(m.pos, way_[i].pos) > 0.015 * loose || Turned(m.rot, way_[i].rot) > 0.05f * loose) return false;
        }
        return true;
    }
    std::deque<Moment> way_;
    double told_ms_ = -1e9, newest_ = 0, before_ = 0;      // when it was told, and the newest moment of that time and of the time before
};

inline bool FromBytes(const Bytes& b, FlightWire& w) {
    constexpr std::size_t head = sizeof(FlightWire) - FlightWire::kMoments * sizeof(PackedMoment);
    if (b.size() < head || b.size() > sizeof w) return false;
    std::memcpy(&w, b.data(), b.size());
    if (!w.count || w.count > FlightWire::kMoments || w.size() != b.size() || !std::isfinite(w.ms)) return false;
    return std::all_of(w.pos, w.pos + 3, [](i32 v) { return std::abs(static_cast<i64>(v)) <= 1'000'000'000; });
}

// The way of somebody else's piece, played a little behind him, as his body is: so there is always a next moment to go to.
class Way {
public:
    u16 area = 0;
    bool ended = false;

    void Add(const FlightWire& w) {
        area = w.area;
        ended |= w.ended != 0;
        for (int i = 0; i < w.count; ++i) {
            const PackedMoment& p = w.at[i];
            Moment m;
            m.ms = w.ms - p.before / 10.0;
            if (!at_.empty() && m.ms <= at_.back().ms + 0.5) continue;
            for (int k = 0; k < 3; ++k) { m.pos[k] = (w.pos[k] + p.off[k]) / 1000.0; m.vel[k] = p.vel[k] / 256.0f; m.spin[k] = p.spin[k] / 4.0f; }
            UnpackTurn(p.rot, m.rot);
            at_.push_back(m);
        }
    }
    bool empty() const { return at_.empty(); }
    const Moment& last() const { return at_.back(); }
    bool Over(double ms) const { return ended && !at_.empty() && ms >= at_.back().ms; }
    // Where it is at that time. False: nothing was heard so far ahead; the game's own physics do the rest.
    bool At(double ms, Moment& out) {
        if (at_.empty()) return false;
        while (at_.size() > 2 && at_[1].ms <= ms) at_.pop_front();
        const Moment &a = at_.front(), &b = at_.size() > 1 ? at_[1] : a;
        if (ms <= a.ms) { out = a; return true; }
        if (ms >= b.ms) { out = b; return ended || ms - b.ms < 1; }
        out = Between(a, b, ms);
        return true;
    }
private:
    std::deque<Moment> at_;
};

// When news stay out for a moment the piece flies on by itself. Back on the told way it glides there instead of jumping.
class Glide {
public:
    void Alone() { alone_ = true; }
    void Step(const double* shown, float dt, Moment& to) {       // shown: where the piece is seen now
        if (alone_) for (int i = 0; i < 3; ++i) off_[i] = Dist(shown, to.pos) < 5 ? shown[i] - to.pos[i] : 0;
        alone_ = false;
        const double left = std::exp(-8.0 * dt);
        for (int i = 0; i < 3; ++i) to.pos[i] += off_[i] *= left;
    }
    bool done() const { return !alone_ && std::hypot(off_[0], off_[1], off_[2]) < 0.01; }
private:
    double off_[3]{};
    bool alone_ = false;
};
// Where the physics body has to be so that the piece is at `to` after the step of `dt` seconds that comes next. `local`: the body as seen
// from the piece, a matrix of four rows.
inline void BodyBefore(const Moment& to, const float* local, float dt, double* pos, float* rot) {
    for (int k = 0; k < 3; ++k) {
        pos[k] = to.pos[k] - to.vel[k] * dt;
        for (int j = 0; j < 3; ++j) pos[k] += local[12 + j] * to.rot[j * 3 + k];
        for (int r = 0; r < 3; ++r) { rot[r * 3 + k] = 0; for (int j = 0; j < 3; ++j) rot[r * 3 + k] += local[r * 4 + j] * to.rot[j * 3 + k]; }
    }
}

// Has it come to rest? It must be still for a while: at the top of a throw straight up it is, too, for a moment.
class Rest {
public:
    bool Step(double ms, const Moment& m) {
        const float v = std::hypot(m.vel[0], m.vel[1], m.vel[2]), w = std::hypot(m.spin[0], m.spin[1], m.spin[2]);
        if (v > 0.08f || w > 0.3f || !since_) since_ = ms;
        return ms - since_ > 350;
    }
private:
    double since_ = 0;
};

// How far behind another player's pieces have to be shown here for the next news to come in time: how old they are when they come, and what lies between two.
class Lag {
public:
    void Heard(double late, double gap) {
        if (gap > 500) gap = 66;                   // it stood still, and there was nothing to tell
        const double want = std::clamp(late + gap + 15, 60.0, 400.0);
        ms_ += (want - ms_) * (want > ms_ ? 0.2 : 0.01);
    }
    double ms() const { return ms_; }
private:
    double ms_ = 100;
};
// A piece leaves the hand with the body, which may be shown less far behind. From there it falls back to where its news are sure to be in time, or it would fly on
// through whatever it hits. Little by little, whatever the two delays do: a jump in time is a jump on its way.
class Behind {
public:
    double Step(double ms, double body, double news) {
        const double passed = std::max(ms - at_, 0.0);
        by_ = at_ ? by_ + std::clamp(std::max(body, news) - by_, passed * -0.05, passed * 0.15) : body;
        at_ = ms;
        return by_;
    }
private:
    double by_ = 0, at_ = 0;
};

} // namespace st2::cargo
