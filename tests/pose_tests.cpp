// The pose of a player on the wire: what comes out is what went in, for every rotation.
#include <cmath>
#include <random>

#include "check.hpp"
#include "mod/features/players_beside.hpp"
#include "mod/features/players_pose.hpp"
#include "mod/features/world_holograms_rules.hpp"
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

// Sam's pose on a body with shorter legs and longer arms: the feet stand where his stand, and the hands are at what he holds.
static void Limbs() {
    std::array<pose::Joint, pose::kJoints> sam;
    const auto at = [&](std::size_t i, pose::Vec v) { sam[i].pos = v; };
    at(1, {0, 0, 1}); at(5, {0, 0, 0.4f});
    for (const std::size_t u : {std::size_t{7}, std::size_t{37}}) {
        const float s = u == 7 ? 1.f : -1.f;
        at(u, {0.15f * s, 0, 0}); at(u + 1, {0.28f * s, 0, 0}); at(u + 2, {0.23f * s, 0.05f, 0});
    }
    for (const std::size_t u : {std::size_t{63}, std::size_t{68}}) { at(u, {u == 63 ? 0.1f : -0.1f, 0, -0.08f}); at(u + 1, {0, 0, -0.42f}); at(u + 2, {0, 0, -0.42f}); }
    auto body = sam;
    for (const std::size_t i : {64, 65, 69, 70}) body[i].pos.z *= 0.95f;
    for (const std::size_t i : {8, 9, 38, 39}) body[i].pos.x *= 1.06f;
    body[1].pos.z = 0.958f;                                         // so both stand on the ground at rest
    const auto end = [](const auto& j, std::initializer_list<std::size_t> way) {
        pose::Joint to;
        for (const std::size_t i : way) {
            const pose::Vec v = pose::Rotate(to.rot, j[i].pos);
            to.pos = {to.pos.x + v.x, to.pos.y + v.y, to.pos.z + v.z};
            to.rot = pose::Mul(to.rot, j[i].rot);
        }
        return to;
    };
    const auto far_off = [](const pose::Joint& a, const pose::Joint& b) { return std::hypot(a.pos.x - b.pos.x, a.pos.y - b.pos.y, a.pos.z - b.pos.z); };
    const auto about_x = [](float degrees) { const float h = degrees / 114.59156f; return Quat{std::sin(h), 0, 0, std::cos(h)}; };
    const pose::Fit fit(sam.data(), body.data()), none(sam.data(), sam.data());
    for (float bend = 0; bend <= 100; bend += 5) {
        pose::Pose p;
        for (std::size_t i = 0; i < pose::kJoints; ++i) p.rot[i] = sam[i].rot;
        p.hips = {0.02f, -0.01f, 0.08f + 0.84f * std::cos(bend / 114.59156f) + 0.0001f};
        for (const std::size_t u : {std::size_t{63}, std::size_t{68}}) { p.rot[u] = about_x(bend / 2); p.rot[u + 1] = about_x(-bend); p.rot[u + 2] = about_x(bend / 2); }
        p.rot[7] = p.rot[37] = about_x(20);
        auto his = sam;
        for (std::size_t i = 1; i < pose::kJoints; ++i) his[i].rot = p.rot[i];
        his[1].pos = p.hips;
        std::array<pose::Joint, pose::kJoints> out;
        fit.Apply(p, out.data());
        for (const auto& way : {std::initializer_list<std::size_t>{1, 63, 64, 65}, {1, 68, 69, 70}, {1, 5, 6, 7, 8, 9}, {1, 5, 36, 37, 38, 39}}) {
            CHECK(far_off(end(his, way), end(out, way)) < 0.003f);
            CHECK(Angle(end(his, way).rot, end(out, way).rot) < 0.2f);
        }
        CHECK(bend > 5 || out[1].pos.z < p.hips.z - 0.03f);            // upright on shorter legs
        CHECK(bend < 95 || std::fabs(out[1].pos.z - p.hips.z) < 0.03f);
        none.Apply(p, out.data());
        CHECK(out[1].pos.z == p.hips.z && Angle(out[64].rot, p.rot[64]) < 0.01f);
    }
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
    // When a body goes, its capsule was away for a second and for thirty frames: neither a long frame nor very short ones are enough.
    const auto gone = [&](u64 step) { Parting p; unsigned n = 1; for (u64 at_ms = now; !p.Over(at_ms) && n < 10000; at_ms += step) ++n; return n; };
    CHECK(gone(16) == 64 && gone(5000) == kPartFrames && gone(1) == 1001 && gone(33) == 32);
}

