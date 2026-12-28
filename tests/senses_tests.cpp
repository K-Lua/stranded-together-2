// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// When a friend's foot touches the ground, without a game (native/mod/features/players_senses_rules.hpp).
#include "check.hpp"
#include "mod/features/players_senses_rules.hpp"

using namespace st2;
using namespace st2::senses;

// A walker on level ground: each foot stands for `duty` of a stride and then swings to where it stands next.
struct Walker {
    double speed, stride_s, duty;
    Stance At(double t, double height = 0) const {
        Stance s;
        s.body = {speed * t, 0, height};
        for (int i = 0; i < 2; ++i) {
            const double p = t / stride_s + 0.5 * i, n = std::floor(p), f = p - n, stride = speed * stride_s;
            const double on = f < duty ? 0 : (f - duty) / (1 - duty), eased = on * on * (3 - 2 * on);
            s.ankle[static_cast<std::size_t>(i)] = {(n - 0.5 * i + eased) * stride + stride * duty / 2, i ? 0.1 : -0.1, height + 0.1 + 0.12 * std::sin(on * 3.14159265)};
        }
        return s;
    }
};
static std::vector<Step> Run(Walk& w, const Walker& k, double seconds, double dt, double from = 0) {
    std::vector<Step> all;
    for (double t = from; t < from + seconds; t += dt) for (const Step& s : w.See(dt, k.At(t))) all.push_back(s);
    return all;
}
static int Count(const std::vector<Step>& all, What what, int side) {
    return static_cast<int>(std::count_if(all.begin(), all.end(), [&](const Step& s) { return s.what == what && s.side == side; }));
}

static void Gaits() {
    CHECK(GaitOf(0, 1) == Gait::silent && GaitOf(1.4, 1) == Gait::slow && GaitOf(2.5, 1) == Gait::walk && GaitOf(5, 1) == Gait::sprint);
    CHECK(GaitOf(1.4, 0.5f) == Gait::crouch && GaitOf(5, 0.5f) == Gait::sprint);
}
// Each foot steps once a stride, whatever the picture rate, and they take turns.
static void Walking() {
    struct { Walker k; Gait gait; } const ways[] = {{{1.4, 1.1, 0.6}, Gait::slow}, {{2.8, 0.95, 0.55}, Gait::walk}, {{5.5, 0.7, 0.4}, Gait::sprint}};
    for (const auto& way : ways) for (double dt : {1 / 30.0, 1 / 60.0, 1 / 144.0}) {
        Walk w;
        const auto all = Run(w, way.k, way.k.stride_s * 20, dt);
        for (int side = 0; side < 2; ++side) {
            CHECK(std::abs(Count(all, What::down, side) - 20) <= 1);
            CHECK(std::abs(Count(all, What::up, side) - 20) <= 1);
        }
        int last = -1;
        for (const Step& s : all) if (s.what == What::down) { CHECK(s.side != last); last = s.side; }
        CHECK(all.back().gait == way.gait);
        CHECK(!w.Sliding());
        CHECK(std::fabs(w.speed() - way.k.speed) < 0.2);
    }
}
static void Standing() {
    Walk w;
    Stance s;
    for (int i = 0; i < 600; ++i) {
        const double tremble = 0.002 * std::sin(i * 0.9);
        s.ankle = {Point{0.1 + tremble, 0, 0.1}, Point{-0.1 - tremble, 0, 0.1}};
        CHECK(w.See(1 / 60.0, s).empty());
    }
    CHECK(!w.Sliding());
}
// Off a ledge: nothing in the air, then both feet land, and how hard is told.
static void Falling() {
    Walk w;
    std::vector<Step> all;
    double z = 0, v = 0;
    for (int i = 0; i < 180; ++i) {
        const double dt = 1 / 60.0, t = i * dt;
        if (t > 0.5 && z > -2) { v += 9.8 * dt; z = std::max(-2.0, z - v * dt); }
        Stance s;
        s.body = {0, 0, z};
        s.ankle = {Point{0.1, 0, z + 0.1}, Point{-0.1, 0, z + 0.1}};
        for (const Step& e : w.See(dt, s)) all.push_back(e);
    }
    CHECK_EQ(Count(all, What::down, 0), 1);
    CHECK_EQ(Count(all, What::down, 1), 1);
    for (const Step& s : all) if (s.what == What::down) { CHECK(s.gait == Gait::land); CHECK(s.fall > 4.5f && s.fall < 7); }
}
static void Sliding() {
    Walk w;
    const auto see = [&](double t, double speed) { Stance s; s.body = {speed * t, 0, -speed * t / 2}; s.ankle = {Point{s.body[0] + 0.2, 0, s.body[2] + 0.1}, Point{s.body[0] - 0.2, 0, s.body[2] + 0.1}}; return w.See(1 / 60.0, s); };
    for (int i = 0; i < 60; ++i) see(i / 60.0, 4);
    CHECK(w.Sliding());
    for (int i = 0; i < 30; ++i) see(1, 4);
    CHECK(!w.Sliding());
}
// Set elsewhere, or a hole in the pictures: no step comes of that. A foot that hung still over nothing may still come down.
static void Breaks() {
    Walk w;
    const Walker k{2.8, 0.95, 0.55};
    Run(w, k, 3, 1 / 60.0);
    Stance away = k.At(3);
    away.body[0] += 50;
    for (Point& p : away.ankle) p[0] += 50;
    CHECK(w.See(1 / 60.0, away).empty());
    CHECK(w.See(0.5, k.At(4)).empty());
    Walk m;
    Stance still;
    for (int i = 0; i < 10; ++i) m.See(1 / 30.0, still);
    m.Missed(1);
    std::vector<Step> all;
    for (int i = 0; i < 10; ++i) for (const Step& s : m.See(1 / 30.0, still)) all.push_back(s);
    CHECK_EQ(Count(all, What::down, 1), 1);
    CHECK_EQ(static_cast<int>(all.size()), 1);
}
// A speaking mouth opens and closes several times a second, and never beyond its range.
static void Mouth() {
    int opened = 0;
    float before = 0, most = 0;
    for (int i = 0; i < 600; ++i) {
        const float open = MouthOpen(i / 60.0);
        CHECK(open >= 0 && open <= 1);
        CHECK(std::abs(open - before) < 0.35f);
        opened += before < 0.2f && open >= 0.2f;
        most = std::max(most, open);
        before = open;
    }
    CHECK(opened > 15 && opened < 50);
    CHECK(most > 0.8f);
}
int main() {
    Gaits();
    Walking();
    Standing();
    Falling();
    Sliding();
    Breaks();
    Mouth();
    std::puts("senses ok");
}
