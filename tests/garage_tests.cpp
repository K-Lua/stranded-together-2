// The garages without a game (native/mod/features/vehicle_garage_rules.hpp).
#include "check.hpp"
#include "mod/features/vehicle_garage_rules.hpp"

using namespace st2;
using namespace st2::garage;

static Kept Bike(u32 place, u32 colour = 0) { Kept k; k.place = place; k.bits = 2; k.colour = colour; return k; }
static Wish Say(u32 run, u32 seq, Deed what, u64 id, Kept kept = {}, u64 vehicle = 0, u32 token = 0) { return {1, run, 1, seq, what, id, kept, vehicle, token}; }

struct World {                         // the vehicles that stand in it
    std::map<u64, bool> there;
    int asked = 0;
    Answer operator()(u64 vehicle, u32 token) {
        ++asked;
        if (!vehicle) return token == 99 ? Answer::later : Answer::yes;
        const auto v = there.find(vehicle);
        if (v == there.end() || !v->second) return Answer::no;
        v->second = false;
        return Answer::yes;
    }
};
static std::optional<bool> Hear(Ledger& l, const Wish& w, World& world, bool* counted = nullptr) {
    bool fresh = false;
    const auto r = l.Hear(w, [&](u64 v, u32 t) { return world(v, t); }, fresh);
    if (counted) *counted = fresh;
    return r;
}

static void Once() {
    Ledger l;
    World w;
    w.there[7] = true;
    bool fresh = false;
    CHECK(Hear(l, Say(1, 1, kPut, 100, Bike(5), 7), w, &fresh) == true && fresh && l.rows.size() == 1 && !w.there[7]);
    CHECK(Hear(l, Say(1, 1, kPut, 100, Bike(5), 7), w, &fresh) == true && !fresh && l.rows.size() == 1 && w.asked == 1);    // the answer was lost
    CHECK(!Hear(l, Say(1, 3, kTake, 100), w) && l.rows.size() == 1);                          // the one before has not come
    CHECK(Hear(l, Say(1, 2, kTake, 100), w, &fresh) == true && fresh && l.rows.empty());
    CHECK(Hear(l, Say(1, 2, kTake, 100), w, &fresh) == true && !fresh);                       // one vehicle, however often he asks
    CHECK(Hear(l, Say(1, 3, kTake, 100), w) == false);
}
static void TwoAtOnce() {
    Ledger l;
    World w;
    w.there[7] = true;
    l.rows[50] = Bike(5);                                                                 // from the host's save
    CHECK(Hear(l, Say(1, 1, kTake, 50), w) == true);
    CHECK(Hear(l, Say(2, 1, kTake, 50), w) == false);
    CHECK(Hear(l, Say(2, 1, kTake, 50), w) == false && Hear(l, Say(1, 1, kTake, 50), w) == true);
    CHECK(Hear(l, Say(1, 2, kPut, 60, Bike(5), 7), w) == true);                               // both store the same one: it is there once
    CHECK(Hear(l, Say(2, 2, kPut, 61, Bike(5), 7), w) == false && l.rows.size() == 1);
    CHECK(Hear(l, Say(1, 3, kDrop, 60), w) == true && Hear(l, Say(2, 3, kTake, 60), w) == false && l.rows.empty());
}
static void Later() {
    Ledger l;
    World w;
    CHECK(!Hear(l, Say(1, 1, kPut, 10, Bike(5), 0, 99), w));                                  // built a moment ago: the host's game still makes it
    CHECK(!Hear(l, Say(1, 2, kTake, 10), w) && l.rows.empty());
    CHECK(Hear(l, Say(1, 1, kPut, 10, Bike(5), 0, 3), w) == true && Hear(l, Say(1, 2, kTake, 10), w) == true);
    Wish late = Say(9, 6, kPut, 11, Bike(5));                                                 // his game talked to this host before he loaded
    late.first = 5;
    CHECK(!Hear(l, late, w));
    late.seq = 5;
    CHECK(Hear(l, late, w) == true);
}
static void Changes() {
    Ledger l;
    World w;
    l.rows[1] = Bike(5);
    CHECK(Hear(l, Say(1, 1, kChange, 1, Bike(5, 3)), w) == true && l.rows[1].colour == 3);
    Kept train = Bike(6, 3);
    train.state = kOnTrain;
    CHECK(Hear(l, Say(1, 2, kChange, 1, train), w) == true && l.rows[1].place == 6 && l.rows[1].state == kOnTrain);
    Kept truck = Bike(6);
    truck.bits = 1;
    CHECK(Hear(l, Say(1, 3, kChange, 1, truck), w) == false && Hear(l, Say(1, 4, kChange, 2, Bike(5)), w) == false);
    train.state = kOut;
    CHECK(Hear(l, Say(1, 5, kPut, 3, train), w) == false && Hear(l, Say(1, 6, kPut, 0, Bike(5)), w) == false && l.rows.size() == 1);
    w.there[7] = true;
    CHECK(Hear(l, Say(1, 7, kDrop, 0, {}, 7), w) == true && !w.there[7] && Hear(l, Say(2, 1, kDrop, 0, {}, 7), w) == false);      // recycled where it stood
    CHECK(Lasting(kSentTo) && Lasting(kOfOthers) && !Lasting(kFree) && !Lasting(kNear) && Outside(kOut) && Outside(kNear) && !Outside(kStored));
}
static void Loaded() {
    Kept old = Bike(5);
    old.time = 1;
    Kept other = Bike(5);
    other.time = 2;
    Kept truck = Bike(5);
    truck.bits = 1;
    CHECK((Pair({old, other}, {other, old}) == std::vector<int>{1, 0}));                      // twins by their time
    CHECK((Pair({Bike(5, 1), Bike(5, 2)}, {Bike(5, 9), Bike(5, 1)}) == std::vector<int>{1, 0}));   // painted since the save
    CHECK((Pair({truck, Bike(6)}, {Bike(5), Bike(5)}) == std::vector<int>{-1, -1}));
    CHECK((Pair({Bike(5), Bike(5)}, {Bike(5)}) == std::vector<int>{0, -1}) && Pair({}, {old}).empty());
}
int main() { Once(); TwoAtOnce(); Later(); Changes(); Loaded(); std::printf("ok\n"); }