// A guest who arrives on the host's feet: to his right on open ground, never through a wall, over an edge or into the next player.
static void StepsAside() {
    using beside::Point;
    const Point own{100, 200, 5};
    double wall = 1e9, edge = 1e9;                // a wall along x = wall; no ground beyond x = edge
    const auto world = [&](const Point& a, const Point& b, beside::Hit& hit) {
        hit = {};
        if ((a[0] < wall) != (b[0] < wall)) { hit.at = {wall, a[1], a[2]}; hit.up = 0; return true; }
        if (a[2] < 5 || b[2] > 5 || a[0] > edge) return false;
        hit.at = {a[0], a[1], 5};
        return true;
    };
    Point to{};
    CHECK(beside::Find(own, 0, {own}, world, to) && std::fabs(to[0] - 101.3) < 1e-6 && std::fabs(to[1] - 200) < 1e-6 && to[2] == 5);
    wall = 101;
    CHECK(beside::Find(own, 0, {own}, world, to) && to[0] < 100);
    wall = 102.2;                                 // room for him on the right, but none for the camera at his shoulder
    CHECK(beside::Find(own, 0, {own}, world, to) && to[0] < 100);
    wall = 1e9; edge = 100.5;
    CHECK(beside::Find(own, 0, {own}, world, to) && to[0] < 100);
    edge = 1e9;
    // Seven guests, one after the other: nobody stands in anybody.
    std::vector<Point> all{own};
    for (int i = 0; i < 7; ++i) {
        CHECK(beside::Find(own, 0.7, all, world, to));
        for (const Point& p : all) CHECK(beside::Flat(p, to) >= beside::kNear);
        all.push_back(to);
    }
    CHECK(!beside::Find(own, 0, {own}, [](const Point&, const Point&, beside::Hit&) { return false; }, to));    // no ground known anywhere
}

