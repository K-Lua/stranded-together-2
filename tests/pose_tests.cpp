// The pose of a player on the wire: what comes out is what went in, for every rotation.
#include <cmath>
#include <random>

#include "check.hpp"
#include "mod/features/players_pose.hpp"
#include "mod/features/players_solid.hpp"

using namespace st2;
using pose::Quat;

static float Angle(const Quat& a, const Quat& b) {   // degrees between two rotations; q and -q are the same one
    const Quat d = pose::Mul(pose::Inv(a), b);
    return 2 * std::atan2(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), std::fabs(d.w)) * 57.2957795f;
}
// The rest pose of a headpiece as the game's data has it: the head ends up 1.6 m above the ground although every step goes along y.
static void Spine() {
    pose::Joint j[9];
    j[1].rot = {0, 0.70710677f, 0.70710677f, 0};
    j[1].pos = {0, 0, 1};
    const float y[] = {0.03f, 0.07f, 0.07f, 0.07f, 0.215f, 0.0697f, 0.07544f}, z[] = {0, 0, 0, 0, -0.03881f, 0.02265f, 0.02451f};
    for (int i = 0; i < 7; ++i) j[i + 2].pos = {0, y[i], z[i]};
    const pose::Joint head = pose::Chain(j, 8);
    CHECK(std::fabs(head.pos.x) < 1e-4f && std::fabs(head.pos.y - 0.00835f) < 1e-4f && std::fabs(head.pos.z - 1.60014f) < 1e-4f);
    CHECK(Angle(head.rot, j[1].rot) < 0.01f);
    CHECK(pose::Chain(j, 0).pos.z == 0);
}

// A backpack has more joints than fit one field, and small things share one: what comes out is what went in.
static void Piece() {
    pose::PiecePose big, small, r, q, none;
    big.joints = 187;
    for (int i = 0; i < 187; ++i) {
        const auto k = static_cast<u8>(i);
        big.rot.push_back({k, pose::Norm({0.01f * static_cast<float>(i), 0.3f, -0.2f, 0.9f})});
        if (i % 3 == 0) big.pos.push_back({k, {0.001f * static_cast<float>(i), -0.135f, 0}});
    }
    small.joints = 4;
    small.pos.push_back({3, {0, 1, 0}});
    const auto fields = pose::Write({{u8{2}, &small}, {u8{7}, &big}, {u8{9}, &small}});
    CHECK(fields.size() == 2);
    for (const Bytes& b : fields) {
        CHECK(b.size() <= 900 && pose::Read(b, 7, r) && pose::Read(b, 9, q) && pose::Read(b, 8, none));
        CHECK(!pose::Read(Bytes(b.begin(), b.end() - 1), 8, none));
    }
    CHECK(none.empty() && q.joints == 4 && q.rot.empty() && q.pos.size() == 1 && q.pos[0].joint == 3 && q.pos[0].is.y == 1);
    CHECK(r.joints == 187 && r.rot.size() == big.rot.size() && r.pos.size() == big.pos.size());
    for (std::size_t i = 0; i < r.rot.size() && i < big.rot.size(); ++i) CHECK(r.rot[i].joint == big.rot[i].joint && Angle(r.rot[i].is, big.rot[i].is) < 0.02f);
    for (std::size_t i = 0; i < r.pos.size() && i < big.pos.size(); ++i) CHECK(r.pos[i].joint == big.pos[i].joint && std::fabs(r.pos[i].is.x - big.pos[i].is.x) < 0.0002f);
    CHECK(pose::Write({}).empty());
}

