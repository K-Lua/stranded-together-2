// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "players_pose.hpp"

#include <algorithm>

namespace st2::pose {

Quat FromMatrix(const float m[9]) {
    const float t = m[0] + m[4] + m[8];
    Quat q;
    if (t > 0) {
        const float s = std::sqrt(t + 1) * 2;
        q = {(m[7] - m[5]) / s, (m[2] - m[6]) / s, (m[3] - m[1]) / s, s / 4};
    } else if (m[0] > m[4] && m[0] > m[8]) {
        const float s = std::sqrt(1 + m[0] - m[4] - m[8]) * 2;
        q = {s / 4, (m[1] + m[3]) / s, (m[2] + m[6]) / s, (m[7] - m[5]) / s};
    } else if (m[4] > m[8]) {
        const float s = std::sqrt(1 + m[4] - m[0] - m[8]) * 2;
        q = {(m[1] + m[3]) / s, s / 4, (m[5] + m[7]) / s, (m[2] - m[6]) / s};
    } else {
        const float s = std::sqrt(1 + m[8] - m[0] - m[4]) * 2;
        q = {(m[2] + m[6]) / s, (m[5] + m[7]) / s, s / 4, (m[3] - m[1]) / s};
    }
    return Norm(q);
}
void ToMatrix(const Quat& q, float m[9]) {
    m[0] = 1 - 2 * (q.y * q.y + q.z * q.z); m[1] = 2 * (q.x * q.y - q.z * q.w); m[2] = 2 * (q.x * q.z + q.y * q.w);
    m[3] = 2 * (q.x * q.y + q.z * q.w); m[4] = 1 - 2 * (q.x * q.x + q.z * q.z); m[5] = 2 * (q.y * q.z - q.x * q.w);
    m[6] = 2 * (q.x * q.z - q.y * q.w); m[7] = 2 * (q.y * q.z + q.x * q.w); m[8] = 1 - 2 * (q.x * q.x + q.y * q.y);
}

namespace {
// The joint each one hangs on. The same for every body with the layout of kHumanLayout.
constexpr std::array<signed char, kJoints> kParent{
    -1, 0, 1, 2, 3, 4,  5, 6, 7, 8,  9, 10, 11, 9, 13, 14, 9, 16, 17, 9, 19, 20, 21, 9, 23, 24, 25,  9, 9, 9,  5, 30, 31, 32, 32, 32,
    5, 36, 37, 38,  39, 40, 41, 39, 43, 44, 39, 46, 47, 39, 49, 50, 51, 39, 53, 54, 55,  39, 39, 39,  5, 5, 5,
    1, 63, 64, 65, 65,  1, 68, 69, 70, 70,  1, 1, 1, 0, 0, 0, 0};
constexpr int kUpper[4] = {7, 37, 63, 68};                 // right arm, left arm, right leg, left leg; the next two joints follow

Vec operator+(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(const Vec& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec Cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(const Vec& a) { return std::sqrt(Dot(a, a)); }
Vec Unit(const Vec& a) { const float n = Length(a); return n > 1e-6f ? a * (1 / n) : Vec{0, 0, 1}; }
Quat About(const Vec& axis, float angle) { const Vec v = axis * std::sin(angle / 2); return {v.x, v.y, v.z, std::cos(angle / 2)}; }
Quat Turn(const Vec& from, const Vec& to) {                // the shortest way
    const Vec a = Unit(from), b = Unit(to), c = Cross(a, b);
    const float d = Dot(a, b);
    return d > -0.9999f ? Norm({c.x, c.y, c.z, 1 + d}) : About(Unit(Cross(a, std::fabs(a.x) < 0.9f ? Vec{1, 0, 0} : Vec{0, 1, 0})), 3.14159265f);
}
float Smooth(float from, float to, float v) { const float t = std::clamp((v - from) / (to - from), 0.f, 1.f); return t * t * (3 - 2 * t); }
// Every joint seen from the model's origin.
void Place(const Joint* local, std::array<Joint, kJoints>& at) {
    at[0] = {};
    for (std::size_t i = 1; i < kJoints; ++i) {
        const Joint& on = at[static_cast<std::size_t>(kParent[i])];
        at[i].pos = on.pos + Rotate(on.rot, local[i].pos);
        at[i].rot = Norm(Mul(on.rot, local[i].rot));
    }
}
}  // namespace

Fit::Fit(const Joint* sam, const Joint* body) {
    std::copy(sam, sam + kJoints, sam_.begin());
    std::copy(body, body + kJoints, body_.begin());
    for (std::size_t i = 1; i < 72; ++i) same_ &= Length(sam_[i].pos - body_[i].pos) < 0.001f;
    std::array<Joint, kJoints> at, his;
    Place(body, at);
    Place(sam, his);
    for (std::size_t i = 0; i < limbs_.size(); ++i) {
        const std::size_t u = static_cast<std::size_t>(kUpper[i]);
        // A knee bends about the axis from right to left. An elbow is bent a little at rest already.
        const Vec hinge = i < 2 ? Unit(Cross(at[u + 1].pos - at[u].pos, at[u + 2].pos - at[u + 1].pos)) : Vec{-1, 0, 0};
        limbs_[i] = {kUpper[i], Rotate(Inv(at[u].rot), hinge), Length(body[u + 1].pos), Length(body[u + 2].pos),
                     Length(sam[u + 1].pos) + Length(sam[u + 2].pos), Rotate(Inv(his[u + 2].rot), {0, 0, 1})};
    }
    sole_ = at[65].pos.z - his[65].pos.z;
}
// Bends and turns one limb until its end is there, as little as possible. The end keeps the rotation it is to have, seen from the model.
void Fit::Bend(const Limb& l, const Vec& to, float weight, const Quat& end, std::array<Joint, kJoints>& at, Joint* out) {
    const std::size_t u = static_cast<std::size_t>(l.upper);
    const Vec root = at[u].pos;
    const Vec goal = Blend(at[u + 2].pos, to, weight) - root;
    const float reach = std::clamp(Length(goal), std::fabs(l.a - l.b) + 0.02f, (l.a + l.b) * 0.998f);
    const Vec upper = at[u + 1].pos - root, lower = at[u + 2].pos - at[u + 1].pos;
    const Vec axis = Unit(Cross(upper, lower) * (1 / (l.a * l.b)) + Rotate(at[u].rot, l.hinge) * 0.05f);
    const auto bent = [&](float length) { return std::acos(std::clamp((length * length - l.a * l.a - l.b * l.b) / (2 * l.a * l.b), -1.f, 1.f)); };
    const Quat fold = About(axis, bent(reach) - bent(Length(upper + lower)));
    const Quat turn = Turn(upper + Rotate(fold, lower), goal);
    const Quat first = Norm(Mul(turn, at[u].rot)), second = Norm(Mul(turn, Mul(fold, at[u + 1].rot)));
    out[u].rot = Norm(Mul(Inv(at[static_cast<std::size_t>(kParent[u])].rot), first));
    out[u + 1].rot = Norm(Mul(Inv(first), second));
    out[u + 2].rot = Norm(Mul(Inv(second), end));
}
void Fit::Apply(const Pose& p, Joint* out) const {
    std::array<Joint, kJoints> sam;
    for (std::size_t i = 1; i < kJoints; ++i) {
        sam[i] = sam_[i];
        if (Sent(static_cast<int>(i))) sam[i].rot = p.rot[i];
        const Quat rot = Sent(static_cast<int>(i)) ? p.rot[i] : body_[i].rot;
        out[i] = body_[i];                                 // the body keeps its own proportions
        out[i].rot = rot;
    }
    sam[1].pos = out[1].pos = p.hips;
    for (std::size_t i = 0; i < kHands.size(); ++i) {
        if (!(p.hands >> i & 1)) continue;
        const std::size_t k = static_cast<std::size_t>(kHands[i]);
        out[k].rot = p.rot[k];
        out[k].pos = p.hand[i];
    }
    if (same_) return;
    std::array<Joint, kJoints> his, at;
    Place(sam.data(), his);
    // Upright the hips are as high as these legs reach, bent as far as Sam's. Who sits or lies has them where Sam has them.
    const int low = his[65].pos.z < his[70].pos.z ? 65 : 70;
    const auto sole = [&](std::size_t foot, const Limb& l) { return his[foot].pos + Rotate(his[foot].rot, l.up) * sole_; };
    const float ankle = his[static_cast<std::size_t>(low)].pos.z, height = (his[63].pos.z + his[68].pos.z) / 2 - ankle;
    const float legs = (limbs_[2].a + limbs_[2].b) / limbs_[2].sam;
    const Vec middle = Rotate(p.rot[1], (sam_[63].pos + sam_[68].pos) * 0.5f - (body_[63].pos + body_[68].pos) * 0.5f);   // the hip joints sit elsewhere on the hips
    const float upright = Smooth(0.55f, 0.9f, height / limbs_[2].sam);
    out[1].pos = p.hips + middle;
    out[1].pos.z += upright * ((low == 65 ? sole(65, limbs_[2]) : sole(70, limbs_[3])).z - ankle + height * (legs - 1));
    Place(out, at);
    for (std::size_t i = 0; i < limbs_.size(); ++i) {
        const std::size_t end = static_cast<std::size_t>(limbs_[i].upper) + 2;
        if (i >= 2) { Bend(limbs_[i], sole(end, limbs_[i]), 1, his[end].rot, at, out); continue; }
        // Hands that hang down hold nothing that stands in the world: the arm keeps its own length.
        Bend(limbs_[i], his[end].pos, Smooth(-0.1f, 0.05f, his[end].pos.z - his[1].pos.z), his[end].rot, at, out);
    }
}

Vec FromHead(const Joint* rest, const Vec& way) {
    std::array<Joint, kJoints> at;
    Place(rest, at);
    return Rotate(Inv(at[kHead].rot), way);
}
void RestHands(Joint* joints, const Joint* rest, float weight) {
    if (!(weight > 0)) return;
    std::array<Joint, kJoints> at;
    Place(joints, at);
    const Vec up{0, 0, 1};
    for (int side = 0; side < 2; ++side) {
        const std::size_t u = static_cast<std::size_t>(kUpper[side]), hip = static_cast<std::size_t>(kUpper[2 + side]), fingers = u + 3;
        const Vec inward = Unit(at[side ? 63 : 68].pos - at[hip].pos), thigh = at[hip + 1].pos - at[hip].pos;
        const Vec shoulder = at[u].pos, upper = at[u + 1].pos - shoulder, lower = at[u + 2].pos - at[u + 1].pos;
        const float a = Length(upper), b = Length(lower);
        if (!(a > 0.05f && b > 0.05f && Length(thigh) > 0.05f)) return;
        // The wrist over the thigh, the elbow out, back and a little down.
        const Vec way = at[hip].pos + thigh * 0.6f + up * 0.09f + inward * 0.03f - shoulder, to = Unit(way);
        const float reach = std::clamp(Length(way), std::fabs(a - b) + 0.02f, (a + b) * 0.98f);
        const Vec back = Unit(Cross(up, inward)) * (side ? -1.f : 1.f), pole = inward * -0.7f + back * 0.5f + up * -0.2f;
        const float along = (a * a - b * b + reach * reach) / (2 * reach);
        const Vec elbow = to * along + Unit(pole - to * Dot(pole, to)) * std::sqrt(std::max(0.f, a * a - along * along));
        const Vec bend = Cross(upper, lower), bent = Cross(elbow, to * reach - elbow);
        // The upper arm turns with the plane the arm bends in. The forearm starts from rest: what was rolled before is not rolled once more.
        const Quat turn = Turn(upper, elbow);
        const Vec plane = Rotate(turn, bend), axis = Unit(elbow);
        const Quat first = Norm(Mul(Length(bend) > 1e-4f ? About(axis, std::atan2(Dot(axis, Cross(plane, bent)), Dot(plane, bent))) : Quat{}, Mul(turn, at[u].rot)));
        const Quat straight = Mul(first, rest[u + 1].rot);
        Quat second = Norm(Mul(Turn(Rotate(straight, joints[u + 2].pos), to * reach - elbow), straight));
        // The hand lies on the thigh: the fingers along it, the thumb to the inside, which has the palm down.
        const Vec middle = Unit(rest[fingers + 6].pos), across = rest[fingers + 3].pos - rest[fingers + 13].pos;
        const Vec thumb = across * (Dot(across, rest[fingers].pos) < 0 ? -1.f : 1.f);
        const Vec ahead = Unit(Unit(thigh) + inward * 0.25f + up * -0.1f);
        const Quat aim = Turn(middle, ahead);
        const Vec side_is = Rotate(aim, thumb), side_be = inward - ahead * Dot(inward, ahead);
        const Quat hand = Norm(Mul(About(ahead, std::atan2(Dot(ahead, Cross(side_is, side_be)), Dot(side_is, side_be))), aim));
        // Most of the hand's roll belongs to the forearm, or the wrist is wrung out.
        const Quat off = Mul(Mul(Inv(second), hand), Inv(rest[u + 2].rot));
        const Vec bone = Unit(joints[u + 2].pos);
        const float roll = 2 * std::atan2(off.x * bone.x + off.y * bone.y + off.z * bone.z, off.w);
        second = Norm(Mul(second, About(bone, std::remainder(roll, 6.2831853f) * 0.7f)));
        joints[u].rot = Blend(joints[u].rot, Norm(Mul(Inv(at[static_cast<std::size_t>(kParent[u])].rot), first)), weight);
        joints[u + 1].rot = Blend(joints[u + 1].rot, Norm(Mul(Inv(first), second)), weight);
        joints[u + 2].rot = Blend(joints[u + 2].rot, Norm(Mul(Inv(second), hand)), weight);
        for (std::size_t i = fingers; i < fingers + 17; ++i) joints[i].rot = Blend(joints[i].rot, rest[i].rot, weight);
    }
}

void Pack(const Quat& in, u8 out[6]) {
    const Quat q = Norm(in);
    const float v[4] = {q.x, q.y, q.z, q.w};
    int big = 0;
    for (int i = 1; i < 4; ++i) if (std::fabs(v[i]) > std::fabs(v[big])) big = i;
    const float sign = v[big] < 0 ? -1.f : 1.f;
    u64 bits = static_cast<u64>(big);
    for (int i = 0, shift = 2; i < 4; ++i) {
        if (i == big) continue;
        const float x = std::clamp(v[i] * sign * 1.41421356f, -1.f, 1.f);
        bits |= static_cast<u64>(std::lround((x + 1) * 0.5f * 32767)) << shift;
        shift += 15;
    }
    for (int i = 0; i < 6; ++i) out[i] = static_cast<u8>(bits >> i * 8);
}
Quat Unpack(const u8 in[6]) {
    u64 bits = 0;
    for (int i = 0; i < 6; ++i) bits |= static_cast<u64>(in[i]) << i * 8;
    const int big = static_cast<int>(bits & 3);
    float v[4], sum = 0;
    for (int i = 0, shift = 2; i < 4; ++i) {
        if (i == big) continue;
        v[i] = (static_cast<float>(bits >> shift & 0x7FFF) / 32767 * 2 - 1) / 1.41421356f;
        sum += v[i] * v[i];
        shift += 15;
    }
    v[big] = std::sqrt(std::max(0.f, 1 - sum));
    return Norm({v[0], v[1], v[2], v[3]});
}
void Write(Writer& w, const Pose& p) {
    const auto mm = [](float m) { return static_cast<i16>(std::clamp(std::lround(m * 4000), -32767l, 32767l)); };   // a quarter of a millimetre
    w.U16(static_cast<u16>(mm(p.hips.x))); w.U16(static_cast<u16>(mm(p.hips.y))); w.U16(static_cast<u16>(mm(p.hips.z)));
    for (int j = 0; j < kJoints; ++j) {
        if (!Sent(j)) continue;
        u8 b[6];
        Pack(p.rot[static_cast<std::size_t>(j)], b);
        w.Raw(b, 6);
    }
    w.U8(p.hands);
    for (std::size_t i = 0; i < kHands.size(); ++i) {
        if (!(p.hands >> i & 1)) continue;
        u8 b[6];
        Pack(p.rot[static_cast<std::size_t>(kHands[i])], b);
        w.Raw(b, 6);
        for (float v : {p.hand[i].x, p.hand[i].y, p.hand[i].z}) w.U16(static_cast<u16>(mm(v)));
    }
}
bool Read(Reader& r, Pose& p) {
    p.hips = {static_cast<float>(r.Pod<i16>()) / 4000, static_cast<float>(r.Pod<i16>()) / 4000, 0};
    p.hips.z = static_cast<float>(r.Pod<i16>()) / 4000;
    for (int j = 0; j < kJoints; ++j) {
        if (!Sent(j)) continue;
        const u8* b = r.Take(6);
        if (!b) return false;
        p.rot[static_cast<std::size_t>(j)] = Unpack(b);
    }
    p.hands = r.U8();
    for (std::size_t i = 0; i < kHands.size(); ++i) {
        if (!(p.hands >> i & 1)) continue;
        const u8* b = r.Take(6);
        if (!b) return false;
        p.rot[static_cast<std::size_t>(kHands[i])] = Unpack(b);
        for (float* v : {&p.hand[i].x, &p.hand[i].y, &p.hand[i].z}) *v = static_cast<float>(r.Pod<i16>()) / 4000;
    }
    return r.ok();
}

bool Differ(const Joint& a, const Joint& b, float cosine, float metres) {
    const float d = a.rot.x * b.rot.x + a.rot.y * b.rot.y + a.rot.z * b.rot.z + a.rot.w * b.rot.w;
    return !(std::fabs(d) >= cosine) || !(std::hypot(a.pos.x - b.pos.x, a.pos.y - b.pos.y, a.pos.z - b.pos.z) <= metres);
}
std::vector<Bytes> Write(const std::vector<std::pair<u8, const PiecePose*>>& pieces) {
    constexpr std::size_t kField = 900, kPiece = 4, kEntry = 7;
    std::vector<Bytes> fields;
    for (const auto& [piece, p] : pieces) {
        const std::size_t all = p->rot.size() + p->pos.size();
        for (std::size_t at = 0; at < all;) {
            if (fields.empty() || fields.back().size() + kPiece + kEntry > kField) fields.emplace_back();
            Writer w(fields.back());
            const std::size_t end = std::min({all, at + (kField - fields.back().size() - kPiece) / kEntry, at + 255});
            const std::size_t rots = std::max(at, std::min(end, p->rot.size())) - at;
            w.U8(piece); w.U8(p->joints); w.U8(static_cast<u8>(rots)); w.U8(static_cast<u8>(end - at - rots));
            for (; at < end; ++at) {
                if (at < p->rot.size()) {
                    u8 q[6];
                    Pack(p->rot[at].is, q);
                    w.U8(p->rot[at].joint);
                    w.Raw(q, 6);
                    continue;
                }
                const auto& [joint, v] = p->pos[at - p->rot.size()];
                w.U8(joint);
                for (float m : {v.x, v.y, v.z}) w.U16(static_cast<u16>(static_cast<i16>(std::clamp(std::lround(m * 4000), -32767l, 32767l))));
            }
        }
    }
    return fields;
}
bool Read(const Bytes& field, u8 piece, PiecePose& p) {
    Reader r(field);
    while (r.ok() && !r.done()) {
        const bool mine = r.U8() == piece;
        const u8 joints = r.U8();
        const unsigned rots = r.U8(), places = r.U8();
        // Another count than before: that was another piece. What was said of its joints may lie beyond the end of this one.
        if (mine && p.joints != joints) { p.rot.clear(); p.pos.clear(); p.joints = joints; }
        for (unsigned i = 0; i < rots && r.ok(); ++i) {
            const u8 joint = r.U8();
            if (const u8* q = r.Take(6); q && mine && joint < joints) p.rot.push_back({joint, Unpack(q)});
        }
        for (unsigned i = 0; i < places && r.ok(); ++i) {
            const u8 joint = r.U8();
            Vec v;
            for (float* m : {&v.x, &v.y, &v.z}) *m = static_cast<float>(r.Pod<i16>()) / 4000;
            if (r.ok() && mine && joint < joints) p.pos.push_back({joint, v});
        }
    }
    return r.done();
}
void OnJoint(const float* m, const double* pos, const float* r, double* out, float* axes) {
    for (int i = 0; i < 3; ++i) {
        out[i] = pos[i];
        for (int k = 0; k < 3; ++k) out[i] += m[4 * k + 3] * r[3 * k + i];
        for (int a = 0; a < 3; ++a) axes[3 * a + i] = m[a] * r[i] + m[4 + a] * r[3 + i] + m[8 + a] * r[6 + i];
    }
}
} // namespace st2::pose
