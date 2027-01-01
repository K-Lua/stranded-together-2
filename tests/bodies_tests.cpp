// When a character is given back, and whose headgear a guest wears.
#include "check.hpp"
#include "mod/features/players_rules.hpp"

using namespace st2;
using players::Brought;
using players::Unused;

static void GivenBack() {
    Unused u(1000);
    CHECK(!u.Over(1000, false));
    CHECK(!u.Over(60999, false));
    CHECK(u.Over(61000, false));
    u.Use(61000);                                   // wanted again in the last moment
    CHECK(!u.Over(61000, false) && !u.Over(120999, false) && u.Over(121000, false));
    Unused loading(0);                              // a long loading screen, or a body that is still being taken out, is no time without use
    for (u64 t = 0; t <= 300000; t += 1000) CHECK(!loading.Over(t, true));
    CHECK(!loading.Over(359999, false) && loading.Over(360000, false));
}
static void ComesLate() {
    using players::Slow;
    Slow s;
    s.Asked(5000);
    CHECK(!s.Late(5000) && !s.Late(64999) && !s.Again(64999));
    CHECK(s.Late(65000) && !s.Again(65000));        // drawn as Sam from here on
    CHECK(s.Late(125000) && s.Again(125000));
    s.Asked(125000);                                // nobody vanishes for another minute because he was asked for anew
    CHECK(s.Late(125001) && !s.Again(125001) && s.Again(245000));
    s.There();
    s.Asked(300000);
    CHECK(!s.Late(300001));
}
static void HostsHat() {
    const Guid mask{1, 1}, hat{2, 2}, cap{3, 3};
    Brought b;
    u64 t = 100000;
    const auto look = [&](const std::set<Guid>& on, u64 ms) { for (u64 end = t + ms; t < end; t += 100) b.Look(on, t); };
    b.World(7);
    CHECK(b.Is(mask) && b.Is(cap));                 // nothing was looked at yet
    look({hat}, 300);
    look({mask, hat}, 6000);                        // the game put the mask on a little late
    CHECK(b.Is(mask) && b.Is(hat) && !b.Is(cap));
    look({}, 2000);                                 // off and on again by the game
    look({mask, hat}, 1000);
    CHECK(b.Is(mask) && b.Is(hat));
    look({hat, cap}, 5000);                         // the mask came off, his own cap went on
    CHECK(!b.Is(mask) && b.Is(hat) && !b.Is(cap));
    look({mask, hat, cap}, 6000);                   // the same mask by his own hand
    CHECK(!b.Is(mask) && b.Is(hat) && !b.Is(cap));
    b.World(7);                                     // a journey in the same world, and the hat is on him late
    look({}, 1000);
    t += 60000;
    look({}, 1000);
    look({mask, hat, cap}, 6000);
    CHECK(!b.Is(mask) && b.Is(hat) && !b.Is(cap));
    b.World(8);                                     // the host's save again
    CHECK(b.Is(cap));
    look({}, 6000);
    CHECK(!b.Is(mask) && !b.Is(hat));
}

static void MountsGo() {
    using players::MountTable;
    MountTable m;
    CHECK(m.Step(1000, true, true) == MountTable::fine && m.Step(2000, true, false) == MountTable::fine);
    CHECK(m.Step(3000, false, true) == MountTable::let_go && m.Step(3016, false, true) == MountTable::wait);
    CHECK(m.Step(3032, true, true) == MountTable::wait);                 // another one at the same place: what hung is not gone yet
    CHECK(m.Step(3499, false, true) == MountTable::wait && m.Step(3500, false, false) == MountTable::wait);
    CHECK(m.Step(9000, false, false) == MountTable::wait && m.Step(9016, false, true) == MountTable::renew);     // the local Sam was away
}
static void OneMoment() {
    players::FaultMoments f;
    CHECK(f.Another(1000) && !f.Another(1000) && !f.Another(1016) && !f.Another(2999));     // four pieces in one frame or two
    CHECK(f.Another(3000) && !f.Another(4999) && f.Another(5000));                          // it goes on: each counts
}
int main() {
    GivenBack();
    ComesLate();
    HostsHat();
    MountsGo();
    OneMoment();
    std::puts("ok");
    return 0;
}