// Another player's body is solid only while it cannot hold or push the local one.
static void Solid() {
    using namespace solid;
    const auto stand = [](Rule& r, u64& now, double side, u64 ms, Look l = {.fit = true}) {
        l.side = side;
        bool on = false;
        for (const u64 end = now + ms; now < end; now += 16) on = r.Step(now, l);
        return on;
    };
    u64 now = 1000;
    Rule r;
    CHECK(!stand(r, now, 0, 5000));              // a guest arrives on the very spot of the host
    CHECK(!stand(r, now, 0.9, 5000));            // out of him, but still touching
    CHECK(stand(r, now, 1.3, 1000));             // apart: solid
    CHECK(stand(r, now, 0.8, 1000));             // walked against: it holds
    CHECK(!stand(r, now, 0.8, 1000));            // leaned on for longer, a doorway or a ladder: it gives way
    CHECK(!stand(r, now, 0.3, 2000) && !stand(r, now, 1.0, 1000) && stand(r, now, 1.3, 100));   // through, and solid again behind him
    CHECK(stand(r, now, 0.8, 1400) && stand(r, now, 1.1, 100) && stand(r, now, 0.8, 1400));     // two short touches are not a long one
    CHECK(stand(r, now, 3, 100) && !stand(r, now, 0.5, 16));                                    // a jump into him: free in the same frame
    CHECK(stand(r, now, 3, 1000) && !stand(r, now, 3, 16, {.speed = 12, .fit = true}));         // a vehicle, a fall
    CHECK(!stand(r, now, 3, 400) && stand(r, now, 3, 300));                                     // not at once after that
    CHECK(!stand(r, now, 3, 16, {}));                                                           // sat down, climbs, a scene
    CHECK(!stand(r, now, NAN, 1000));
    CHECK(stand(r, now, 0.1, 1000, {.up = 4, .fit = true}));                                    // a floor above
    Speed s;
    double at[3]{};
    for (int i = 0; i < 60; ++i, now += 16, at[0] += 0.16) (void)s.Step(now, at);
    CHECK(std::fabs(s.Step(now, at) - 10) < 0.5);
}

int main() {
    std::mt19937 rng(7);
    std::normal_distribution<float> n;
    float pack = 0, matrix = 0;
    for (int i = 0; i < 200000; ++i) {
        Quat q = pose::Norm({n(rng), n(rng), n(rng), n(rng)});
        if (i % 5 == 0) q = pose::Norm({i % 2 ? 1.f : 0.f, i % 3 ? 0.f : -1.f, 0, i % 7 ? 1e-4f : -1.f});   // axes, where two parts tie or are 0
        u8 b[6];
        pose::Pack(q, b);
        pack = std::max(pack, Angle(q, pose::Unpack(b)));
        float m[9];
        pose::ToMatrix(q, m);
        matrix = std::max(matrix, Angle(q, pose::FromMatrix(m)));
    }
    std::printf("worst angle: packed %.4f, matrix %.4f degrees\n", pack, matrix);
    CHECK(pack < 0.02f);
    CHECK(matrix < 0.1f);

    pose::Pose p, r;
    int sent = 0;
    for (int j = 0; j < pose::kJoints; ++j) { p.rot[j] = pose::Norm({n(rng), n(rng), n(rng), n(rng)}); sent += pose::Sent(j); }
    p.hips = {-0.123f, 1.5f, 0.9931f};
    p.hands = 2;                                 // a weapon on the second mount of the right hand
    p.hand[1] = {0.112f, -0.286f, 0.01f};
    Bytes b;
    Writer w(b);
    pose::Write(w, p);
    CHECK(sent == 58 && b.size() == 6 + 58 * 6 + 1 + 12);
    Reader in(b);
    CHECK(pose::Read(in, r) && in.done());
    for (int j = 0; j < pose::kJoints; ++j) if (pose::Sent(j)) CHECK(Angle(p.rot[j], r.rot[j]) < 0.02f);
    CHECK(std::fabs(p.hips.x - r.hips.x) < 0.0002f && std::fabs(p.hips.y - r.hips.y) < 0.0002f && std::fabs(p.hips.z - r.hips.z) < 0.0002f);
    CHECK(r.hands == 2 && Angle(p.rot[28], r.rot[28]) < 0.02f && std::fabs(p.hand[1].y - r.hand[1].y) < 0.0002f);
    for (std::size_t cut = 0; cut < b.size(); ++cut) { Reader part(b.data(), cut); CHECK(!pose::Read(part, r)); }   // a cut one is refused
    // Halfway between two rotations is as far from one as from the other, also when their signs differ.
    const Quat a = pose::Norm({0.1f, 0.2f, 0.3f, 0.9f}), c = pose::Norm({-0.3f, 0.1f, -0.2f, -0.8f}), h = pose::Blend(a, c, 0.5f);
    CHECK(std::fabs(Angle(a, h) - Angle(c, h)) < 0.1f && Angle(a, h) < Angle(a, c));
    Spine();
    Piece();
    Solid();
    std::puts("ok");
    return 0;
}
