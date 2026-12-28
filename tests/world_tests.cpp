// Places and craters without a game (native/mod/features/world_rules.hpp).
#include "check.hpp"
#include "mod/features/enemies_rules.hpp"
#include "mod/features/ride_rules.hpp"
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

static void Tracks() {
    const auto what = [](Track here, Track last, Track want, bool waiting = false) { return GuestTrack(here, last, want, waiting); };
    const Track gone{false, 0}, full{true, 100}, worn{true, 70};
    CHECK(what(gone, gone, gone) == TrackDo::nothing && what(full, full, full) == TrackDo::nothing);
    CHECK(what(full, gone, gone) == TrackDo::tell_done);       // this player finished it
    CHECK(what(full, full, gone, true) == TrackDo::nothing);   // told, and the table is not up to date yet
    CHECK(what(full, gone, full) == TrackDo::nothing);         // the host told it: no word back
    CHECK(what(full, full, gone) == TrackDo::take_back);       // the host's is gone
    CHECK(what(gone, gone, full) == TrackDo::finish);
    CHECK(what(worn, worn, full) == TrackDo::wear && what(full, worn, worn) == TrackDo::tell_mended);
    CHECK(what(full, worn, worn, true) == TrackDo::tell_mended);      // mended twice in a row: each time is told
    CHECK(what({true, 99.5f}, full, full) == TrackDo::nothing);       // his own rain, too little to matter
    CHECK(what({true, 98.5f}, full, full) == TrackDo::wear);
    CHECK(what(gone, full, full) == TrackDo::finish);          // his rain took it away, the host's did not

    CHECK(!TrackMoved({true, 99}, full) && TrackMoved({true, 98}, full) && TrackMoved(gone, worn) && !TrackMoved({false, 5}, gone));
    CHECK(Mended(70, 20) == 90 && Mended(70, 50) == 100 && Mended(10, -20) == 0);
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
// Two in one truck: what the driver does arrives, and the way to the other seat is smooth.
static void SavedBeside() {
    static ride::PlayerRecord r{};
    r.vehicle = 0x0D00000000001234;
    const double truck[3] = {100, 200, 50};
    const float turned[9] = {0, -1, 0, 0.96f, 0, 0.28f, -0.28f, 0, 0.96f};      // it looks along +x, uphill
    CHECK(ride::InVehicle(r));
    ride::OnFoot(r, truck, turned);
    CHECK(!ride::InVehicle(r) && r.vehicle == ~0ull);
    CHECK(std::fabs(r.pos[0] - 100.96) < 1e-5 && std::fabs(r.pos[1] - 202.1) < 1e-5 && std::fabs(r.pos[2] - 50.58) < 1e-5);
    CHECK(r.axes[3] == 1 && r.axes[4] == 0 && r.axes[1] == -1 && r.axes[8] == 1 && r.axes[5] == 0);
    r.vehicle = 0x0300000000000001;
    CHECK(!ride::InVehicle(r));
}
static void Together() {
    const ride::Controls c{0.5f, -0.25f, -1.f, 1.5f, 0.8f, 0x100}, d = ride::Unpack(ride::Pack(c));
    CHECK(std::fabs(d.accel - c.accel) < 0.01f && std::fabs(d.lean - c.lean) < 0.01f && d.steer == -1 && std::fabs(d.scale - 1.5f) < 0.02f && std::fabs(d.throttle - 0.8f) < 0.01f && d.flags == 0x100);
    CHECK(ride::Unpack(ride::Pack({})).scale == 1 && ride::Pack({NAN, 9, -9, NAN, 0, 0x101}).lean == 127);
    CHECK(!ride::Differ(ride::Pack(c), ride::Pack(d)) && ride::Differ(ride::Pack(c), ride::Pack({})));
    CHECK(ride::SeatFree(true, false, 0) && !ride::SeatFree(false, false, 0) && !ride::SeatFree(true, true, 0) && !ride::SeatFree(true, false, 5));
    float before = 0;
    for (std::uint64_t ms = 0; ms <= 3000; ms += 16) {
        const float now = ride::Eased(ms, ride::kInFrom, ride::kInTo);
        CHECK(now >= before && now - before < 0.03f);
        before = now;
    }
    CHECK(before == 1 && ride::Eased(ride::kInFrom, ride::kInFrom, ride::kInTo) == 0);
}
// A bike that slid a metre on a slope is put back, but not for ever.
static void Resting() {
    CHECK(RestAgain(true, 0.5, 0, 0, 0) && RestAgain(true, 0, 0.2f, 0, 0) && !RestAgain(true, 0.2, 0, 0, 0));
    CHECK(!RestAgain(false, 1, 0, 1000, 0) && RestAgain(false, 1, 0, 5000, 2) && !RestAgain(false, 1, 0, 5000, 3) && !RestAgain(false, 0.2, 0, 60000, 0));
    CHECK(!RestAgain(false, 9, 0, 5000, 0) && RestAgain(false, 9, 0, 31000, 3));
}
// On the roof of a truck that drives and turns.
static void OnTheRoof() {
    const double at[3] = {10, 20, 5}, to[3] = {13, 24, 5.5};
    const float straight[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, left[9] = {0, 1, 0, -1, 0, 0, 0, 0, 1};      // a quarter turn to the left
    double p[3] = {10.5, 21, 7.6};
    CHECK(Aboard(p, at, straight));
    Along(at, straight, to, left, p);
    CHECK(std::fabs(p[0] - 12) < 1e-9 && std::fabs(p[1] - 24.5) < 1e-9 && std::fabs(p[2] - 8.1) < 1e-9 && Aboard(p, to, left));
    const double beside[3] = {12, 20, 7}, ground[3] = {10, 20, 5.1};
    CHECK(!Aboard(beside, at, straight) && !Aboard(ground, at, straight));
}
int main() { SavedBeside(); OnTheRoof(); Resting(); Together(); Creators(); Hits(); Areas(); ComingBack(); TwoAtOnce(); Structures(); Tracks(); OnAVehicle(); std::printf("ok\n"); }
