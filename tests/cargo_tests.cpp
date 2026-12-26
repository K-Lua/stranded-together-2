// The cargo's decisions: what a carrier is called, what counts as moved, whose equipment ends when.
#include "check.hpp"
#include "mod/features/cargo_rules.hpp"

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
int main() { Names(); Rolls(); Taken(); Equipment(); std::printf("ok\n"); }
