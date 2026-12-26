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
        if (mine) p.joints = joints;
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
} // namespace st2::pose
