// The campaign's decisions: which world this is, whose count stands, which levels still give a reward.
#include "check.hpp"
#include "mod/features/campaign_rules.hpp"

using namespace st2;
using campaign::Turn;

static void HostLoads() {
    Turn t;
    CHECK(t.Step(0, 7, 0, false, true) == Turn::world && t.loading);
    CHECK(t.Step(20000, 7, 0, false, true) == Turn::same && t.loading);        // the title, for long
    CHECK(t.Step(20016, 7, 1, true, true) == Turn::world && !t.loading);
    CHECK(t.Step(20032, 7, 1, true, true) == Turn::same);
    CHECK(t.Step(30000, 7, 1, false, true) == Turn::same && !t.loading);       // a journey: the campaign goes on
    CHECK(t.Step(31000, 7, 2, true, true) == Turn::area && !t.loading);
    CHECK(t.Step(40000, 8, 2, true, true) == Turn::world && t.loading);        // a load: the old world still stands
    CHECK(t.Step(40016, 8, 2, true, true) == Turn::same && t.loading);
    CHECK(t.Step(40032, 8, 2, false, true) == Turn::same && t.loading);
    CHECK(t.Step(70000, 8, 3, true, true) == Turn::world && !t.loading);
    CHECK(t.Step(80000, 9, 3, true, true) == Turn::world && t.loading);        // asked for, and never done
    CHECK(t.Step(89999, 9, 3, true, true) == Turn::same && t.loading);
    CHECK(t.Step(90001, 9, 3, true, true) == Turn::world && !t.loading);
}
static void GuestLoads() {
    Turn t;
    CHECK(t.Step(0, 0, 0, false, false) == Turn::same && t.loading);
    CHECK(t.Step(9000, 0, 1, false, false) == Turn::world && t.loading);       // it is in, the transfer has not said so yet
    CHECK(t.Step(9016, 7, 1, true, false) == Turn::world && !t.loading);
    CHECK(t.Step(20000, 0, 1, false, false) == Turn::world && t.loading);      // the host plays another one
    CHECK(t.Step(30000, 8, 2, true, false) == Turn::world && !t.loading);
    CHECK(t.Step(40000, 0, 2, false, false) == Turn::world && t.loading);      // his last save after a death: the same world again
    CHECK(t.Step(50000, 8, 3, true, false) == Turn::world && !t.loading);
}
static void Counts() {
    CHECK(campaign::HigherCount(5, 6, 7));
    CHECK(!campaign::HigherCount(5, 6, 6));
    CHECK(!campaign::HigherCount(5, 7, 6));
    CHECK(!campaign::HigherCount(5, 4, 7));                          // it went down there: the host's value stands
    CHECK(!campaign::HigherCount(5, 6, 5000));                       // a number that names something
    CHECK(!campaign::HigherCount(-2147483647, 5, 2147483647));
}
static void Levels() {
    CHECK_EQ(campaign::RewardedUpTo(1, 2, 2), 2);                    // set back and up again: nothing to give
    CHECK_EQ(campaign::RewardedUpTo(1, 2, 4), 2);                    // 3 and 4 are new
    CHECK_EQ(campaign::RewardedUpTo(1, 1, 2), 1);
    CHECK_EQ(campaign::RewardedUpTo(2, 3, 3), 3);                    // the points were enough for 3 while the table said 2: 3 gave its reward then
    CHECK_EQ(campaign::RewardedUpTo(3, 3, 1), 3);                    // back: nothing is raised
}
static void Waking() {
    // As a run showed it: death, scene, the Seam, two scenes with a moment between them, a load, the last scene, the world.
    campaign::Waking w;
    u64 t = 100000;
    const auto run = [&](u64 ms, bool dead, bool scene, bool world) { for (const u64 end = t + ms; t < end; t += 100) w.Step(t, dead, scene, world); return w.on; };
    CHECK(!run(5000, false, false, true) && !run(3000, false, true, false));           // no death: a scene is nobody's own
    CHECK(run(6900, true, false, false) && run(5200, false, true, false) && run(60000, true, false, false));
    CHECK(run(7900, false, true, false) && run(100, true, false, false) && run(100, false, true, false));
    CHECK(run(1700, false, false, false) && run(4800, false, true, false));
    CHECK(run(500, false, false, true) && !run(1000, false, false, true));             // the world for a second: over, not 10 s later
    CHECK(!run(3000, false, true, false));                                             // the story scene he starts then is everybody's
    CHECK(run(2000, true, false, false) && run(8000, false, false, false));            // the last save instead of the Seam
    CHECK(run(1500, false, false, true) && !run(1500, false, false, true));
    CHECK(run(2000, true, false, false) && run(5000, false, true, false) && run(500, false, false, true) && run(6700, false, true, false));    // half a second of world between two
    CHECK(run(2000, true, false, false) && run(8000, false, false, false));            // a save that begins in the private room
    CHECK(!run(300000, false, false, true) && !run(3000, false, true, false));         // the scene that plays as he leaves it is everybody's
}
static void InTheDark() {
    using D = campaign::Dark;
    D::Sight s;
    const auto stays = [&](D& d, u64& t, u64 ms) { for (const u64 end = t + ms; t < end; t += 250) if (const auto a = d.Step(t, s); a != D::wait) return a; return D::wait; };
    u64 t = 1000;
    D other;                                                         // a place of the other map: back, and if that leads into it again: stopped
    s.free = s.known = true;
    CHECK_EQ(stays(other, t, 9900), D::wait);
    CHECK_EQ(stays(other, t, 500), D::back);
    t += 3000;
    CHECK_EQ(stays(other, t, 11000), D::stop);
    t += 200000;
    CHECK_EQ(stays(other, t, 11000), D::back);                        // much later, another time
    s.known = false;
    D fresh;
    CHECK_EQ(stays(fresh, t, 11000), D::stop);                        // nobody knows where it stood
    s.known = s.place = s.others = true;
    D far;                                                           // the others watch it, far away on this map: taken there, once
    CHECK_EQ(stays(far, t, 1900), D::wait);
    CHECK_EQ(stays(far, t, 500), D::fetch);
    CHECK_EQ(stays(far, t, 57000), D::wait);
    CHECK_EQ(stays(far, t, 1500), D::back);                          // that did not help
    D dead;
    s.free = false;
    CHECK_EQ(stays(dead, t, 31000), D::back);                         // the dead and who is in his room are not taken anywhere
    s.ended = true;
    D missed;
    CHECK_EQ(missed.Step(t, s), D::jump);                            // the others are through: no scene for him
    s = {.place = true, .free = true, .known = true};
    D near;                                                          // the scene is his own: its place loads in time
    CHECK_EQ(stays(near, t, 40000), D::wait);
    near.Over();
    CHECK_EQ(stays(near, t, 40000), D::wait);
}
static void WhoIsWaitedFor() {
    using E = campaign::Expected;
    const auto until = [](const E& e) { u64 t = 0; while (t < 100000 && !campaign::NotExpected(t, e)) t += 100; return t; };
    CHECK_EQ(until({}), 8100u);                                      // his game does not get to it
    CHECK_EQ(until({.map = true}), 0u);
    CHECK_EQ(until({.map = true, .cut = true, .dark = true}), 0u);   // in the dark on the other map
    CHECK_EQ(until({.remote = true}), 0u);
    CHECK_EQ(until({.away = true}), 1100u);
    CHECK_EQ(until({.cut = true}), 8100u);                           // in another scene, however long that is
    CHECK_EQ(until({.cut = true, .dark = true}), 15100u);
    CHECK_EQ(until({.cut = true, .same = true}), 100000u);           // it begins here
}
static void WhereTheOthersAre() {
    CHECK(campaign::SameEvent(false, 10000, 9000));                  // announced after his game began to wait
    CHECK(campaign::SameEvent(false, 10000, 15000));                 // his order came a little later than their scene
    CHECK(!campaign::SameEvent(false, 10000, 190000));               // begun three minutes before his own next scene
    CHECK(campaign::SameEvent(true, 10000, 190000));                 // a later part of theirs
}
static void OnTheShelf() {
    CHECK(campaign::LeftOnShelf(50000, 50000) && campaign::LeftOnShelf(60000, 50000));             // on his way out
    CHECK(!campaign::LeftOnShelf(70000, 50000) && !campaign::LeftOnShelf(50000, 0));               // long gone, or never there
}
static void SinceTheLoad() {
    using campaign::NewsSinceLoad;
    CHECK(NewsSinceLoad(true, true, false, false) && NewsSinceLoad(true, true, false, true));      // the save has another value
    CHECK(!NewsSinceLoad(true, true, true, false));
    CHECK(NewsSinceLoad(true, false, false, false) && !NewsSinceLoad(true, false, false, true));   // the save does not have it
    CHECK(!NewsSinceLoad(false, false, false, false) && !NewsSinceLoad(false, true, false, false));
}
int main() {
    WhoIsWaitedFor();
    WhereTheOthersAre();
    SinceTheLoad();
    OnTheShelf();
    Waking();
    InTheDark();
    HostLoads();
    GuestLoads();
    Counts();
    Levels();
    std::printf("ok\n");
}
