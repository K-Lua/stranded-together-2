// The cargo's decisions: what a carrier is called, what counts as moved, whose equipment ends when.
#include <random>

#include "check.hpp"
#include "mod/features/cargo_flight_rules.hpp"
#include "mod/features/cargo_owned.hpp"
#include "simnet.hpp"

using namespace st2;
using namespace st2::cargo;

static State On(u8 type, u64 carrier, u8 slot = 1) { State s; s.where = kCarrier; s.ctype = type; s.carrier = carrier; s.slot = slot; return s; }
static State Lies(double x, u16 area = 1) { State s; s.where = kGround; s.area = area; s.pos[0] = x; return s; }

static void Names() {
    constexpr u8 kTruck = 6;
    CarrierNames host, a, b;
    host.Reset(true, 7); a.Reset(false, 8); b.Reset(false, 9);
    for (CarrierNames* n : {&host, &a, &b}) n->Common(100);
    CHECK_EQ(host.NameOf(100, kTruck), 100);
    CHECK_EQ(a.NameOf(100, kTruck), 100);
    CHECK_EQ(a.HereOf(100, kTruck), 100);
    // Everybody built a truck since, and every game gave it the number 101.
    const u64 of_a = a.NameOf(101, kTruck), of_b = b.NameOf(101, kTruck), of_host = host.NameOf(101, kTruck);
    CHECK(of_a != 101 && of_b != 101 && of_a != of_b);
    CHECK_EQ(of_host, 101);
    CHECK_EQ(a.HereOf(of_a, kTruck), 101);
    CHECK_EQ(a.HereOf(101, kTruck), 0);          // the host's 101 is not this game's
    CHECK_EQ(b.HereOf(of_a, kTruck), 0);
    CHECK(a.Mine(of_a, kTruck) && !a.Mine(100, kTruck));
    // The host's game has a's truck as 205, and found out by the place. From then on it is the same truck however far it drives.
    host.Learn(of_a, 205);
    CHECK_EQ(host.HereOf(of_a, kTruck), 205);
    CHECK_EQ(host.NameOf(205, kTruck), of_a);
    // The host had already called it 205 for another piece: that piece keeps its name, and nothing has moved.
    a.Learn(205, 101);
    State now = On(kTruck, a.NameOf(101, kTruck));
    a.Keep(On(kTruck, 205), now);
    CHECK_EQ(now.carrier, 205);
    CHECK(!PlaceDiffers(On(kTruck, 205), now, 0.1));
    now = On(kTruck, a.NameOf(100, kTruck));
    a.Keep(On(kTruck, 205), now);
    CHECK_EQ(now.carrier, 100);                  // truly another truck
    // A porter has the same number in every game, so it is never renamed.
    CHECK_EQ(a.NameOf(777, 2), 777);
    CHECK_EQ(a.HereOf(777, 2), 777);
    // What was named by hand is not common because a later look finds it.
    a.Common(101);
    CHECK_EQ(a.NameOf(101, kTruck), of_a);
    a.Reset(false, 10);
    CHECK_EQ(a.HereOf(of_a, kTruck), 0);
}
static void Rolls() {
    const State put = Lies(10);
    CHECK(!Moved(put, Lies(10.5), put.pos));
    CHECK(!Moved(Lies(11.5), Lies(11.9), put.pos));
    CHECK(Moved(Lies(11.9), Lies(12.1), put.pos));   // by small steps, but away
    CHECK(Moved(put, Lies(10.1, 2), put.pos));
    CHECK(Moved(put, On(6, 1), put.pos));
}
static void Taken() {
    const State lay = Lies(10);
    State me;
    me.where = kPlayer;
    me.holder = 3;
    CHECK(JustTaken(Lies(10.4), lay, me));          // it only settled
    CHECK(!JustTaken(Lies(14), lay, me));           // somebody else carried it off: it is not here
    CHECK(!JustTaken(lay, State{}, me));            // refused by the host
    CHECK(!JustTaken(Lies(10.4), lay, Lies(10.2)));
    CHECK(JustTaken(On(6, 1), On(6, 1), me));
    CHECK(!JustTaken(On(6, 2), On(6, 1), me));
}
static void Equipment() {
    State s;
    s.where = kPlayer;
    s.flags = kGearCopy;
    const u64 mine = MadeId(3, 7), other = MadeId(4, 7);
    CHECK(CopyStands(s, true, mine, 3) && !CopyStands(s, true, other, 3) && !CopyStands(s, false, mine, 3));
    CHECK(!CopyEnded(s, true, false) && CopyEnded(s, false, true) && !CopyEnded(s, false, false));
    CHECK(EndsWithPlayer(s, mine, 3) && !EndsWithPlayer(s, other, 3));
    s.where = kCarrier;
    CHECK(EndsWithPlayer(s, mine, 3));           // in a locker as well
    s.where = kGone;
    s.reason = kLeft;
    CHECK(CopyEnded(s, true, false) && !CopyStands(s, true, mine, 3) && !EndsWithPlayer(s, mine, 3));
    s.reason = kVanished;
    CHECK(!CopyEnded(s, true, false));           // used up: it does not come back
    s.flags = 0;
    CHECK(!CopyEnded(s, false, true));           // cargo is no equipment
}
static void Births() {
    const u32 one = BirthMark(5, 1, 100);
    CHECK_EQ(one, BirthMark(5, 1, 100));         // the same piece, whatever number its player has by now
    CHECK(one && one != BirthMark(6, 1, 100) && one != BirthMark(5, 2, 100) && one != BirthMark(5, 1, 101));
}
static void Carts() {
    State folded, open;
    folded.where = open.where = kGround;
    open.open = 1;
    CHECK(PlaceDiffers(folded, open, 0.1));      // unfolded where it stands: that is news
    State tied = open;
    tied.open |= kTied;
    CHECK(PlaceDiffers(open, tied, 0.1));
    folded.where = open.where = kPlayer;
    CHECK(!PlaceDiffers(folded, open, 0.1));     // on a back it is folded, whatever is noted
    // A cart left standing says something once a second. That is no slow line: pulled again it must not be shown a second late.
    Lag still, slow;
    for (int i = 0; i < 60; ++i) still.Heard(20, 1000);
    for (int i = 0; i < 60; ++i) slow.Heard(20, 300);
    CHECK(still.ms() < 120 && slow.ms() > 300);
}
// A throw at 9 m/s, 4 up, turning; flat ground at 0 swallows most of the speed.
struct Ball {
    Moment m;
    Ball() { m.pos[0] = -500; m.pos[2] = 278.5; m.vel[0] = 9; m.vel[2] = 4; m.spin[1] = 6; }
    void Step(double ms, double g = 9.81) {
        const double s = ms / 1000;
        m.ms += ms;
        m.vel[2] -= static_cast<float>(g * s);
        for (int i = 0; i < 3; ++i) m.pos[i] += m.vel[i] * s;
        const float a = static_cast<float>(m.spin[1] * s), c = std::cos(a), n = std::sin(a);
        for (int r = 0; r < 9; r += 3) { const float x = m.rot[r], z = m.rot[r + 2]; m.rot[r] = c * x + n * z; m.rot[r + 2] = c * z - n * x; }
        if (m.pos[2] < 277 && m.vel[2] < 0) { m.pos[2] = 277; m.vel[2] *= -0.3f; m.vel[0] *= 0.5f; m.spin[1] *= 0.5f; if (std::abs(m.vel[2]) < 0.3f) m = Still(m); }
    }
    static Moment Still(Moment m) { for (int i = 0; i < 3; ++i) m.vel[i] = m.spin[i] = 0; return m; }
};
static void Down() {
    State lay = Lies(10), mine;
    mine.where = kPlayer;
    CHECK(StillStands(Lies(10), lay) && !StillStands(Lies(12), lay));
    State gone = lay;
    gone.where = kGone;
    CHECK(!StillStands(gone, gone));
    CHECK(ByHand(lay, mine, false) && ByHand(mine, Lies(10), false));       // whatever he has or had in his hands
    CHECK(ByHand(lay, Lies(12), true) && !ByHand(lay, Lies(12), false) && !ByHand(lay, Lies(10.2), true));
    CHECK(!ByHand(gone, lay, true));
    CHECK(!ByHand(On(2, 1), On(2, 2), true) && ByHand(On(6, 1), On(6, 2), true));   // porters reload by themselves
}
static void Trucks() {
    State s = On(6, 99);
    bool sure;
    const std::vector<Seen> two{{1, false, 7}, {2, false, 1}};
    CHECK(Which(two, 0, s, sure) == 1 && sure);
    CHECK(Which(two, 1, s, sure) == 0);                                     // known already, wherever it is by now
    CHECK(Which({{1, false, 2}, {2, false, 1}}, 0, s, sure) == 1 && !sure);
    CHECK(Which({{1, false, 9}}, 0, s, sure) == -1);
    s.driver = 3;                                                           // half a kilometre on since the state was written
    CHECK(Which({{1, false, 1}, {2, true, 500}}, 0, s, sure) == 1 && sure);
    CHECK(Which({{1, false, 1}, {2, false, 90}}, 0, s, sure) == 0 && !sure);   // his truck is not here yet: not to be remembered
}
static void Wire() {
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> any(-1, 1);
    for (int n = 0; n < 20000; ++n) {
        float r[9], back[9];
        for (float& v : r) v = any(rng);
        if (n < 9) { std::fill_n(r, 9, 0.0f); r[n % 3] = n & 1 ? 1.0f : -1.0f; r[3 + (n + 1 + n / 3 % 2) % 3] = n & 2 ? 1.0f : -1.0f; }      // half turns too
        Upright(r);
        UnpackTurn(PackTurn(r), back);
        CHECK(Turned(r, back) < 0.005f);
    }
    std::deque<Moment> way;
    Tale tale;
    Ball b;
    for (int i = 0; i < 6; ++i) { way.push_back(b.m); tale.Add(b.m); b.Step(33); }
    CHECK(tale.Due(0, 50));
    const FlightWire w = tale.Tell(77, 200, 165, false);
    CHECK(!tale.Due(200, 50) && tale.Due(215, 50));
    const u8* p = reinterpret_cast<const u8*>(&w);
    FlightWire r;
    CHECK(FromBytes(Bytes(p, p + w.size()), r));
    CHECK(!FromBytes(Bytes(p, p + w.size() - 1), r) && !FromBytes(Bytes(p, p + 20), r) && !FromBytes({}, r));
    FlightWire bad = w;
    bad.ms = NAN;
    CHECK(!FromBytes(Bytes(reinterpret_cast<u8*>(&bad), reinterpret_cast<u8*>(&bad) + bad.size()), r));
    bad = w;
    bad.count = 100;
    CHECK(!FromBytes(Bytes(reinterpret_cast<u8*>(&bad), reinterpret_cast<u8*>(&bad) + w.size()), r));
    CHECK(w.count < 6);                          // the free flight needs few of them, and all are seen where they were
    Way there;
    there.Add(w);
    there.Add(w);                                // the same again adds nothing
    Moment m;
    for (const Moment& is : way) {
        CHECK(there.At(is.ms, m));
        CHECK(Dist(m.pos, is.pos) < 0.02 && Turned(m.rot, is.rot) < 0.06f && std::abs(m.vel[0] - is.vel[0]) < 0.01f);
    }
    CHECK(Dist(m.pos, way.back().pos) < 0.002);
    CHECK(!there.At(way.back().ms + 40, m));     // nothing was heard so far ahead
    CHECK(!there.Over(way.back().ms + 40));
    CHECK_EQ(Pause(1, 1), 50);
    CHECK_EQ(Pause(4, 7), 50);
    CHECK(Pause(20, 7) > 200 && Pause(40, 49) <= 250);
}
// The other game: another frame rate, moments that come in packets with some lost, a physics step after each time the body was put.
static double Flies(double frame, int lose, bool silent, double pause = 50) {      // bytes a second, with the head the replica puts before it
    Ball own;
    Tale way;
    Way there;
    Moment piece, to;
    Glide glide;
    Lag lag;
    Behind late;
    Rest rest;
    constexpr float local[16] = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 0.1f, 0.2f, 0.3f, 1};
    bool here = false, over = false;
    double worst = 0, step = 0, own_step = 0, next = 0, clock = 0, told = 0, rolled = 0;
    int packet = 0;
    std::deque<std::pair<double, FlightWire>> mail;       // 30 ms on their way
    std::vector<Moment> was_at;                 // his own, every ms
    const bool smooth = !silent && pause < 100;
    for (; clock < 6000; clock += frame) {
        while (own.m.ms + 1 <= clock) { const Moment was = own.m; was_at.push_back(was); own.Step(1); own_step = std::max(own_step, Dist(was.pos, own.m.pos) * frame); }
        if (clock >= next && !over) {
            next = clock + 28;
            way.Add(own.m);
            over = rest.Step(clock, own.m);
            if (over || way.Due(clock, pause)) {
                const FlightWire w = way.Tell(1, 200, clock, over);
                told += static_cast<double>(w.size()) + 30;
                rolled = clock;
                if ((!lose || ++packet % lose || over) && !(silent && clock > 300 && clock < 700)) mail.push_back({clock + 30, w});
            }
        }
        for (; !mail.empty() && mail.front().first <= clock; mail.pop_front()) {
            const FlightWire& w = mail.front().second;
            lag.Heard(clock - w.ms, there.empty() ? 66 : w.ms - there.last().ms);
            there.Add(w);
        }
        const double shown = clock - late.Step(clock + 1, 60, lag.ms());
        const float s = static_cast<float>(frame / 1000);
        const Moment before = piece;
        if (shown < 0) continue;
        if (there.At(shown, to)) {
            if (here) glide.Step(piece.pos, s, to);
            piece = to;
            double pos[3];
            float rot[9];
            BodyBefore(to, local, s, pos, rot);
            for (int i = 0; i < 3; ++i) CHECK(std::abs(pos[i] + to.vel[i] * s - to.pos[i] - (0.1 * to.rot[i] + 0.2 * to.rot[3 + i] + 0.3 * to.rot[6 + i])) < 1e-3);
            CHECK(std::abs(rot[0] - to.rot[3]) < 1e-5f && std::abs(rot[3] + to.rot[0]) < 1e-5f && std::abs(rot[8] - to.rot[8]) < 1e-5f);
        } else if (!here) piece = to;            // put to the first place that was told
        else {                                   // no news: its own physics
            glide.Alone();
            piece.vel[2] -= 9.81f * s;
            for (int i = 0; i < 3; ++i) piece.pos[i] += piece.vel[i] * s;
        }
        if (here) step = std::max(step, Dist(before.pos, piece.pos));
        here = true;
        if (smooth) worst = std::max(worst, Dist(piece.pos, was_at[static_cast<std::size_t>(shown)].pos));
    }
    CHECK(over && here && glide.done() && there.Over(clock - 400));
    CHECK(step < own_step * 1.35);
    CHECK(worst < (lose ? 0.25 : 0.12));         // next to where it hit the ground; in the air it is 2 cm
    CHECK(Dist(piece.pos, own.m.pos) < 2e-3 && Turned(piece.rot, own.m.rot) < 0.01f);
    return told * 1000 / rolled;
}
static void Flight() {
    Wire();
    for (const double frame : {8.0, 16.7, 33.3, 50.0}) {
        CHECK(Flies(frame, 0, false) < 4000);
        CHECK(Flies(frame, 3, false) < 4000);
        CHECK(Flies(frame, 0, true) < 4000);
        CHECK(Flies(frame, 0, false, 250) < 1200);
    }
    Rest rest;
    Moment m;
    m.vel[2] = 1;
    CHECK(!rest.Step(0, m));
    m.vel[2] = 0.01f;                            // the top of its way
    CHECK(!rest.Step(33, m) && !rest.Step(300, m));
    m.vel[2] = -1;
    CHECK(!rest.Step(333, m));
    m.vel[2] = 0;
    CHECK(!rest.Step(600, m) && rest.Step(700, m));
    Lag lag;
    for (int i = 0; i < 100; ++i) lag.Heard(150, 50);
    CHECK(std::abs(lag.ms() - 215) < 1);
    lag.Heard(5000, 50);
    CHECK(lag.ms() < 260);
    Behind behind;
    CHECK_EQ(behind.Step(1000, 60, 120), 60);    // with the arm
    for (double ms = 1000, last = 60; ms < 3000; ms += 10) {
        const double body = std::fmod(ms, 300) < 150 ? 60 : 110, now = behind.Step(ms, body, ms < 2500 ? 120 : 90);
        CHECK(now - last < 1.51 && now - last > -0.51);      // the body's delay jumps, the piece does not
        last = now;
        if (ms == 2000) CHECK(now == 120);
    }
}
// Eight players, the host's line takes 2 Mbit/s and is full already (or 50, to see what a piece costs): four pieces fly at once, one the host's and three of guests. The players' places and the
// table must not get older for it, and the pieces must be seen where they are.
static void Narrow(double mbit) {
    using namespace st2::sim;
    constexpr u8 kFlies = 13;
    World w(8, 21);
    w.net.weather = {0.02, 0, 30, 20};
    w.net.lines[100].rate = mbit * 1e6 / 8;
    for (unsigned i = 0; i < 8; ++i) {           // as the features define them
        w.R(i).Register(kPose, {"body", 1, true, true, 33, 4, {}});
        w.R(i).Register(kThing, {"cargo", 1, false, false, 100, 1, {}});
        w.R(i).Register(kFlies, {"cargo flight", 1, true, true, 33, 0.5f, {}});
    }
    for (unsigned k = 1; k <= 300; ++k) w.R(0).Create(MakeKey(kThing, k));
    CHECK(w.Until(30000, [&] { return w.AllIn(); }));
    struct Seen { double pose = 0, pose_worst = 0, table = 0, table_worst = 0, up = 0, off = 0, off_worst = 0, first = 0, first_worst = 0, step = 0; };
    const auto phase = [&](std::size_t pieces, u32 round) {
        std::vector<u64> pose, table;
        std::vector<double> off, first;
        std::vector<Ball> balls(pieces);
        std::vector<Tale> tales(pieces);
        std::vector<Way> ways(pieces * 8);
        std::vector<Rest> rests(pieces);
        std::vector<std::vector<Moment>> own(pieces);
        std::vector<Moment> shown(pieces * 8);
        std::vector<Glide> glides(pieces * 8);
        std::vector<char> landed(pieces);
        const u64 up = w.net.up[100], t0 = w.net.now;
        double step = 0;
        w.Run(3000, [&] {
            const double ms = static_cast<double>(w.net.now - t0);
            const auto stamp = [&](std::size_t size) { Bytes b(size, static_cast<u8>(w.net.rng())); std::memcpy(b.data(), &w.net.now, 8); return b; };
            const auto age = [&](unsigned i, u8 type, std::vector<u64>& to) {
                w.R(i).ForEach(type, [&](const Object& o) { u64 v; if (o.owner != w.R(i).self() && o.at(0).size() > 8) { std::memcpy(&v, o.at(0).data(), 8); to.push_back(w.net.now - v); } });
            };
            for (unsigned i = 0; i < 8; ++i) {
                const ObjKey k = MakeKey(kPose, MadeId(w.R(i).self(), 0));
                w.R(i).Create(k);
                w.R(i).Set(k, 0, stamp(250));
                age(i, kPose, pose);
            }
            if (w.net.now % 100 < 4) for (unsigned n = 1; n <= 5; ++n) w.R(0).Set(MakeKey(kThing, n), 0, stamp(90));      // what others do with cargo meanwhile
            for (unsigned i = 1; i < 8; ++i) for (unsigned n = 1; n <= 5; ++n) {
                u64 v;
                const Object* o = w.R(i).Find(MakeKey(kThing, n));
                if (o && o->at(0).size() > 8) { std::memcpy(&v, o->at(0).data(), 8); table.push_back(w.net.now - v); }
            }
            for (std::size_t p = 0; p < pieces; ++p) {
                const unsigned by = static_cast<unsigned>(p * 2);
                const ObjKey k = MakeKey(kFlies, MadeId(w.R(by).self(), round));
                for (int n = 0; n < 4; ++n) { own[p].push_back(balls[p].m); balls[p].Step(1); }
                if (!landed[p] && (tales[p].empty() || balls[p].m.ms - tales[p].last().ms >= 28)) {
                    tales[p].Add(balls[p].m);
                    landed[p] = rests[p].Step(ms, balls[p].m);
                    if (landed[p] || tales[p].Due(ms, Pause(pieces, 7))) {
                        const FlightWire f = tales[p].Tell(p, 200, ms, landed[p] != 0);
                        w.R(by).Create(k);
                        w.R(by).Set(k, 0, &f, f.size());
                    }
                }
                for (unsigned i = 0; i < 8; ++i) {
                    if (i == by) continue;
                    Way& way = ways[p * 8 + i];
                    FlightWire f;
                    if (const Object* o = w.R(i).Find(k); o && FromBytes(o->at(0), f)) { if (way.empty()) first.push_back(ms); way.Add(f); }
                    if (w.net.now % 32 >= 4 || ms < 200 || way.empty()) continue;       // his frames
                    Moment& at = shown[p * 8 + i];
                    const Moment before = at;
                    Moment to;
                    if (way.At(ms - 200, to) || !at.ms) { if (at.ms) glides[p * 8 + i].Step(at.pos, 0.032f, to); at = to; }        // as far behind as bodies are drawn on such a line
                    else {                       // no news: its own physics
                        glides[p * 8 + i].Alone();
                        at.vel[2] -= 9.81f * 0.032f;
                        for (int c = 0; c < 3; ++c) at.pos[c] += at.vel[c] * 0.032;
                        at.pos[2] = std::max(at.pos[2], 277.0);
                    }
                    at.ms = ms;
                    if (before.ms) step = std::max(step, Dist(before.pos, at.pos));
                    off.push_back(Dist(at.pos, own[p][static_cast<std::size_t>(ms - 200)].pos));
                }
            }
        });
        for (std::size_t p = 0; p < pieces; ++p) w.R(static_cast<unsigned>(p * 2)).Remove(MakeKey(kFlies, MadeId(w.R(static_cast<unsigned>(p * 2)).self(), round)));
        w.Run(500);
        const auto part = [](auto& v, double q) { if (v.empty()) return 0.0; std::sort(v.begin(), v.end()); return static_cast<double>(v[static_cast<std::size_t>(static_cast<double>(v.size() - 1) * q)]); };
        return Seen{part(pose, 0.5), part(pose, 0.99), part(table, 0.5), part(table, 0.99), static_cast<double>(w.net.up[100] - up) / 3500, part(off, 0.5), part(off, 0.99), part(first, 0.5), part(first, 1), step};
    };
    phase(0, 0);                                 // the line's pace is found
    phase(0, 0);
    Seen none, four;
    for (u32 n = 1; n <= 10; ++n) for (Seen* to : {&none, &four}) {
        const Seen s = phase(to == &none ? 0 : 4, n);
        for (double Seen::*v : {&Seen::pose, &Seen::pose_worst, &Seen::table, &Seen::table_worst, &Seen::up, &Seen::off, &Seen::off_worst, &Seen::first, &Seen::first_worst}) to->*v += s.*v / 10;
        to->step = std::max(to->step, s.step);
    }
    const Seen all[] = {none, four};
    for (const Seen& s : all) std::printf("%.0f Mbit/s, 8 players, %s in flight: %.0f kB/s up; places %.0f ms old, 99 %% below %.0f; table %.0f, below %.0f; pieces off their way %.3f m, below %.3f, first news %.0f ms, worst %.0f, largest step %.2f m\n",
        mbit, &s == &all[0] ? "nothing" : "four pieces", s.up, s.pose, s.pose_worst, s.table, s.table_worst, s.off, s.off_worst, s.first, s.first_worst, s.step);
    CHECK(four.pose < none.pose * 1.1 && four.pose_worst < none.pose_worst * 1.1);
    CHECK(four.table < none.table * 1.3 && four.table_worst < none.table_worst * 1.1);
    CHECK(four.off < 0.06 && four.off_worst < 1 && four.step < 0.8 && four.first_worst < 250);
    if (mbit > 10) CHECK((four.up - none.up) / 28 < 3);      // kB/s for each piece and receiver, half of the time in the air
}
static void Rows() {
    Kind kind;
    kind.name = 7;
    State porter = On(2, 55), truck = On(6, 55);
    const u64 a = RowHash(1, kind, porter), b = RowHash(1, kind, truck);
    for (State* s : {&porter, &truck}) { s->pos[0] += 100; ++s->rev; }
    CHECK(RowHash(1, kind, porter) == a && RowHash(1, kind, truck) != b);
    porter.slot = 2;
    CHECK(RowHash(1, kind, porter) != a);
    porter = On(2, 56);
    CHECK(RowHash(1, kind, porter) != a);
    kind.mission = 3;                            // whose order it is counts as well
    CHECK(RowHash(1, kind, On(2, 55)) != a);
}
// A guest's things while he is away.
static void Belongings() {
    const u64 order = 5ull << 32 | 7;
    const auto thing = [](u64 net, u64 host_id, u64 mission = 0, u8 flags = 0, u8 slot = 1) { Owned o; o.net = net; o.st.where = kPlayer; o.st.holder = 1; o.st.slot = slot; o.st.flags = flags; o.st.ammo[2] = 9; o.kind.name = 77; o.kind.host_id = host_id; o.kind.mission = mission; return o; };
    const std::vector<Owned> all = {thing(10, 10), thing(MadeId(1, 5), 60), thing(MadeId(1, 6), 0, 0, kGearCopy, 12)};
    OwnedHead h, back;
    h.campaign = 5; h.life = 6; h.at[1] = {{1, 2, 3}, 4, 1};
    Bytes b = PackOwned(h, all);
    const auto again = UnpackOwned(b, back);
    CHECK(again && again->size() == 3 && back.campaign == 5 && back.life == 6 && back.at[1].pos[1] == 2 && back.at[1].known && !back.at[0].known && OwnedMark(*again) == OwnedMark(all) && (*again)[2].st.ammo[2] == 9);
    CHECK(UnpackOwned(PackOwned(h, {}), back) && !UnpackOwned({}, back));
    b[b.size() - 3] ^= 1; CHECK(!UnpackOwned(b, back));
    b[b.size() - 3] ^= 1; b.pop_back(); CHECK(!UnpackOwned(b, back));
    b = PackOwned(h, all);
    b[offsetof(OwnedHead, at) + 1] ^= 1; CHECK(!UnpackOwned(b, back));                                                // the place counts as well
    b = PackOwned(h, all);
    b.erase(b.begin() + offsetof(OwnedHead, at), b.begin() + offsetof(OwnedHead, sum)); CHECK(!UnpackOwned(b, back));   // another layout
    std::vector<Owned> worn = all; worn[0].st.cond[1] = 3; CHECK(OwnedMark(worn) == OwnedMark(all));
    worn[0].st.slot = 4; CHECK(OwnedMark(worn) != OwnedMark(all));

    State ground = Lies(3), his = thing(10, 10).st, shelf = On(kShelf, 9);
    CHECK(HowBack(all[0], &ground, true, 50) == Back::take && HowBack(all[0], &ground, false, 50) == Back::take);      // it lay where he was
    CHECK(HowBack(all[0], &his, true, 50) == Back::leave && HowBack(all[0], &shelf, false, 50) == Back::leave);        // somebody has it
    CHECK(HowBack(all[0], nullptr, true, 50) == Back::leave && HowBack(all[0], nullptr, false, 50) == Back::leave);    // used up meanwhile: not a second time
    CHECK(HowBack(all[1], nullptr, false, 50) == Back::make && HowBack(all[1], &ground, false, 50) == Back::make);     // the save is older; that number is another piece now
    CHECK(HowBack(all[1], nullptr, true, 50) == Back::leave && HowBack(thing(60, 60, order), nullptr, false, 50) == Back::leave);
    CHECK(HowBack(all[2], nullptr, true, 50) == Back::make && HowBack(all[2], nullptr, false, 50) == Back::make);      // what he wore is in no save
    // put away while he is not here
    const double at[3] = {7, 8, 9};
    const State away = Stow(his, at, 4), out = LaidOut(away);
    CHECK(Stowed(away) && !Stowed(his) && !Stowed(ground) && away.area == 4 && away.pos[2] == 9 && Mend(ground));
    CHECK(out.where == kGround && out.area == 4 && out.pos[0] == 7 && out.holder == 0 && !PlaceDiffers(out, LaidOut(Stow(out, at, 4)), 0));
    CHECK(HowBack(all[0], &away, true, 50) == Back::take && HowBack(all[1], &away, false, 50) == Back::take);          // also of a world before the load: not twice
    CHECK(HowBack(thing(60, 60, order), &away, false, 50) == Back::take && OfAnOrder(thing(60, 60, order).kind) && !OfAnOrder(all[0].kind));
    using Flags8 = std::vector<bool>;
    const u16 area = Lies(1).area;
    const State two = Lies(2);
    LeftAt left[2] = {{{two.pos[0], two.pos[1], two.pos[2]}, area, 1}, {}};
    CHECK(Heap({}, left) == Flags8{} && Heap({Lies(3)}, left) == Flags8{true});
    CHECK((Heap({Lies(100), Lies(1), Lies(2), Lies(3), Lies(2, 2)}, left) == Flags8{false, true, true, true, false}));       // one carried off, one in the other area
    CHECK((Heap({Lies(100), Lies(101), Lies(102)}, left) == Flags8{false, false, false}));                                    // the host brought all of it home
    std::swap(left[0], left[1]);
    CHECK((Heap({Lies(100), Lies(1)}, left) == Flags8{false, true}));                                                         // either place
    left[1].known = 0;
    CHECK(Heap({Lies(2)}, left) == Flags8{false});
    const State in = InHisHands(thing(1, 1, 0, 0, 9).st, 3, 200);
    CHECK(in.where == kPlayer && in.holder == 3 && in.slot == 1 && in.area == 200);
}

