// The campaign's decisions: which world this is, whose count stands, which levels still give a reward.
#include <limits>

#include "check.hpp"
#include "mod/features/campaign_rules.hpp"

using namespace st2;
using campaign::Turn;

static void WhatGuestsSay() {
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    CHECK(campaign::SaneEarned(0) && campaign::SaneEarned(-300) && campaign::SaneEarned(50000));
    CHECK(!campaign::SaneEarned(std::numeric_limits<i32>::max()) && !campaign::SaneEarned(std::numeric_limits<i32>::min()) && !campaign::SaneEarned(1000001));
    CHECK(campaign::SanePlace({1893, -1650, 300}));
    CHECK(!campaign::SanePlace({nan, 0, 0}) && !campaign::SanePlace({0, inf, 0}) && !campaign::SanePlace({0, 0, -inf}) && !campaign::SanePlace({0, 0, 1e6}));
}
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
    const auto until = [](const E& e, u64 kept = 0) { u64 t = 0; while (t < 100000 && !campaign::NotExpected(t, t - std::min(t, kept), e)) t += 100; return t; };
    CHECK_EQ(until({}), 8100u);                                      // his game does not get to it
    CHECK_EQ(until({.map = true}), 0u);
    CHECK_EQ(until({.map = true, .cut = true, .dark = true}), 0u);   // in the dark on the other map
    CHECK_EQ(until({.remote = true}), 0u);
    CHECK_EQ(until({.away = true}), 1100u);
    CHECK_EQ(until({.cut = true}), 8100u);                           // in another scene, however long that is
    CHECK_EQ(until({.cut = true, .dark = true}), 15100u);
    CHECK_EQ(until({.cut = true, .same = true}), 100000u);           // it begins here
    CHECK_EQ(until({}, 7500), 15600u);                               // his world was dark for 7.5 s, or his own scene ended then: his game gets its time from there
    CHECK_EQ(until({.away = true}, 7500), 8600u);
    CHECK_EQ(until({.cut = true, .dark = true}, 7500), 22600u);
    CHECK_EQ(until({.cut = true}, 7500), 8100u);
}
static void DarkAndSlow() {
    CHECK(campaign::DarkForAMoment(true, true, 5000));               // the ground at the scene's place loads
    CHECK(!campaign::DarkForAMoment(true, true, 16000));             // that is no moment any more
    CHECK(!campaign::DarkForAMoment(true, false, 1000));             // to the other map
    CHECK(!campaign::DarkForAMoment(false, true, 1000));             // not in a scene: a load like any other
    CHECK(!campaign::Missed(true, 0, false));                        // still in the scene before, for however long
    CHECK(!campaign::Missed(false, 3000, false));                    // just out of it: his next one begins in a moment
    CHECK(campaign::Missed(false, 30000, false));                    // somewhere else
    CHECK(!campaign::Missed(false, 30000, true));                    // he was here before: nothing leads him back
}
// The menus after a scene that was left while a terminal's pages were being shut, as they stood in a real game.
static void StuckMenus() {
    using campaign::Menus;
    const Menus idle{}, open{0xA, 1, 0, 0}, shutting{0xA, 0, 2, 0}, half{0x2, 0, 2, 0}, loading{0x100A, 0, 2, 1}, map{0, 1, 0, 0};
    CHECK(idle.Idle() && map.Idle() && !open.Idle() && !shutting.Idle() && !half.Idle());
    CHECK(shutting.Locked() && !open.Locked() && !half.Locked() && !idle.Locked() && !loading.Locked());      // a load ends it by itself
    campaign::LockedMenus w;
    CHECK(!w.Step(1000, shutting, true) && !w.Step(10999, shutting, true) && w.Step(11000, shutting, true));
    CHECK(!w.Step(20000, shutting, false) && !w.Step(21000, shutting, true) && !w.Step(30999, shutting, true) && w.Step(31000, shutting, true));   // at a terminal it is as it should be
    CHECK(!w.Step(32000, idle, true) && !w.Step(33000, shutting, true));
    campaign::LeaveScene l;
    CHECK(l.Step(1000, true, idle) && l.Step(1000, true, map));                                                // as before
    CHECK(!l.Step(2000, true, open) && !l.Step(500000, true, open));                                           // he reads, or chooses
    CHECK(!l.Step(600000, true, shutting) && !l.Step(689999, true, shutting) && l.Step(690000, true, shutting));
    CHECK(!l.Step(700000, false, shutting) && !l.Step(700001, true, shutting) && l.Step(700002, true, idle));
}
static void StillHeld() {
    campaign::LeftLocked l;
    CHECK(!l.Step(1000, true, true) && !l.Step(60000, true, true));                                            // the game's own affair: the mod left nothing
    l.Left();
    CHECK(!l.Step(70000, true, false) && !l.Step(70016, true, true) && !l.Step(80015, true, true) && l.Step(80016, true, true));
    CHECK(!l.Step(80032, true, true) && !l.Step(200000, true, true));                                          // once
    l.Left();
    CHECK(!l.Step(300000, true, true) && !l.Step(305000, true, false) && !l.Step(311000, true, true) && !l.Step(320999, true, true) && l.Step(321000, true, true));   // another scene came
    l.Left();
    CHECK(!l.Step(400000, false, true) && !l.Step(400016, true, true) && !l.Step(500000, true, true));         // the game ended it itself: a later one is not ours
}
// When does a scene that the mod started let go of him? f(t) is the picture that shows, after(t) whether the others are in it still.
static void Held() {
    const auto left = [](auto frame, auto others, bool choice = false, u64 pause = 0) {
        campaign::HeldScene h;
        h.Begin(1000);
        for (u64 t = 0; t < 200000; t += 16) if (h.Step(1000 + t, 7, frame(t), pause && t % pause < 16, others(t), choice)) return t / 1000;
        return u64{999};
    };
    const auto loop = [](u64 t) { return static_cast<int>(t / 33 % 16) + 1; };
    const auto gaps = [](u64 t) { const int f = static_cast<int>(t / 33 % 18); return f < 16 ? f : -1; };
    const auto film = [](u64 t) { return static_cast<int>(t / 33); };
    const auto still = [](u64) { return 5; };
    const auto nobody = [](u64) { return false; };
    const auto for_a_minute = [](u64 t) { return t < 60000; };
    CHECK(left(still, nobody) == 30 && left(still, for_a_minute) == 30);               // as before
    CHECK(left(loop, nobody) == 90 && left(gaps, nobody) == 90);                       // it waits for what never comes here, or for a button: time to press it
    const u64 later = left(loop, for_a_minute);
    CHECK(later >= 149 && later <= 150);                                                 // not while somebody else waits with him
    CHECK(left(film, nobody) == 999);                                                   // a long scene that he sees alone, to its end
    CHECK(left(loop, nobody, true) == 999);                                             // he has not chosen yet
    CHECK(left(loop, nobody, false, 20000) == 999);                                     // the pause menu begins it anew
}
static void Brought() {
    campaign::BroughtFacts b;
    for (u32 i = 0; i < campaign::BroughtFacts::kMost; ++i) { CHECK(b.Room(1) && b.Room(1)); b.Took(1); }      // asked as often as one likes
    CHECK(!b.Room(1) && b.Room(2));
    b.Clear();
    CHECK(b.Room(1));
}
static void LostCargo() {
    CHECK(campaign::IsLost(0x0000000710000001) && campaign::IsLost(0x0000400712000007) && campaign::IsLost(0x0000200710000003));
    CHECK(!campaign::IsLost(0x0000000700000000) && !campaign::IsLost(0x0000000110000001));       // no number; an order of the story
    CHECK(!campaign::IsLost(0x0010000710000001) && !campaign::IsLost(0x0000800710000001));       // a piece of one; from the online service
    CHECK_EQ(campaign::LostRange(0x0000000710000005), 0);
    CHECK_EQ(campaign::LostRange(0x0000400713000005), 3);
}
static void StepsOfAnOrder() {
    using campaign::StepAct;
    using campaign::StepWait;
    const campaign::StepSight ready{true, true}, delayed{true, true, true}, closed{true, true, false, false}, not_here{false, true}, over{false, false};
    // Looks every 500 ms for so long, switches when told to, and the game does nothing about it. The last answer.
    const auto run = [](StepWait& w, u64& t, u64 ms, const campaign::StepSight& s, unsigned* tries = nullptr) {
        StepAct a = StepAct::wait;
        for (const u64 to = t + ms; t < to; t += 500) if ((a = w.Look(t, s)) == StepAct::change) { w.Tried(t); if (tries) ++*tries; }
        return a;
    };
    CHECK(StepWait{}.Look(5, ready) == StepAct::change);
    CHECK(StepWait{}.Look(5, over) == StepAct::write);               // the order is over, or never ran: only the memory of it is left
    { StepWait w; u64 t = 1000; CHECK(run(w, t, 120000, not_here) == StepAct::wait && w.Look(t, ready) == StepAct::change); }     // its first step must find its fact unset
    { StepWait w; CHECK(w.Look(1000, closed) == StepAct::wait && w.Look(61000, ready) == StepAct::change); }                      // seen once, then a minute in a scene
    { StepWait w; u64 t = 1000; CHECK(run(w, t, 120000, delayed) == StepAct::wait && w.Look(t, ready) == StepAct::change); }      // the game puts it off for two minutes
    { StepWait w; u64 t = 1000; unsigned n = 0; CHECK(run(w, t, 14000, ready, &n) != StepAct::write && n == 5 && run(w, t, 3000, ready) == StepAct::write); }
    { StepWait w; u64 t = 1000; CHECK(run(w, t, 14000, closed) == StepAct::wait && run(w, t, 3000, closed) == StepAct::write); }  // the step around it never comes
    { StepWait w; u64 t = 1000; unsigned n = 0; run(w, t, 15000, closed); run(w, t, 60000, delayed); CHECK(run(w, t, 1000, ready, &n) != StepAct::write && n == 1); }  // and when it came late: tried first
}
static void StepsOnlyOnce() {
    using campaign::StepOnce;
    {   // a slow player: the others began and finished it while his game had put it off
        StepOnce s;
        s.Table(100, true, 1, true);
        s.Table(100, false, 1, true);
        CHECK(!s.Script(1000) && !s.Script(1001));                   // twice in the game's queue
        CHECK(s.Script(60000) && s.knew() == 1);                     // it begins a second time in the same order: news
    }
    { StepOnce s; s.Table(100, false, 1, true); CHECK(!s.Script(1000)); } // he never even heard that it was on
    {   // he only came later, and it is still on
        StepOnce s;
        s.Table(100, true, 1, true);
        CHECK(!s.Through());                                         // it has to begin here
        s.Followed(true);
        CHECK(s.Script(1000) && s.Through());
        s.Table(100, false, 1, true);
        CHECK(s.Script(90000));                                      // his script had come to it: this is another begin
    }
    {   // followed, finished, and only then his script comes to it
        StepOnce s;
        s.Table(100, true, 1, true);
        s.Followed(true);
        s.Table(100, false, 1, true);
        s.Followed(false);
        CHECK(!s.Script(1000));
    }
    {   // his own begin: the others hear of it, it is over here before the host has answered
        StepOnce s;
        CHECK(s.Script(1000) && s.knew() == 0);
        s.Table(100, true, 1, true);
        CHECK(s.Through());
        s.Table(100, false, 1, true);
        CHECK(!s.Through() && s.Script(20000) && s.knew() == 1);
    }
    {   // begun here and ended here, nobody was told; then another player begins it: it has to begin here too
        StepOnce s;
        CHECK(s.Script(1000));
        s.Followed(false);
        s.Table(100, true, 1, true);
        CHECK(!s.Through());
    }
    {   // the next run of the order: what belongs to the last one is forgotten, what the others began before it starts here is not
        StepOnce s;
        s.Table(100, false, 1, true);
        s.OrderStarts();
        CHECK(s.Script(1000));
        StepOnce n;
        n.Table(100, true, 1, false);
        n.Table(100, false, 1, false);
        n.OrderStarts();
        CHECK(!n.Script(1000));
        n.OrderStarts();
        CHECK(n.Script(1001));
    }
    {   // a loaded world
        StepOnce s;
        s.Base(true, 7, true);
        CHECK(s.Through());
        s.Table(100, false, 7, true);
        CHECK(s.Script(1000) && s.knew() == 7);
        s.Base(true, 7, false);
        CHECK(!s.Through());
        s.Base(false, 7, false);
        CHECK(s.Script(1000));
    }
    // A refused begin that was meant: the order stands still, and it is made up for.
    const auto stands = [](StepOnce& s, u64& t, u64 ms, bool waits = false, bool runs = true) { for (const u64 to = t + ms; t < to; t += 500) if (s.MakeUp(t, runs, waits)) return true; return false; };
    const auto followed = [] { StepOnce s; s.Table(1000, true, 1, true); s.Followed(true); s.Table(5000, false, 1, true); s.Followed(false); return s; };
    {   // only followed the first time, then his script alone begins it again
        StepOnce s = followed();
        u64 t = 60000;
        CHECK(!s.Script(t) && s.owed() && !stands(s, t, 14000) && stands(s, t, 2000));
        CHECK(!s.owed() && s.Script(t) && s.knew() == 1);            // the mod's own switch goes through, and is news
        CHECK(!campaign::LateBegin(false, 1, s.knew()));
    }
    {   // a later step is on: he is only late. The next one begins, and it is forgotten
        StepOnce s = followed(), next;
        next.Table(5000, true, 1, true);
        CHECK(next.OnSince(s));
        u64 t = 60000;
        CHECK(!s.Script(t) && !stands(s, t, 600000, true) && s.owed());
        s.Moved(t);
        CHECK(!s.owed() && !stands(s, t, 60000));
    }
    {   // one that has been on since before says nothing, nor one that the same script begins along with it
        StepOnce s = followed(), always;
        always.Table(500, true, 1, true);
        CHECK(!always.OnSince(s));
        u64 t = 60000;
        CHECK(!s.Script(t));
        s.Moved(t + 1000);
        CHECK(s.owed());
    }
    {   // the game put his script's begin off before the others were through: late, whatever comes
        StepOnce s;
        s.Table(1000, true, 1, true);
        for (u64 t = 2000; t < 50000; t += 100) { s.PutOff(t); if (t == 5000) s.Table(t, false, 1, true); }
        CHECK(!s.Script(50000) && !s.owed());
        s = followed();
        for (u64 t = 6000; t < 50000; t += 100) s.PutOff(t);         // put off, but asked for later
        CHECK(!s.Script(50000) && s.owed());
    }
    {   // others begin it, or the order is over: nothing is owed
        StepOnce s = followed();
        u64 t = 60000;
        CHECK(!s.Script(t));
        s.Table(t + 100, true, 2, true);
        CHECK(!s.owed());
        s = followed();
        CHECK(!s.Script(t) && !stands(s, t, 60000, false, false) && !s.owed());
        s = followed();
        CHECK(!s.Script(t));
        s.OrderStarts();
        CHECK(!s.owed() && s.Script(t + 100));
    }
    // Two players' scripts begin the same step, the host was in a menu: the second one's question comes when it is over.
    CHECK(!campaign::LateBegin(false, 0, 0) && campaign::LateBegin(false, 1, 0) && !campaign::LateBegin(true, 1, 0) && !campaign::LateBegin(false, 1, 1));
}
static void StandsStill() {
    campaign::Pulse p;
    u64 word = 1;
    const auto run = [&](u64 ms, bool beats, u64 frame = 33) { for (u64 t = 0, b = 0; t < ms; t += frame) { if (beats && (b += frame) >= 2000) b = 0, ++word; p.Step(frame, word); } return p.alive(); };
    CHECK(run(60000, true));                                         // in a long scene
    CHECK(run(7000, false) && !run(3500, false));                    // his game froze
    CHECK(run(2100, true));                                          // and goes on
    p.Step(60000, word);
    CHECK(p.alive());                                                // this game stood still for a minute: nothing was read meanwhile
    CHECK(run(8000, false, 1000) && !run(16000, false, 1000));       // one picture a second here: it takes longer, that is all
}
static void CorpusOfAll() {
    campaign::CorpusBits here{}, table{};
    CHECK(campaign::CorpusCount(here) == 0 && !campaign::CorpusNews(here, table));
    here[99] = 0x81;                                                 // the last of 800
    table[0] = 0xFF;                                                 // the others have opened other ones
    CHECK(campaign::CorpusNews(here, table) && campaign::CorpusCount(here) == 2 && campaign::CorpusCount(table) == 8);
    table[99] = 0xC1;
    CHECK(!campaign::CorpusNews(here, table));                       // told; what is still closed here is not news for the others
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
    StuckMenus(); StillHeld(); Held(); WhoIsWaitedFor();
    DarkAndSlow();
    LostCargo(); Brought();
    StepsOfAnOrder();
    StepsOnlyOnce();
    StandsStill();
    CorpusOfAll();
    WhereTheOthersAre();
    SinceTheLoad();
    OnTheShelf();
    Waking();
    InTheDark();
    WhatGuestsSay();
    HostLoads();
    GuestLoads();
    Counts();
    Levels();
    std::printf("ok\n");
}
