// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What weather, structures and vehicles share.
#include <cmath>

#include "../feature.hpp"
#include "../hook.hpp"
#include "../json.hpp"

namespace st2::shared_world {

inline u64 Hash(const void* p, std::size_t n, u64 h = 0xcbf29ce484222325ull) {
    for (const u8* b = static_cast<const u8*>(p); n--; ++b) h = (h ^ *b) * 0x100000001b3ull;
    return h;
}
inline std::string Hex(u64 v) { return Fmt("\"%016llx\"", static_cast<unsigned long long>(v)); }

// One of the game's slim locks, held for a scope.
class Srw {
public:
    Srw(void* p, bool exclusive) : l_(static_cast<PSRWLOCK>(p)), x_(exclusive) { x_ ? AcquireSRWLockExclusive(l_) : AcquireSRWLockShared(l_); }
    ~Srw() { x_ ? ReleaseSRWLockExclusive(l_) : ReleaseSRWLockShared(l_); }
    Srw(const Srw&) = delete;
private:
    PSRWLOCK l_;
    bool x_;
};

// A clock of the game as "value at a session time, and its speed": sent only when the prediction no longer holds.
#pragma pack(push, 1)
struct ClockWire {
    double v = 0, ms = 0;
    float rate = 0;        // per second
    double At(double now) const { return v + rate * (now - ms) / 1000; }
};
#pragma pack(pop)
class ClockSource {
public:
    void Reset() { have_ = false; }
    // Nothing is known of it for now: it stands where it was. True: that has to be sent.
    bool Stop(double now) {
        if (!have_ || wire.rate == 0) return false;
        wire = {wire.At(now), now, 0};
        return true;
    }
    // True: `wire` is new and has to be sent.
    bool Sample(double v, double now, double eps, double max_rate) {
        if (!have_) { have_ = true; from_v_ = v; from_ms_ = now; wire = {v, now, wire.rate}; return true; }
        bool turned = false;
        if (now - from_ms_ >= 1000) {
            const double r = (v - from_v_) / (now - from_ms_) * 1000;
            if (r >= 0 && r <= max_rate) rate_ = static_cast<float>(r);   // otherwise a jump, which says nothing about the speed
            turned = std::fabs(rate_ - wire.rate) > 0.25f * std::max(rate_, wire.rate);   // it stopped, or runs on: worth a word at once
            from_v_ = v;
            from_ms_ = now;
        }
        if (!turned && std::fabs(wire.At(now) - v) <= eps) return false;
        wire = {v, now, rate_};
        return true;
    }
    ClockWire wire;
private:
    bool have_ = false;
    double from_v_ = 0, from_ms_ = 0;
    float rate_ = 0;
};

inline bool PresenceOf(PlayerId p, PresenceWire& w) {
    session::Update u;
    if (!session::Get(MakeKey(kPresence, MadeId(p, 0)), u) || u.data.empty() || u.data[0].size() != sizeof w) return false;
    std::memcpy(&w, u.data[0].data(), sizeof w);
    return true;
}
// In a world of the session, and the line to it stands. Whose line is down keeps the place and all objects for minutes.
inline bool Present(PlayerId p) {
    session::Update u;
    PresenceWire w;
    return session::Get(MakeKey(kPlayers, p), u) && u.data.size() > kPfState && !u.data[kPfState].empty() && u.data[kPfState][0] == static_cast<u8>(PlayerState::here) &&
           PresenceOf(p, w) && (w.flags & 1);
}
template <class T> bool Load(const Bytes& b, T& out) {
    if (b.size() != sizeof out) return false;
    std::memcpy(&out, b.data(), sizeof out);
    return true;
}
inline double Dist(const double* a, const double* b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

} // namespace st2::shared_world

namespace st2 { u8* VehicleOf(PlayerId driver); }   // this game's copy of what that player drives, or nullptr. Game thread, any order
