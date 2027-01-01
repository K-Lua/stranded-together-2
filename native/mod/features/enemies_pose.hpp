// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The pose of an enemy on the way to the other games: small, because there may be many of them. tests/enemies_tests.cpp.
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "../../core/bytes.hpp"
#include "players_pose.hpp"

namespace st2::npc {
using pose::Joint;
using pose::Quat;
using pose::Vec;

// Joints of a human that make up how he stands, walks, aims and falls. The fingers stay as his own game's animation has them.
inline constexpr std::array<u16, 24> kHumanTurns{1, 2, 3, 4, 5, 6, 7, 8, 9, 30, 31, 32, 36, 37, 38, 39, 63, 64, 65, 66, 68, 69, 70, 71};
inline constexpr std::size_t kMostBody = 880;   // bytes: it has to fit one field
// A boss has more joints than one field holds once they all move (a catcher with tentacles has 187). He is told in parts of so many joints
// that a part always fits, each with a field and a time of its own.
inline constexpr u16 kPartJoints = 80;
inline constexpr u8 kParts = 8, kWhole = 0xFF;

struct BodyPose {
    template <class T> struct At { u16 joint; T is; };
    bool human = false;      // the skeleton of 80 joints all humans share: then what is not told stays as it is, else it is at rest
    u16 joints = 0;          // of the skeleton: another number is another body
    u8 part = kWhole;        // which part of it this is
    bool cut = false;        // not all of it fitted. What is missing would be shown at rest, tentacles stretched out to their full length
    u16 From() const { return part == kWhole ? 0 : static_cast<u16>(part * kPartJoints); }
    u16 To() const { return part == kWhole ? joints : static_cast<u16>(std::min<int>(joints, (part + 1) * kPartJoints)); }
    std::vector<At<Quat>> rot;   // by joint, rising; both
    std::vector<At<Vec>> pos;
};

// 32 bits for a rotation: a tenth of a degree, a few millimetres at the end of an arm.
inline u32 Pack32(const Quat& in) {
    const Quat q = pose::Norm(in);
    const float v[4] = {q.x, q.y, q.z, q.w};
    u32 big = 0;
    for (u32 i = 1; i < 4; ++i) if (std::fabs(v[i]) > std::fabs(v[big])) big = i;
    const float sign = v[big] < 0 ? -1.f : 1.f;
    u32 bits = big;
    for (u32 i = 0, shift = 2; i < 4; ++i) if (i != big) {
        bits |= static_cast<u32>(std::lround((std::clamp(v[i] * sign * 1.41421356f, -1.f, 1.f) + 1) * 0.5f * 1022)) << shift;   // even: so there is an exact 0
        shift += 10;
    }
    return bits;
}
inline Quat Unpack32(u32 bits) {
    const u32 big = bits & 3;
    float v[4], sum = 0;
    for (u32 i = 0, shift = 2; i < 4; ++i) if (i != big) {
        v[i] = (static_cast<float>(bits >> shift & 1023) / 1022 * 2 - 1) / 1.41421356f;
        sum += v[i] * v[i];
        shift += 10;
    }
    v[big] = std::sqrt(std::max(0.f, 1 - sum));
    return pose::Norm({v[0], v[1], v[2], v[3]});
}

// In how many parts a body goes. 0: whole.
inline u8 PartsOf(u16 joints, bool human) { return human || joints <= kPartJoints || joints > kPartJoints * kParts ? 0 : static_cast<u8>((joints + kPartJoints - 1) / kPartJoints); }
inline std::size_t BodyBytes(u16 joints, std::size_t rot, std::size_t pos) { return 8 + 2 * ((joints + 7u) / 8) + rot * 4 + pos * 6; }

// What is worth telling of these joints.
inline BodyPose TakeBody(const Joint* now, const Joint* rest, u16 joints, bool human, u8 part = kWhole) {
    BodyPose p;
    p.human = human;
    p.joints = joints;
    p.part = part;
    if (human) {
        for (const u16 j : kHumanTurns) p.rot.push_back({j, now[j].rot});
        p.pos.push_back({1, now[1].pos});
        for (const int k : pose::kHands) if (pose::Differ(now[k], rest[k])) {   // what is held hangs on these
            const u16 j = static_cast<u16>(k);
            p.rot.push_back({j, now[j].rot});
            p.pos.push_back({j, now[j].pos});
        }
        std::sort(p.rot.begin(), p.rot.end(), [](const auto& a, const auto& b) { return a.joint < b.joint; });
        return p;
    }
    const u16 to = p.To(), count = static_cast<u16>(to - p.From());
    for (u16 j = p.From(); j < to; ++j) {
        if (BodyBytes(count, p.rot.size(), p.pos.size()) + 10 > kMostBody) { p.cut = true; break; }
        if (pose::Differ(now[j], rest[j], 0.99999f, 1e6f)) p.rot.push_back({j, now[j].rot});
        if (pose::Differ(now[j], rest[j], -1, 0.004f)) p.pos.push_back({j, now[j].pos});
    }
    return p;
}

// Has it moved enough since that was told?
inline bool Moved(const BodyPose& a, const BodyPose& b) {
    if (a.human != b.human || a.joints != b.joints || a.part != b.part || a.rot.size() != b.rot.size() || a.pos.size() != b.pos.size()) return true;
    for (std::size_t i = 0; i < a.rot.size(); ++i) {
        const Quat &x = a.rot[i].is, &y = b.rot[i].is;
        if (a.rot[i].joint != b.rot[i].joint || std::fabs(x.x * y.x + x.y * y.y + x.z * y.z + x.w * y.w) < 0.99990f) return true;   // 1.6 degrees
    }
    for (std::size_t i = 0; i < a.pos.size(); ++i) {
        const Vec &x = a.pos[i].is, &y = b.pos[i].is;
        if (a.pos[i].joint != b.pos[i].joint || std::fabs(x.x - y.x) + std::fabs(x.y - y.y) + std::fabs(x.z - y.z) > 0.01f) return true;
    }
    return false;
}

inline BodyPose MixBody(const BodyPose& a, const BodyPose& b, float k) {
    if (a.human != b.human || a.joints != b.joints || a.part != b.part) return b;
    BodyPose p = b;
    const auto mix = [k](const auto& from, auto& to) {
        auto f = from.begin();
        for (auto& t : to) {
            while (f != from.end() && f->joint < t.joint) ++f;
            if (f != from.end() && f->joint == t.joint) t.is = pose::Blend(f->is, t.is, k);
        }
    };
    mix(a.rot, p.rot);
    mix(a.pos, p.pos);
    return p;
}

// Onto the joints as the game animated them. weight: 1 all of it, 0 nothing.
inline void PutBody(const BodyPose& p, Joint* j, const Joint* rest, float weight) {
    if (!p.human) {
        auto r = p.rot.begin();
        auto v = p.pos.begin();
        for (u16 i = p.From(); i < p.To(); ++i) {
            const bool turned = r != p.rot.end() && r->joint == i, moved = v != p.pos.end() && v->joint == i;
            j[i].rot = pose::Blend(j[i].rot, turned ? r->is : rest[i].rot, weight);
            j[i].pos = pose::Blend(j[i].pos, moved ? v->is : rest[i].pos, weight);
            if (turned) ++r;
            if (moved) ++v;
        }
        return;
    }
    for (const auto& [i, q] : p.rot) j[i].rot = pose::Blend(j[i].rot, q, weight);
    for (const auto& [i, v] : p.pos) j[i].pos = pose::Blend(j[i].pos, v, weight);
}

inline void WriteBody(Writer& w, const BodyPose& p) {
    const auto place = [&w, &p](const Vec& v) {                 // humans: a quarter of a millimetre, up to 8 m. Others may be large
        for (const float m : {v.x, v.y, v.z}) w.U16(static_cast<u16>(static_cast<i16>(std::clamp(std::lround(m * (p.human ? 4000 : 1000)), -32767l, 32767l))));
    };
    w.U8(p.human ? 1 : p.part == kWhole ? 0 : 2);
    w.U16(p.joints);
    if (!p.human && p.part != kWhole) w.U8(p.part);
    if (p.human) {
        u8 hands = 0;
        for (const auto& [j, v] : p.pos) for (std::size_t i = 0; i < pose::kHands.size(); ++i) if (pose::kHands[i] == j) hands |= static_cast<u8>(1u << i);
        w.U8(hands);
    } else {
        const auto mask = [&](const auto& list) {
            Bytes m((p.To() - p.From() + 7u) / 8);
            for (const auto& x : list) m[(x.joint - p.From()) / 8u] |= static_cast<u8>(1u << (x.joint - p.From()) % 8);
            w.Raw(m.data(), m.size());
        };
        mask(p.rot);
        mask(p.pos);
    }
    for (const auto& x : p.rot) w.U32(Pack32(x.is));
    for (const auto& x : p.pos) place(x.is);
}
inline bool ReadBody(Reader& r, BodyPose& p) {
    p = {};
    const u8 kind = r.U8();
    p.human = kind == 1;
    p.joints = r.U16();
    if (kind == 2) p.part = r.U8();
    if (!r.ok() || kind > 2 || !p.joints || p.joints > 2048 || (p.human && p.joints != pose::kJoints)) return false;
    if (kind == 2 && p.part >= PartsOf(p.joints, false)) return false;
    if (p.human) {
        const u8 hands = r.U8();
        const auto held = [hands](u16 j) { for (std::size_t i = 0; i < pose::kHands.size(); ++i) if (pose::kHands[i] == j) return (hands >> i & 1) != 0; return false; };
        for (u16 j = 1; j < p.joints; ++j) {
            const bool h = held(j);
            if (h || std::find(kHumanTurns.begin(), kHumanTurns.end(), j) != kHumanTurns.end()) p.rot.push_back({j, {}});
            if (h || j == 1) p.pos.push_back({j, {}});
        }
    } else {
        const auto mask = [&](auto& list) {
            const u16 from = p.From(), count = static_cast<u16>(p.To() - from);
            const u8* m = r.Take((count + 7u) / 8);
            for (u16 j = 0; m && j < count; ++j) if (m[j / 8u] >> j % 8 & 1) list.push_back({static_cast<u16>(from + j), {}});
        };
        mask(p.rot);
        mask(p.pos);
        p.cut = BodyBytes(static_cast<u16>(p.To() - p.From()), p.rot.size(), p.pos.size()) + 10 > kMostBody;   // it was full
    }
    for (auto& x : p.rot) x.is = Unpack32(r.U32());
    const float unit = p.human ? 4000.f : 1000.f;
    for (auto& x : p.pos) for (float* m : {&x.is.x, &x.is.y, &x.is.z}) *m = static_cast<float>(r.Pod<i16>()) / unit;
    return r.done();
}

// The last few things told of something that moves, each with its time: what is shown lies between two of them.
template <class T> class Trail {
public:
    static constexpr double kPause = 400, kStep = 100;
    void Clear() { n_ = 0; }
    bool empty() const { return !n_; }
    const T& last() const { return v_[n_ - 1].is; }
    double last_ms() const { return v_[n_ - 1].ms; }
    void Push(double ms, T is) {
        if (n_ && ms <= last_ms()) n_ = 0;                       // another clock: somebody else tells of it now
        // It stood still, about which nothing is sent: the way to here began just now, not back then.
        if (n_ && ms - last_ms() > kPause) { v_[0] = {ms - kStep, std::move(v_[n_ - 1].is)}; n_ = 1; }
        if (n_ == v_.size()) { std::move(v_.begin() + 1, v_.end(), v_.begin()); --n_; }
        v_[n_++] = {ms, std::move(is)};
    }
    // The two that hold this moment, and how far it is from the first to the second.
    double Around(double at, const T*& a, const T*& b) const {
        a = b = &v_[0].is;
        for (std::size_t i = 1; i < n_; ++i) {
            a = b;
            b = &v_[i].is;
            if (at < v_[i].ms) return std::clamp((at - v_[i - 1].ms) / (v_[i].ms - v_[i - 1].ms), 0.0, 1.0);
        }
        return 1;
    }
private:
    struct One { double ms = 0; T is; };
    std::array<One, 4> v_;
    std::size_t n_ = 0;
};

} // namespace st2::npc
