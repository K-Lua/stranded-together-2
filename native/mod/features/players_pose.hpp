// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A human's pose: read from the local Sam, written into the bodies of the others. All human characters of DS2 share one skeleton of
// 80 joints, so a joint is a number and no names are matched.
#include <array>
#include <cmath>
#include <vector>

#include "../common.hpp"

namespace st2::pose {

inline constexpr int kJoints = 80, kSpineEnd = 5, kHead = 32;
inline constexpr u32 kHumanLayout = 0x449C2F83;

struct Quat { float x = 0, y = 0, z = 0, w = 1; };
struct Vec { float x = 0, y = 0, z = 0; };
struct Joint { Quat rot; Vec pos; float pad = 0; Vec scale{1, 1, 1}; float pad2 = 1; };   // as in the game's memory
static_assert(sizeof(Joint) == 0x30);

inline Quat Mul(const Quat& a, const Quat& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat Inv(const Quat& q) { return {-q.x, -q.y, -q.z, q.w}; }
inline Quat Norm(const Quat& q) {
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return n > 1e-6f ? Quat{q.x / n, q.y / n, q.z / n, q.w / n} : Quat{};
}
inline Quat Blend(const Quat& a, const Quat& b, float t) {
    const float s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -t : t, r = 1 - t;
    return Norm({a.x * r + b.x * s, a.y * r + b.y * s, a.z * r + b.z * s, a.w * r + b.w * s});
}
inline Vec Blend(const Vec& a, const Vec& b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }
inline Vec Rotate(const Quat& q, const Vec& v) {
    const Quat r = Mul(Mul(q, {v.x, v.y, v.z, 0}), Inv(q));
    return {r.x, r.y, r.z};
}
// Where a joint is, seen from the model's origin. Only for joints up to which each hangs on the one before: the spine, and the headpieces
// that have nothing but root, spine, neck and head.
inline Joint Chain(const Joint* joints, int last) {
    Joint at;
    for (int i = 0; i <= last; ++i) {
        const Vec way = Rotate(at.rot, joints[i].pos);
        at.pos = {at.pos.x + way.x, at.pos.y + way.y, at.pos.z + way.z};
        at.rot = Norm(Mul(at.rot, joints[i].rot));
    }
    return at;
}
Quat FromMatrix(const float m[9]);
void ToMatrix(const Quat& q, float m[9]);

// The attachment points at the end of limbs rest on their parents and are not sent, but for those of the hands, below.
constexpr bool Sent(int j) { return !((j >= 27 && j <= 29) || (j >= 33 && j <= 35) || (j >= 57 && j <= 62) || j == 67 || j >= 72) && j != 0; }

// What is held hangs on these, three for each hand. The game moves them about: a big weapon lies a foot away from where they rest.
inline constexpr std::array<int, 6> kHands{27, 28, 29, 57, 58, 59};

struct Pose {
    std::array<Quat, kJoints> rot{};
    Vec hips{0, 0, 1};
    std::array<Vec, kHands.size()> hand{};   // their places; the rotations are in rot
    u8 hands = 0;                            // which of them are not at rest: only those are sent
};

// Sam's pose on another body. Copied as it is, it leaves shorter legs in the ground and longer arms beside what they hold: the feet go
// where Sam's feet are and the hands to what Sam has in his hands, whatever the length of the limbs in between.
class Fit {
public:
    Fit(const Joint* sam, const Joint* body);              // the rest poses of both
    void Apply(const Pose& p, Joint* out) const;           // all joints but the root
    bool Same() const { return same_; }                    // nothing to fit
private:
    struct Limb { int upper; Vec hinge; float a, b, sam; Vec up; };   // its first joint, the axis it bends about, its lengths, Sam's length, foot: which way is up
    static void Bend(const Limb& l, const Vec& to, float weight, const Quat& hand, std::array<Joint, kJoints>& at, Joint* out);
    std::array<Joint, kJoints> sam_, body_;
    std::array<Limb, 4> limbs_;                            // arms, legs
    float sole_ = 0;                                       // how much higher than Sam's this ankle is
    bool same_ = true;
};

// A way in the model (right, forward, up) when the head is upright, seen from the head joint. Any joints in between are left as they are.
Vec FromHead(const Joint* rest, const Vec& way);

// The hands of one who sits, out of the air and onto the thighs: as far as weight says, from 0 to 1. The rest pose gives them open fingers.
void RestHands(Joint* joints, const Joint* rest, float weight);

// Where a joint is in the world. joint: its model matrix, 3 rows of 4; pos and axes: the entity's place and its right, forward and up.
void OnJoint(const float* joint, const double* pos, const float* axes, double* out_pos, float* out_axes);

// 48 bits per rotation: the largest part is left out and found again from the length.
void Pack(const Quat& q, u8 out[6]);
Quat Unpack(const u8 in[6]);
void Write(Writer& w, const Pose& p);
bool Read(Reader& r, Pose& p);

// The pose of a worn thing with joints of its own (backpack, Odradek): only what is not at rest.
struct PiecePose {
    template <class T> struct At { u8 joint; T is; };
    u8 joints = 0;                           // how many the piece has; another number is another piece
    std::vector<At<Quat>> rot;
    std::vector<At<Vec>> pos;
    bool empty() const { return rot.empty() && pos.empty(); }
};
bool Differ(const Joint& a, const Joint& b, float cosine = 0.99999f, float metres = 0.002f);   // of half the angle; as given: half a degree
// Joins the poses of all pieces, by their numbers, into as few fields as it takes. Read adds what a field has about one piece to what is
// there already; false: the field is not one of ours.
std::vector<Bytes> Write(const std::vector<std::pair<u8, const PiecePose*>>& pieces);
bool Read(const Bytes& field, u8 piece, PiecePose& p);

} // namespace st2::pose