// The host's word about a piece, as it may come from a game that means harm.
static void Foreign() {
    for (int where = 0; where < 256; ++where) { State s; s.where = static_cast<u8>(where); CHECK(Mend(s) == (where <= kGone)); }
    State s = Lies(12.5);
    s.pos[1] = std::nan("");
    s.pos[2] = -1e300;
    s.cond[0] = std::numeric_limits<float>::infinity();
    s.cond[1] = 70;
    CHECK(Mend(s) && s.pos[0] == 12.5 && s.pos[1] == 0 && s.pos[2] == 0 && s.cond[0] == 0 && s.cond[1] == 70);
}

static void Unloadable() {
    LoadStuck s;
    const auto run = [&](u64 ms, int waiting, int without, bool loading = false) { int n = 0; for (u64 t = 0; t < ms; t += 16) n += s.Step(16, waiting, without, loading); return n; };
    CHECK_EQ(run(179000, 1, 1), 0);
    CHECK_EQ(run(2000, 1, 1), 1);                       // one that never comes, once
    CHECK_EQ(run(600000, 0, 0), 0);                     // played for a while
    CHECK_EQ(run(600000, 5, 1), 0);                     // the others still wait for something else
    CHECK_EQ(run(600000, 3, 3, true), 0);               // a slow disk
    CHECK_EQ(run(179000, 3, 3), 0);
    CHECK_EQ(run(179000, 2, 2), 0);                     // one came: from the start
    CHECK_EQ(run(2000, 2, 2), 1);
    LoadStuck still;
    int n = 0;
    for (int i = 0; i < 20; ++i) n += still.Step(60000, 1, 1, false);
    CHECK_EQ(n, 0);                                     // twenty looks are not three minutes, however long each took
}
int main() { Unloadable(); Foreign(); Belongings(); Names(); Rolls(); Taken(); Equipment(); Births(); Carts(); Down(); Trucks(); Rows(); Flight(); Narrow(2); Narrow(50); std::printf("ok\n"); }
