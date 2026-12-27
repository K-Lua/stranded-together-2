#include "mod/features/shots_rules.hpp"

#include <cstdio>
#include <limits>

using namespace st2;
using namespace st2::shots;
static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); ++g_failed; } } while (0)

int main() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    Burst b;
    b.ms = 1000; b.attack = 7; b.weapon = 3; b.ammo = 9; b.life = 2; b.straight = 100; b.from[2] = 250;
    std::vector<Bullet> one{{{0.3f, 0.5f, 1.4f}, {0, 400, 1}}}, got;
    Burst r;
    Bytes w = Write(b, one);
    CHECK(Read(w.data(), w.size(), r, got) && got.size() == 1 && r.ammo == 9 && got[0].v[1] == 400);
    CHECK(!Read(w.data(), w.size() - 1, r, got) && !Read(w.data(), sizeof b - 1, r, got) && !Read(w.data(), 3, r, got));
    w = Write(b, std::vector<Bullet>(40, one[0]));
    CHECK(Read(w.data(), w.size(), r, got) && got.size() == kMostBullets);
    w.resize(w.size() + sizeof(Bullet));
    CHECK(!Read(w.data(), w.size(), r, got));
    const auto bad = [&](auto change) {
        Burst c = b;
        std::vector<Bullet> v = one;
        change(c, v[0]);
        const Bytes o = Write(c, v);
        return !Read(o.data(), o.size(), r, got);
    };
    CHECK(bad([](Burst& c, Bullet&) { c.attack = 0; }));
    CHECK(bad([](Burst& c, Bullet&) { c.life = 0; }));
    CHECK(bad([](Burst& c, Bullet&) { c.line2 = kLines; }) && bad([](Burst& c, Bullet&) { c.impact = 0x29; }) && bad([&](Burst& c, Bullet&) { c.muzzle[0] = nan; }));
    { Burst launcher; launcher.flash = 5; const Bytes o = Write(launcher, {}); CHECK(Read(o.data(), o.size(), r, got) && got.empty() && r.flash == 5); }
    CHECK(bad([&](Burst& c, Bullet&) { c.drop[1] = nan; }));
    CHECK(bad([&](Burst& c, Bullet&) { c.straight = nan; }));
    CHECK(bad([](Burst& c, Bullet&) { c.from[0] = 1e9; }));
    CHECK(bad([&](Burst&, Bullet& u) { u.v[0] = nan; }));
    CHECK(bad([](Burst&, Bullet& u) { u.v[1] = 0; u.v[2] = 0; }));
    CHECK(bad([](Burst&, Bullet& u) { u.at[0] = 60; }));
    CHECK(!bad([](Burst&, Bullet&) {}));
    CHECK(Due(1000, 1050, 100) == When::wait && Due(1000, 1100, 100) == When::now && Due(1000, 1801, 100) == When::never && Due(9000, 1000, 100) == When::never);
    CHECK(Ours(kMark | 1) && !Ours(1) && !Ours(0));
    std::printf(g_failed ? "%d failed\n" : "ok\n", g_failed);
    return g_failed != 0;
}