// One who sits at a wheel lays his hands on his thighs: from any pose of the arms, the same on both sides.
static void Hands() {
    std::array<pose::Joint, pose::kJoints> rest;
    const auto at = [&](std::size_t i, pose::Vec v) { rest[i].pos = v; };
    at(1, {0, 0, 0.4f}); at(5, {0, -0.05f, 0.4f});
    for (const std::size_t u : {std::size_t{7}, std::size_t{37}}) {
        const float s = u == 7 ? 1.f : -1.f;
        at(u, {0.17f * s, 0, 0.05f}); at(u + 1, {0.28f * s, 0, 0}); at(u + 2, {0.26f * s, 0.01f, 0});
        at(u + 3, {0.03f * s, 0.03f, 0}); at(u + 6, {0.09f * s, 0.03f, 0}); at(u + 9, {0.09f * s, 0, 0}); at(u + 16, {0.08f * s, -0.04f, 0});
    }
    for (const std::size_t u : {std::size_t{63}, std::size_t{68}}) { at(u, {u == 63 ? 0.1f : -0.1f, 0, -0.05f}); at(u + 1, {0, 0, -0.42f}); at(u + 2, {0, 0, -0.42f}); }
    const auto about = [](pose::Vec a, float degrees) { const float h = degrees / 114.59156f, s = std::sin(h); return Quat{a.x * s, a.y * s, a.z * s, std::cos(h)}; };
    auto now = rest;
    for (const std::size_t u : {std::size_t{63}, std::size_t{68}}) { now[u].rot = about({1, 0, 0}, 80); now[u + 1].rot = about({1, 0, 0}, -60); }
    for (float grip = 10; grip <= 90; grip += 20) {                 // both hands before him, more or less bent, and not alike
        now[7].rot = about({0, 0, 1}, grip); now[8].rot = about({0, 0, 1}, 60);
        now[37].rot = about({0, 0, 1}, -grip / 2); now[38].rot = about({0, 0, 1}, -40);
        auto out = now;
        pose::RestHands(out.data(), rest.data(), 1);
        const auto end = [&](std::initializer_list<std::size_t> way) {
            pose::Joint to;
            for (const std::size_t i : way) {
                const pose::Vec v = pose::Rotate(to.rot, out[i].pos);
                to.pos = {to.pos.x + v.x, to.pos.y + v.y, to.pos.z + v.z};
                to.rot = pose::Norm(pose::Mul(to.rot, out[i].rot));
            }
            return to;
        };
        for (const std::size_t u : {std::size_t{7}, std::size_t{37}}) {
            const float s = u == 7 ? 1.f : -1.f;
            const std::size_t hip = u == 7 ? 63 : 68;
            const pose::Joint wrist = end({1, 5, 6, u, u + 1, u + 2}), elbow = end({1, 5, 6, u, u + 1}), knee = end({1, hip, hip + 1}), thigh = end({1, hip});
            CHECK(std::fabs(wrist.pos.x - (thigh.pos.x - 0.03f * s)) < 0.01f && wrist.pos.y > 0.1f && wrist.pos.y < knee.pos.y);
            CHECK(wrist.pos.z > knee.pos.z + 0.08f && wrist.pos.z < thigh.pos.z + 0.1f);
            CHECK(elbow.pos.x * s > thigh.pos.x * s && elbow.pos.y < wrist.pos.y);                     // out and behind the hand
            const pose::Vec fingers = pose::Rotate(wrist.rot, {s, 0, 0}), palm = pose::Rotate(wrist.rot, {0, 0, -1});
            CHECK(fingers.y > 0.9f && palm.z < -0.9f);                                                 // along the thigh, palm down
        }
        const auto again = out;                                     // an animation that did not move the arms gives the same once more
        pose::RestHands(out.data(), rest.data(), 1);
        for (std::size_t i = 0; i < pose::kJoints; ++i) CHECK(Angle(out[i].rot, again[i].rot) < 0.5f);
        out = now;
        pose::RestHands(out.data(), rest.data(), 0);
        CHECK(Angle(out[7].rot, now[7].rot) == 0);
    }
}
// A seat on a cab: the vehicle looks along its own forward axis, turned a quarter; the cab leans a quarter about that axis.
static void Joints() {
    const double at[3] = {100, 200, 10};
    const float axes[9] = {0, 1, 0, -1, 0, 0, 0, 0, 1};                    // right is y, forward is -x
    const float still[12] = {1, 0, 0, 0.5f, 0, 1, 0, 2, 0, 0, 1, 3};
    double p[3];
    float r[9];
    pose::OnJoint(still, at, axes, p, r);
    CHECK(std::fabs(p[0] - 98) < 1e-5 && std::fabs(p[1] - 200.5) < 1e-5 && std::fabs(p[2] - 13) < 1e-5);
    for (int i = 0; i < 9; ++i) CHECK(std::fabs(r[i] - axes[i]) < 1e-6f);
    const float leans[12] = {0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0};         // its right points down, its up to the right
    pose::OnJoint(leans, at, axes, p, r);
    const float want[9] = {0, 0, -1, -1, 0, 0, 0, 1, 0};
    for (int i = 0; i < 9; ++i) CHECK(std::fabs(r[i] - want[i]) < 1e-6f);
    CHECK(p[0] == 100 && p[1] == 200 && p[2] == 10);
}
// Seen from a head that is turned in its rest pose, up is still up.
static void HeadThings() {
    using namespace pose;
    std::vector<Joint> rest(kJoints);
    rest[31].rot = Norm({0.3f, -0.2f, 0.5f, 0.7f});
    rest[kHead].rot = Norm({-0.6f, 0.1f, 0.2f, 0.4f});
    const Vec v = Rotate(Mul(rest[31].rot, rest[kHead].rot), FromHead(rest.data(), {0, 0.008f, 0.02f}));
    CHECK(std::fabs(v.x) < 1e-5f && std::fabs(v.y - 0.008f) < 1e-5f && std::fabs(v.z - 0.02f) < 1e-5f);
}

