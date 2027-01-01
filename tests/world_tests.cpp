// Places and craters without a game (native/mod/features/world_rules.hpp).
#include "check.hpp"
#include "mod/features/enemies_rules.hpp"
#include "mod/features/ride_rules.hpp"
#include "mod/features/vehicle_rules.hpp"
#include "mod/features/world_rules.hpp"
#include "mod/features/world_tar_rules.hpp"
#include "mod/features/world_slow_rules.hpp"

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
    CHECK(!LeftUnfinished(true, true, 119000) && !LeftUnfinished(true, false, 119000));     // he is at it, or about to say that it is done
    CHECK(LeftUnfinished(false, false, 0) && !LeftUnfinished(false, true, 5000));           // he left: as soon as the copy has come to rest
    CHECK(LeftUnfinished(true, false, 120000) && LeftUnfinished(false, true, 120000));      // not for ever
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
    ride::Controls off = c;
    off.dark = true;
    CHECK(!d.dark && ride::Unpack(ride::Pack(off)).dark && ride::Unpack(ride::Pack(off)).flags == 0x100 && ride::Differ(ride::Pack(c), ride::Pack(off)));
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
static void Tar() {
    tar::Wire w{{1, 2, 3}, 4, 200}, moved = w, bad = w;
    moved.pos[0] += 0.5;
    bad.pos[1] = std::nan("");
    CHECK(tar::Sane(w) && !tar::Sane(bad) && !tar::Sane({}) && !tar::Told(w, w) && tar::Told(w, moved));
    bad = w; bad.range = 500;
    CHECK(!tar::Sane(bad) && std::abs(tar::Radius(10) - 10.15f) < 0.001f);
}
static void SlowMotion() {
    const float still[3] = {1, 1, 1}, slowed[3] = {0.1f, 0.1f, 1};
    CHECK(slow::Shared(1.5f, still, true) && slow::Shared(0.45f, slowed, false) && slow::Shared(8.5f, still, true));      // a takedown, a hit, the last one of a camp
    CHECK(!slow::Shared(10000, slowed, false) && !slow::Shared(3e9f, slowed, false) && !slow::Shared(1, still, false));   // choosing a weapon, a stance, nothing at all
    slow::Wire w, bad;
    w.seconds = 1.5f;
    CHECK(slow::Sane(w) && !slow::Sane(bad));
    bad = w; bad.scale[0] = 0; CHECK(!slow::Sane(bad));                                                                    // the world would stand still
    bad = w; bad.seconds = std::nanf(""); CHECK(!slow::Sane(bad));
    bad = w; bad.seconds = 1e6f; CHECK(!slow::Sane(bad));
    bad = w; bad.pos[0] = std::nan(""); CHECK(!slow::Sane(bad));

    w.name = slow::kNoName;
    std::vector<std::pair<PlayerId, slow::Wire>> due(4, {PlayerId{1}, w});
    due[0].second.name = due[1].second.name = due[2].second.name = 5;
    due[1].first = 2;
    slow::NotBegun(due, PlayerId{1}, 5);                                 // over before it began here: his of that name, no other
    CHECK(due.size() == 2 && due[0].first == 2 && due[1].second.name == slow::kNoName);
    const PlayerId one = 1, two = 2;
    std::map<std::pair<PlayerId, u32>, u32> theirs;
    theirs[{one, 5u}] = 70; theirs[{two, 5u}] = 71; theirs[{one, 6u}] = 72; theirs[{one, slow::kNoName}] = 73;
    slow::Ours(theirs, 5);
    slow::Ours(theirs, slow::kNoName);
    CHECK(theirs.size() == 2 && theirs.contains({one, 6u}) && theirs.contains({one, slow::kNoName}));
}
static void Landed() {
    const double at[3] = {100, 200, 30}, near_by[3] = {100.1, 200, 30}, off[3] = {100, 200.3, 30};
    const float rows[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, bit[9] = {1, 0.03f, 0, -0.03f, 1, 0, 0, 0, 1}, fell[9] = {1, 0, 0, 0, 0, 1, 0, -1, 0};
    CHECK(SamePlace(at, rows, near_by, rows) && SamePlace(at, rows, at, bit) && !SamePlace(at, rows, off, rows) && !SamePlace(at, rows, at, fell));
    const double none[3] = {std::nan(""), 0, 0};
    CHECK(SamePlace(none, rows, none, rows));                        // nothing to put right by: left alone
}
static void Resting() {
    CHECK(RestAgain(true, 0.5, 0, 0, 0) && RestAgain(true, 0, 0.2f, 0, 0) && !RestAgain(true, 0.2, 0, 0, 0));
    CHECK(!RestAgain(false, 1, 0, 1000, 0) && RestAgain(false, 1, 0, 5000, 2) && !RestAgain(false, 1, 0, 5000, 3) && !RestAgain(false, 0.2, 0, 60000, 0));
    CHECK(!RestAgain(false, 9, 0, 5000, 0) && RestAgain(false, 9, 0, 31000, 3));
}
static void HitsTold() { CHECK(Told(true, true) && Told(true, false) && Told(false, false) && !Told(false, true)); }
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
// Trains on a line of 1000 m, in two games that began at different times.
static void TrainsInStep() {
    CHECK(Ahead(10, 60, 1000, false) == 50 && Ahead(10, 60, 1000, true) == -50);
    CHECK(Ahead(990, 20, 1000, false) == 30 && Ahead(20, 990, 1000, true) == 30);          // over the end, it begins again at the first stop
    CHECK(Behind({100, 10, 0}, {150, 10, 0}, 1000, false, 10) == 5 && Behind({100, 0, 3}, {100, 0, 8}, 1000, false, 10) == 5);
    const auto same = SameTrains({{950, 10, 0}, {200, 10, 0}, {600, 10, 0}}, {{30, 10, 0}, {280, 10, 0}, {680, 10, 0}}, 1000, false);
    CHECK((same == std::vector<int>{0, 1, 2}));
    CHECK(SameTrains({{1, 0, 0}}, {{1, 0, 0}, {5, 0, 0}}, 1000, false).empty() && SameTrains({}, {}, 1000, false).empty());
    CHECK(TrainPace(0.2f, false) == 1 && TrainPace(60, false) == 3 && TrainPace(-60, false) == 0.1f && TrainPace(60, true) == 1.4f);

    // Two games: the same train, one 12 s late. It waits 5 s at each of the stops, which lie 200 m apart.
    struct Game { Train t; int stop; } a{{0, 0, 0}, 1}, b = a;
    const auto step = [](Game& g, float dt) {
        if (g.t.at >= static_cast<float>(g.stop) * 200) {
            g.t.speed = 0; g.t.waited += dt;
            if (g.t.waited < 5) return;
            if (g.stop == 5) { g.t.at = 0; g.stop = 0; }
            ++g.stop; g.t.waited = 0;
            return;
        }
        g.t.speed = 10;
        g.t.at = std::min(g.t.at + 10 * dt, static_cast<float>(g.stop) * 200);
    };
    for (int i = 0; i < 12 * 30; ++i) step(a, 1 / 30.f);
    float pace = 1;
    for (int i = 0; i < 60 * 30; ++i) {
        if (i % 8 == 0) pace = TrainPace(Behind(b.t, a.t, 1000, false, 10), false);
        step(a, 1 / 30.f);
        step(b, pace / 30.f);
    }
    CHECK(std::fabs(Behind(b.t, a.t, 1000, false, 10)) < 0.6f);
}
static void Stores() {
    const Amounts full{{100, 50}}, took{{-30, 0}}, left = Plus(full, took);
    CHECK((left == Amounts{{70, 50}}) && (Less(left, full) == took) && took.any() && !Amounts{}.any());
    const Amounts meanwhile = Plus(left, {{-20, 10}});         // a friend takes and brings something
    CHECK((Undone(meanwhile, took) == Amounts{{80, 60}}));     // not 100 and 50, as the game would have it
    CHECK((Plus(left, {{-90, 0}}) == Amounts{{0, 50}}));       // two take the same at once: never below nothing
    Amounts owed{{40, 0, 5}};
    CHECK((Settle({{0, 9, 5}}, owed) == Amounts{{0, 0, 5}}) && (owed == Amounts{{40}}));
    CHECK((Settle({{100, 9}}, owed) == Amounts{{40}}) && !owed.any() && !Settle({{60, 9}}, owed).any());
    Purse mine;
    CHECK(mine.Now(1, 500) == 0);
    mine.Note(1, 500, 510, 30);
    mine.Note(1, 500, 900, 80);
    CHECK(mine.Now(1, 500) == 80 && mine.Now(2, 1000) == 80);          // the host played on from a later save
    CHECK(mine.Now(2, 600) == 30 && mine.Now(2, 505) == 0);            // he went back
    CHECK(mine.Now(3, 1000) == 80);                                    // and then on from the later one after all, before anything was noted
    mine.Note(2, 600, 610, 40);
    CHECK(mine.had.size() == 2 && mine.Now(2, 600) == 40 && mine.Now(3, 1000) == 40);
    for (u32 i = 0; i < 1000; ++i) mine.Note(2, 600, 700 + i, static_cast<i32>(i));
    CHECK(mine.had.size() == 200 && mine.Now(2, 600) == 999);
    Purses p;
    p.of[0xFFFFFFFFFFFFFFFFull].had = {{0xFFFFFFFFFFFFFFFEull, 0xFFFFFFFFu, 0}};
    p.of[7].had = {{1, 2, 3}, {4, 5, 1234}};
    const std::string text = p.Text();
    const auto same = Purses::Parse(text);
    CHECK(same && same->Text() == text && same->of.size() == 2 && same->of.at(7).Now(4, 0) == 1234 && Purses::Parse(Purses{}.Text())->of.empty());
    CHECK(!Purses::Parse("") && !Purses::Parse(text.substr(0, text.size() - 6)) && !Purses::Parse("st2 crystals 1\n7 1 1 -3\nend\n") && !Purses::Parse("st2 crystals 1\nx\nend\n"));
    CHECK(InOrder(false, 0, 7) == Word::counts && InOrder(true, 7, 8) == Word::counts && InOrder(true, 8, 8) == Word::again && InOrder(true, 8, 10) == Word::early);
    const std::map<u32, u32> heard{{5, 8}};
    CHECK(InOrder(true, HeardBefore(heard, 6, 1), 2) == Word::early && InOrder(true, HeardBefore(heard, 6, 1), 1) == Word::counts);      // the first was lost
    CHECK(InOrder(true, HeardBefore(heard, 5, 1), 9) == Word::counts && InOrder(true, HeardBefore(heard, 5, 1), 8) == Word::again);
}
int main() { Tar(); Landed(); SlowMotion(); Stores(); TrainsInStep(); SavedBeside(); OnTheRoof(); HitsTold(); Resting(); Together(); Creators(); Hits(); Areas(); ComingBack(); TwoAtOnce(); Structures(); Tracks(); OnAVehicle(); std::printf("ok\n"); }
