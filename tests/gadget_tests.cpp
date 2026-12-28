// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The lights a player has on, and his things in flight, on the line.
#include "mod/features/players_lights_rules.hpp"
#include "mod/features/prop_rules.hpp"

#include <cstdio>
#include <limits>

using namespace st2;
static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); ++g_failed; } } while (0)

static void Lights() {
    using namespace lights;
    Light a, b;
    a.field = 3; a.resource = {1, 2}; a.tinted = 1;
    a.colour[0] = Pack(100); a.colour[1] = Pack(0.5f); a.colour[2] = Pack(-1);
    b.resource = {3, 4};
    const Bytes w = Write({a, b});
    std::vector<Light> r;
    CHECK(w.size() == 2 * kBytes && Read(w, r) && r.size() == 2 && r[0].SameLight(a) && r[1].SameLight(b) && r[0].tinted == 1 && Unpack(r[0].colour[0]) == 100 && Unpack(r[0].colour[1]) == 0.5f);
    CHECK(Read({}, r) && r.empty());
    CHECK(!Read(Bytes(w.begin(), w.end() - 1), r) && r.empty() && !Read(Bytes(kBytes), r) && !Read(Bytes(kBytes * (kMost + 1), 1), r));
    CHECK(Write(std::vector<Light>(kMost + 5, a)).size() == kMost * kBytes && kMost * kBytes <= 900);        // what one field may hold
    CHECK(Pack(std::numeric_limits<float>::quiet_NaN()) == 0 && Pack(1e9f) == 32000 && Pack(-1e9f) == -32000);
    CHECK(Tell({a}, {}, 0) && Tell({}, {a}, 0) && Tell({b}, {a}, 0) && !Tell({a, b}, {a, b}, 1e9));
    Light c = a;
    c.colour[0] += 1;
    CHECK(!Tell({c}, {a}, 1e9));
    c.colour[0] += 40;
    CHECK(!Tell({c}, {a}, kColourMs - 1) && Tell({c}, {a}, kColourMs));
    c.tinted = 0;
    CHECK(Tell({c}, {a}, 0));
}

static void Glowing() {
    using namespace lights;
    const float blue[3] = {0.1f, 0.25f, 1}, green[3] = {0.025f, 0.7f, 0.5f}, half = 50, full = 100, nan = std::numeric_limits<float>::quiet_NaN();
    std::vector<Glow> all, r;
    for (u32 i = 0; i < 40; ++i) {
        Glow g;
        g.part = 1000 - i;
        g.Put(0, i % 2 ? &half : &full);
        g.Put(2, i % 2 ? blue : green);
        all.push_back(g);
    }
    Glow d;
    d.field = 9; d.part = 5;
    d.Put(1, &nan);
    all.push_back(d);
    std::sort(all.begin(), all.end());
    const Bytes w = Write(all);
    CHECK(w.size() == 3 * kGlowHead + 41 * 4 && Read(w, r) && r == all);                    // three looks
    float c[3];
    r[0].Get(2, c);
    CHECK(r[0].has == 5 && std::fabs(c[0] - 0.1f) < 0.001f && c[1] == 0.25f && c[2] == 1 && (r[0].Get(0, c), c[0] == 50) && r.back().has == 2 && (r.back().Get(1, c), c[0] == 0));
    CHECK(!Read(Bytes(w.begin(), w.end() - 1), r) && r.empty() && Read({}, r) && r.empty() && !Read(Bytes(kGlowHead), r));
    std::vector<Glow> many;
    for (u32 i = 0; i < 500; ++i) { Glow g; g.part = i; g.field = static_cast<u8>(i % 50); g.Put(0, &half); many.push_back(g); }
    std::sort(many.begin(), many.end());
    CHECK(Write(many).size() <= kGlowBytes && Read(Write(many), r) && r.size() > 100 && std::equal(r.begin(), r.end(), many.begin()));      // the rest is left out
    std::vector<Glow> other = all;
    CHECK(!Tell(all, other, 1e9) && Tell(all, {}, 0));
    other[0].Put(0, &full);
    std::sort(other.begin(), other.end());
    CHECK(!Tell(other, all, kColourMs - 1) && Tell(other, all, kColourMs));                 // it only got brighter
    other[0].part = 7;
    CHECK(Tell(other, all, 0));
}

static void Flight() {
    using namespace props;
    CHECK(Flies(331) && Flies(251) && !Flies(322) && !Flies(254) && !Flies(216) && !Flies(226));
    const auto at = [](double ms, double x) { PlaceWire w; w.ms = ms; w.pos[0] = x; const float one[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; w.turn = cargo::PackTurn(one); return ToMoment(w); };
    PlaceWire w;
    CHECK(!Read(Bytes(3), w) && Read(Bytes(sizeof w), w));
    w.pos[1] = std::numeric_limits<double>::infinity();
    Bytes b(sizeof w);
    std::memcpy(b.data(), &w, sizeof w);
    CHECK(!Read(b, w));
    Track t;
    cargo::Moment m;
    CHECK(!t.At(0, m));
    t.Add(at(1000, 0)); t.Add(at(1050, 1)); t.Add(at(1040, 9)); t.Add(at(1100, 2));       // one too late is left out
    CHECK(!t.At(999, m) && t.At(1025, m) && std::fabs(m.pos[0] - 0.5) < 0.01 && t.At(1075, m) && std::fabs(m.pos[0] - 1.5) < 0.01);
    CHECK(t.At(5000, m) && m.pos[0] == 2);
    t.Add(at(6000, 3));                                                                    // it lay there, and is picked up
    CHECK(t.At(5900, m) && m.pos[0] == 2 && t.At(5975, m) && std::fabs(m.pos[0] - 2.5) < 0.01 && t.At(6000, m) && m.pos[0] == 3 && t.last() == 6000);
}

int main() {
    Lights();
    Glowing();
    Flight();
    std::printf(g_failed ? "%d failed\n" : "ok\n", g_failed);
    return g_failed != 0;
}
