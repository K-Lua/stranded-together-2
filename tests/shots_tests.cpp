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
    CHECK(Ours(kMark | 1) && Ours(kEnemyMark | 1) && !Ours(1) && !Ours(0) && !Ours(0x53560001));
    CHECK(Harmless(kMark | 1, true) && Harmless(kEnemyMark | 1, false) && !Harmless(kEnemyMark | 1, true) && !Harmless(7, true));

    // Shells: from the frame of one weapon into that of its copy.
    const float turned[9] = {0, 1, 0, -1, 0, 0, 0, 0, 1};
    const double there[3] = {1, 2, 3};
    double again[3];
    Shell x;
    Into(turned, there, x.at);
    CHECK(x.at[0] == 2 && x.at[1] == -1 && x.at[2] == 3);
    OutOf(turned, x.at, again);
    CHECK(std::equal(there, there + 3, again));
    Shells s, t;
    std::vector<Shell> few;
    s.weapon = 4; s.ammo = 5; s.piece = 1;
    w = Write(s, std::vector<Shell>(20, x));
    CHECK(Read(w.data(), w.size(), t, few) && few.size() == kMostShells && few[7].at[0] == 2 && t.ammo == 5);
    w = Write(s, {});
    CHECK(!Read(w.data(), w.size(), t, few));
    const auto no = [&](Shells a, Shell b) { const Bytes o = Write(a, {b}); return !Read(o.data(), o.size(), t, few); };
    CHECK(!no(s, x) && no(Shells{}, x));
    { Shells a = s; a.piece = 0; CHECK(no(a, x)); a.enemy = 3; CHECK(!no(a, x)); a.ammo = 0; CHECK(no(a, x)); }
    { Shell b = x; b.v[1] = nan; CHECK(no(s, b)); b = x; b.at[0] = 9; CHECK(no(s, b)); b = x; b.v[0] = 90; CHECK(no(s, b)); }

    // Effects that last.
    CHECK(OfAShot("Effect_MuzzleFlash_02") && !OfAShot("Effect_Smoke_Barrel"));
    Glow g, h;
    g.ms = 5; g.weapon = 40; g.piece = 2;
    const std::vector<Flare> two = {{11, 0}, {12, 3}};
    std::vector<Flare> back;
    w = Write(g, two);
    CHECK(Read(w.data(), w.size(), h, back) && back == two && h.weapon == 40 && !Read(w.data(), w.size() - 1, h, back) && !Read(w.data(), 4, h, back));
    w = Write(g, {});
    CHECK(Read(w.data(), w.size(), h, back) && back.empty());
    const auto wrong = [&](Glow x, const std::vector<Flare>& v) { const Bytes o = Write(x, v); return !Read(o.data(), o.size(), h, back); };
    CHECK(wrong(g, std::vector<Flare>(kMostFlares + 1, Flare{1, 0})) && wrong(g, {{0, 0}}));
    { Glow x = g; x.piece = 0; CHECK(wrong(x, two)); x.enemy = 9; CHECK(!wrong(x, two)); x.weapon = 0; CHECK(wrong(x, two)); x = g; x.ms = nan; CHECK(wrong(x, two)); }
    const int a1 = 0, a2 = 0;
    Watched look(0);
    CHECK(!look.Look({}, 10) && look.Look({{7, &a1}}, 20) && !look.Look({{7, &a1}}, 30) && look.flares()[0].turn == 0);
    CHECK(look.Look({{7, &a2}}, 40) && look.flares()[0].turn == 1);          // another one of that name: it began anew
    CHECK(!look.Look({{7, &a2}}, 1000) && look.Look({{7, &a2}}, 1040));      // said again
    CHECK(look.Look({}, 1050) && look.flares().empty() && !look.Look({}, 9000) && !look.Quiet(4000) && look.Quiet(5000));
    CHECK(look.Look({{7, &a2}}, 9001) && look.flares()[0].turn == 2);        // what is over and begins again is not the old one, too
    const Change c = Between({{1, 0}, {2, 0}, {3, 0}}, {{2, 0}, {3, 1}, {4, 0}});
    CHECK((c.end == std::vector<u32>{1} && c.begin == std::vector<u32>{3, 4}));
    std::printf(g_failed ? "%d failed\n" : "ok\n", g_failed);
    return g_failed != 0;
}
