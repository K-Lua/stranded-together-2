// Who tells whom that an enemy is down, further down or up again, and which wish for a camp is a new one.
#include "check.hpp"
#include "mod/features/enemies_rules.hpp"

using namespace st2;
using namespace st2::npc;

static void Fates() {
    Fate f;                                                    // another player's enemy
    CHECK(f.Look(kAlive, 4, kAlive, false, 0) == Word::same);
    CHECK(f.Look(kAlive, 4, kFaint, false, 1) == Word::tell);  // knocked out here
    CHECK(f.Look(kFaint, 5, kFaint, false, 2) == Word::same);
    CHECK(f.Look(kFaint, 5, kDead, false, 3) == Word::tell);   // then killed
    CHECK(f.Look(kFaint, 5, kDead, false, 4) == Word::tell);   // until it is heard
    Fate late = f;
    CHECK(f.Look(kDead, 6, kDead, false, 5) == Word::same);
    CHECK(late.Look(kAlive, 6, kDead, false, 5) == Word::tell);   // the owner's got up first: he is dead all the same
    CHECK(late.Look(kAlive, 8, kDead, false, 5) == Word::stale);  // but not in a life begun later

    Fate copy;                                                 // the owner's game, which has him knocked out
    CHECK(copy.Look(kFaint, 5, kFaint, true, 0) == Word::same);
    CHECK(copy.Look(kDead, 6, kFaint, true, 1) == Word::fell);
    CHECK(copy.Look(kDead, 6, kDead, true, 2) == Word::same);

    Fate tied;
    CHECK(tied.Look(kFaint, 1, kFaint, false, 0) == Word::same);
    CHECK(tied.Look(kFaint, 1, kRestrained, false, 1) == Word::tell);
    CHECK(tied.Look(kRestrained, 2, kRestrained, false, 2) == Word::same);
    CHECK(tied.Look(kRestrained, 2, kDead, false, 3) == Word::tell);
    CHECK(tied.Look(kDead, 3, kDead, false, 4) == Word::same);

    Fate old;                                                  // a corpse the world was loaded with
    CHECK(old.Look(kFaint, 3, kDead, false, 0) == Word::same);
    CHECK(old.Look(kFaint, 3, kDead, false, 1) == Word::same);
    CHECK(old.Look(kAlive, 4, kDead, false, 2) == Word::stale);
    CHECK(old.Look(kAlive, 4, kDead, true, 3) == Word::tell);   // the owner's word counts

    Fate wakes;
    CHECK(wakes.Look(kFaint, 1, kFaint, true, 0) == Word::same);
    CHECK(wakes.Look(kFaint, 1, kAlive, true, 10) == Word::tell);
    Fate early;                                                // up before the owner's: five seconds, then down with him again
    CHECK(early.Look(kFaint, 1, kFaint, false, 0) == Word::same);
    CHECK(early.Look(kFaint, 1, kAlive, false, 10) == Word::wait);
    CHECK(early.Look(kFaint, 1, kAlive, false, 5009) == Word::wait);
    CHECK(early.Look(kFaint, 1, kAlive, false, 5010) == Word::fell);
    CHECK(early.Look(kFaint, 1, kFaint, false, 5020) == Word::same);

    Fate both;                                                 // two hits at once: he was standing, the table says faint, he is dead here
    CHECK(both.Look(kAlive, 0, kAlive, false, 0) == Word::same);
    CHECK(both.Look(kFaint, 1, kDead, false, 1) == Word::tell);

    Fate kept;                                                 // the line was down meanwhile
    CHECK(kept.Look(kAlive, 2, kAlive, false, 0) == Word::same);
    Fate other = kept;
    CHECK(kept.Look(kAlive, 2, kDead, false, 60000) == Word::tell);
    CHECK(other.Look(kAlive, 4, kDead, false, 60000) == Word::stale);   // killed and revived by others: the table wins

    // The owner writes, and the host took the enemy away before he heard it: the table falls back, and it has to be told again.
    Fate lost;
    CHECK(lost.Look(kAlive, 4, kAlive, true, 0) == Word::same);
    CHECK(lost.Look(kAlive, 4, kDead, true, 1) == Word::tell);
    CHECK(lost.Look(kDead, 5, kDead, true, 2) == Word::same);
    Fate slow = lost, won = lost, heard = lost;
    CHECK(lost.Look(kAlive, 4, kDead, false, 100) == Word::tell);
    CHECK(lost.Look(kAlive, 4, kDead, false, 60000) == Word::tell);   // until it is heard
    CHECK(lost.Look(kDead, 5, kDead, false, 60001) == Word::same);
    CHECK(slow.Look(kAlive, 4, kDead, false, 90000) == Word::tell);   // the line was down in between, nothing was looked at
    CHECK(won.Look(kRestrained, 5, kDead, false, 100) == Word::tell);   // somebody tied him up first: dead all the same
    CHECK(won.Look(kDead, 6, kDead, false, 200) == Word::same);
    CHECK(heard.Look(kDead, 5, kDead, true, 20000) == Word::same);
    CHECK(heard.Look(kAlive, 6, kDead, false, 20001) == Word::stale);   // revived later: that is another life
    Fate deeper;
    CHECK(deeper.Look(kFaint, 1, kFaint, true, 0) == Word::same);
    CHECK(deeper.Look(kFaint, 1, kDead, true, 1) == Word::tell);
    CHECK(deeper.Look(kDead, 2, kDead, true, 2) == Word::same);
    CHECK(deeper.Look(kFaint, 1, kDead, false, 50) == Word::tell);
    CHECK(deeper.Look(kFaint, 1, kDead, true, 60) == Word::tell);     // and given back meanwhile
    CHECK(deeper.Look(kDead, 2, kDead, true, 61) == Word::same);
}
static void WhoseItIs() {
    CHECK(!AtPlayer(false, 3));                      // it is still on its way, and drawn where its owner has it
    CHECK(AtPlayer(false, 0.8));
    CHECK(AtPlayer(true, 3));                        // he struggles, it drifts a little
    CHECK(!AtPlayer(true, 4.5));
    CHECK(Leaves(true, false, true, 600));           // a BT that is at a player goes to him, though its owner looks at it
    CHECK(!Leaves(true, true, true, 60000));         // not while it is at its owner as well
    CHECK(!Leaves(true, false, false, 100));
    CHECK(!Leaves(false, false, true, 60000));       // a bandit stays with whoever he sees
    CHECK(!Leaves(false, false, false, 2000));
    CHECK(Leaves(false, false, false, 4000));
}

static void Wishes() {
    Served s;
    CHECK(s.New(0, 1000));                                     // the host's step
    for (PlayerId p = 1; p < 8; ++p) CHECK(!s.New(p, 1000 + p * 40000));   // the same one in seven slower games
    CHECK(s.New(3, 400000));                                   // the next step, a guest first
    CHECK(!s.New(0, 405000));                                  // and the host's own after it
    CHECK(!s.New(3, 401000));                                  // twice in one step
    CHECK(s.New(0, 420000));
    Served late;
    CHECK(late.New(0, 0));
    CHECK(late.New(1, Served::kSame + 1));
    Served orders;
    CHECK(orders.New(1, 100000, 98000));
    CHECK(!orders.New(2, 130000, 103000));                     // its order was shown as started a little after the first question
    CHECK(orders.New(0, 400000, 390000));                      // another order, and the host is the first to ask
    CHECK(!orders.New(1, 410000, 390000));
}
int main() {
    Fates();
    WhoseItIs();
    Wishes();
    std::puts("ok");
}
