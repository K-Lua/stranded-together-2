#include "mod/features/throw_rules.hpp"

#include <cstdio>
#include <limits>

using namespace st2;
using namespace st2::throws;
static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); ++g_failed; } } while (0)

int main() {
    Launch l;
    l.ms = 5; l.weapon = 23; l.ammo = 40; l.projectile = 140; l.v[0] = 40; l.rot[0] = l.rot[4] = l.rot[8] = 1;
    End e;
    e.ms = 9; e.bang = 1;
    Launch l2;
    End e2;
    const Bytes a = Write(l), b = Write(e);
    CHECK(Read(a.data(), a.size(), l2) && l2.projectile == 140 && l2.v[0] == 40);
    CHECK(Read(b.data(), b.size(), e2) && e2.bang == 1);
    CHECK(!Read(a.data(), a.size(), e2) && !Read(b.data(), b.size(), l2) && !Read(a.data(), a.size() - 1, l2) && !Read(a.data(), 0, l2));
    static_assert(sizeof(Launch) != sizeof(End));
    const auto bad = [&](auto change) { Launch c = l; change(c); return !Sane(c); };
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(!bad([](Launch&) {}));
    CHECK(bad([](Launch& c) { c.projectile = 220; }) && bad([](Launch& c) { c.projectile = 213; }) && bad([](Launch& c) { c.projectile = 0; }));
    CHECK(bad([&](Launch& c) { c.v[1] = nan; }) && bad([](Launch& c) { c.v[1] = 500; }) && bad([&](Launch& c) { c.rot[8] = nan; }) && bad([](Launch& c) { c.at[0] = 500; }) && !bad([](Launch& c) { c.at[0] = 150; }) && bad([](Launch& c) { c.factors[0] = -1; }));
    CHECK(bad([&](Launch& c) { c.b = nan; }) && bad([](Launch& c) { c.weapon = 0; }) && bad([](Launch& c) { c.from[0] = 1e9; }) && bad([&](Launch& c) { c.factors[2] = nan; }));
    Course c;
    c.seq = 7; c.ms = 4; c.pos[0] = 100; c.v[0] = 80;
    const Bytes k = Write(std::vector<Course>{c, c});
    std::vector<Course> cs;
    CHECK(Read(k.data(), k.size(), cs) && cs.size() == 2 && cs[1].seq == 7 && !Read(k.data(), k.size() - 1, cs) && !Read(k.data(), 0, cs));
    CHECK(!Read(a.data(), a.size(), cs) && !Read(b.data(), b.size(), cs) && !Read(k.data(), k.size() / 2, l2) && !Read(k.data(), k.size() / 2, e2));
    CHECK(!Read(Write(std::vector<Course>(kMostCourses + 1, c)).data(), (kMostCourses + 1) * sizeof c, cs));
    double at[3] = {98, 0, 1};
    float v[3];
    for (int i = 0; i < 100; ++i) { Steer(c, at, i * 10, v); for (int n = 0; n < 3; ++n) at[n] += v[n] / 100; }      // a second later it is where it belongs
    CHECK(std::fabs(at[0] - 180) < 0.1 && std::fabs(at[2]) < 0.1);
    at[2] = -1e6;
    Steer(c, at, 0, v);
    CHECK(std::hypot(v[0], v[1], v[2]) < 301);
    CHECK(Shared(241) && Shared(264) && !Shared(247) && !Shared(226) && Rod(241) && !Rod(192));
    CHECK(Steers(192) && !Steers(140) && Shared(192));
    for (const int p : {213, 214, 219}) CHECK(!Shared(static_cast<u16>(p)));
    for (const int p : {215, 216, 217, 218}) CHECK(Shared(static_cast<u16>(p)));
    Rate r;
    int n = 0;
    for (int i = 0; i < 100; ++i) n += r.Take(1000);
    CHECK(n == static_cast<int>(Rate::kPerSecond));
    CHECK(!r.Take(1001) && r.Take(1100));
    std::printf(g_failed ? "%d failed\n" : "ok\n", g_failed);
    return g_failed != 0;
}