// A field that another PC wrote: whatever it says, no joint lies beyond the count that is believed in the end.
static void Foreign() {
    const auto block = [](Writer& w, u8 piece, u8 joints, std::initializer_list<u8> rots, std::initializer_list<u8> places) {
        w.U8(piece); w.U8(joints); w.U8(static_cast<u8>(rots.size())); w.U8(static_cast<u8>(places.size()));
        for (const u8 j : rots) { w.U8(j); for (int i = 0; i < 6; ++i) w.U8(0x40); }
        for (const u8 j : places) { w.U8(j); for (int i = 0; i < 3; ++i) w.U16(0); }
    };
    const auto inside = [](const pose::PiecePose& p) {
        for (const auto& r : p.rot) if (r.joint >= p.joints) return false;
        for (const auto& r : p.pos) if (r.joint >= p.joints) return false;
        return true;
    };
    {   // "255 joints", one of them far out; then "4 joints"
        Bytes f;
        Writer w(f);
        block(w, 1, 255, {254, 3}, {200});
        block(w, 1, 4, {2}, {});
        pose::PiecePose p;
        CHECK(pose::Read(f, 1, p) && p.joints == 4 && p.rot.size() == 1 && p.pos.empty() && inside(p));
    }
    {   // the same in two fields
        Bytes a, b;
        Writer wa(a), wb(b);
        block(wa, 1, 255, {254}, {254});
        block(wb, 1, 4, {}, {});
        pose::PiecePose p;
        CHECK(pose::Read(a, 1, p) && pose::Read(b, 1, p) && p.joints == 4 && inside(p));
    }
    std::mt19937 rng(11);
    for (int i = 0; i < 200000; ++i) {
        pose::PiecePose p;
        for (int fields = 1 + rng() % 3; fields--;) {
            Bytes f(rng() % 64);
            for (u8& c : f) c = static_cast<u8>(rng() % 4 ? rng() % 4 : rng());
            pose::Read(f, 1, p);
        }
        CHECK(inside(p));
    }
    // An honest pose in several pieces comes through whole.
    pose::PiecePose big, got;
    big.joints = 250;
    for (int j = 0; j < 250; ++j) { big.rot.push_back({static_cast<u8>(j), {0, 0, 0, 1}}); big.pos.push_back({static_cast<u8>(j), {0.5f, 0, 0}}); }
    for (const Bytes& f : pose::Write({{u8{1}, &big}})) CHECK(pose::Read(f, 1, got));
    CHECK(got.joints == 250 && got.rot.size() == 250 && got.pos.size() == 250 && inside(got));
}

// A hologram's whole body, as it is told to the others and read there.
static void Hologram() {
    using namespace st2::pose;
    std::array<Joint, kJoints> rest{}, now{};
    for (int i = 0; i < kJoints; ++i) { rest[static_cast<std::size_t>(i)].pos = {0.01f * static_cast<float>(i), 0.1f, 0}; now[static_cast<std::size_t>(i)] = rest[static_cast<std::size_t>(i)]; }
    CHECK(st2::holo::PoseOf(now.data(), rest.data(), kJoints).empty());
    for (int i = 0; i < kJoints; ++i) now[static_cast<std::size_t>(i)].rot = Norm({0.1f, 0.002f * static_cast<float>(i), 0, 1});     // everything moves at once
    now[1].pos = {0, 0.2f, 0.9f};
    now[40].pos.z = 0.05f;
    const PiecePose p = st2::holo::PoseOf(now.data(), rest.data(), kJoints);
    CHECK(p.joints == kJoints && p.rot.size() == kJoints && p.pos.size() == 2 && p.pos[0].joint == 1 && p.pos[1].joint == 40);
    const auto parts = Write({{st2::u8{1}, &p}});
    CHECK(parts.size() < st2::holo::kFields);                       // it has room for that, whatever he does
    PiecePose q;
    for (const st2::Bytes& b : parts) CHECK(Read(b, 1, q));
    CHECK(q.joints == kJoints && q.rot.size() == p.rot.size() && q.pos.size() == 2 && std::fabs(q.pos[0].is.z - 0.9f) < 0.001f && std::fabs(q.rot[79].is.y - now[79].rot.y) < 0.001f);
    st2::holo::Who w{{1, 2}, {3, 4}, {10, 20, 30}, 100}, bad = w;
    bad.pos[2] = std::nan("");
    CHECK(st2::holo::Sane(w) && !st2::holo::Sane(bad) && !st2::holo::Sane({}));
    st2::holo::At at, far_away, bent;
    at.pos[0] = 11; at.pos[1] = 22; at.pos[2] = 30;                 // taken out of its place by the scene
    bent = far_away = at; far_away.pos[0] = 90; bent.rot[0] = 3;
    CHECK(st2::holo::Sane(at, w) && !st2::holo::Sane(far_away, w) && !st2::holo::Sane(bent, w));
    const double near_by[3] = {10.5, 20, 30}, other[3] = {12, 20, 30};
    CHECK(st2::holo::SameSpot(w.pos, near_by) && !st2::holo::SameSpot(w.pos, other));
}

int main() {
    Hologram();
    Foreign();
    HeadThings(); Hands();
    StepsAside();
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
    Limbs();
    Piece();
    Solid();
    Joints();
    std::puts("ok");
    return 0;
}
