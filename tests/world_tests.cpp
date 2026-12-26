// Places and craters without a game (native/mod/features/world_rules.hpp).
#include "check.hpp"
#include "mod/features/enemies_rules.hpp"
#include "mod/features/vehicle_rules.hpp"
#include "mod/features/world_rules.hpp"

using namespace st2;
using namespace st2::shared_world;

static void Areas() {
    const double a[3] = {100, 200, 5}, b[3] = {103, 204, 5};
    const float f[3] = {103, 204, 5};
    CHECK(Apart(200, a, 200, b) == 5 && Apart(200, a, 200, f) == 5);
    CHECK(Apart(200, a, 100, a) == kElsewhere);                // the same numbers on the other map
    CHECK(npc::Worth(Apart(200, a, 200, b)) == 1.0f);
    CHECK(npc::Worth(Apart(200, a, 100, b)) == 0.03f);         // seldom, but not never
}

// The game's update (0x141ebcfb0) as far as it opens craters.
struct Crater { bool closed; float delay; bool open = false; };
static void Step(std::vector<Crater>& v, bool& mark, float dt, bool ours) {
    if (ours) {
        const bool all = std::exchange(mark, false);
        for (Crater& c : v) Hold(c.open, c.delay, c.closed, all);
    }
    for (Crater& c : v) {
        c.delay -= dt;
        if (mark) c.delay = 0;
        if (c.delay <= 0) c.open = true;
    }
    mark = false;
}
static void ComingBack() {
    std::vector<Crater> v = {{true, 8}, {false, 8}};
    bool mark = true;
    Step(v, mark, 0.03f, false);
    CHECK(v[0].open && v[1].open);                             // the game alone opens both

    v = {{true, 8}, {false, 8}};
    mark = true;
    Step(v, mark, 0.03f, true);
    CHECK(!mark && !v[0].open && v[1].open);                   // the one the table holds stays closed
    for (int i = 0; i < 1000; ++i) Step(v, mark, 0.03f, true);
    CHECK(!v[0].open);                                         // for as long as it takes
    v[0].closed = false;                                       // the table opens it: at most two seconds more
    for (int i = 0; i < 70; ++i) Step(v, mark, 0.03f, true);
    CHECK(v[0].open);
}

static void TwoAtOnce() {
    CraterWire table;
    table.angle = 1;
    table.birth = 40;
    float angle = 3, birth = 40.001f;
    CHECK(MakeAlike(table, false, angle, birth) && angle == 1 && birth == 40);
    CHECK(!MakeAlike(table, false, angle, birth));             // once
    angle = 3;
    CHECK(!MakeAlike(table, true, angle, birth) && angle == 3);   // the hole is there already
}

static void Structures() {
    CraterWire c;
    c.map = 200;
    c.radius = 40;
    const double in[3] = {30, 0, 0}, out[3] = {300, 0, 0};
    CHECK(!TakenTooEarly({}, 200, in));                        // the table knows of none: an old one
    CHECK(TakenTooEarly({c}, 200, in));
    CHECK(!TakenTooEarly({c}, 200, out) && !TakenTooEarly({c}, 100, in));
    CraterWire second = c;
    second.open = 1;
    CHECK(!TakenTooEarly({c, second}, 200, in) && !TakenTooEarly({second, c}, 200, in));   // the open one took it
    c.gone = 1;
    CHECK(!TakenTooEarly({c}, 200, in));
}

// A truck that drives uphill, its nose raised by some degrees: forward is y.
static void OnAVehicle() {
    const auto on = [](double degrees, double forward, double up) {
        const double a = degrees * 3.14159265358979 / 180;
        const float axes[9] = {1, 0, 0, 0, float(std::cos(a)), float(std::sin(a)), 0, float(-std::sin(a)), float(std::cos(a))};
        const double origin[3] = {4000, -2000, 100};
        const double at[3] = {4000, -2000 + forward * axes[4] + up * axes[7], 100 + forward * axes[5] + up * axes[8]};
        return OnTop(at, origin, axes);
    };
    for (const double slope : {-35., -14., 0., 14., 25., 35.}) {
        CHECK(!on(slope, 2.5, 0) && !on(slope, -2.5, 0));      // on the ground before and behind it
        CHECK(on(slope, 2.5, 1) && on(slope, -2.5, 1));        // at both ends of the bed
    }
    // Rolled over to the right, on level ground: a truck 2.4 m wide and 2.5 m high, and a bike 0.6 m wide and 1.1 m high.
    const auto rolled = [](double degrees, double beside, double up) {
        const double a = degrees * 3.14159265358979 / 180;
        const float axes[9] = {float(std::cos(a)), 0, float(-std::sin(a)), 0, 1, 0, float(std::sin(a)), 0, float(std::cos(a))};
        const double origin[3] = {4000, -2000, 100}, at[3] = {4000 + beside, -2000, 100 + up};
        return OnTop(at, origin, axes);
    };
    for (const auto [half, high] : {std::pair{1.2, 2.5}, std::pair{0.3, 1.1}}) {
        for (const double beside : {-1.4, 1.4, 3.}) {
            CHECK(!rolled(90, beside, -half) && !rolled(-90, beside, -half));       // on its side, he stands on the ground beside it
            CHECK(!rolled(180, beside, -high));                                     // on its roof
        }
        CHECK(rolled(90, 0.5, half) && rolled(-90, -0.5, half));                    // he stands on it
        CHECK(rolled(180, 0.5, 0) && rolled(180, -0.5, -0.3));
    }
    const float turned[9] = {0, -1, 0, 1, 0, 0, 0, 0, 1};                           // its nose to +x
    const double origin[3] = {4000, -2000, 100};
    const auto within = [&](double x, double y) { const double at[3] = {4000 + x, -2000 + y, 100.2}; return Within(at, origin, turned); };
    CHECK(within(0, 0) && within(3, 1) && within(-3, -1) && !within(0, 2.5) && !within(5, 0));
}

static void Hits() {
    CHECK(Counts(true, 0) && !Counts(true, 100));              // an enemy's vehicle hits, and does not push
    CHECK(!Counts(false, 0) && !Counts(false, 100));           // a friend's does neither
}
static void Creators() {
    CHECK_EQ(CreatorOf(kNobody, true, 0), 0);                  // the host's own, from his save
    CHECK_EQ(CreatorOf(kNobody, false, 0), kNobody);           // somebody else's, from his save
    CHECK_EQ(CreatorOf(3, true, 0), 3);
    CHECK_EQ(CreatorOf(0, false, 0), 0);                       // the host's, while his copy is away
}
int main() { Creators(); Hits(); Areas(); ComingBack(); TwoAtOnce(); Structures(); OnAVehicle(); std::printf("ok\n"); }
