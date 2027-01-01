// Who tells whom that an enemy is down, further down or up again, and which wish for a camp is a new one.
#include "check.hpp"
#include "mod/features/enemies_pose.hpp"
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
    const auto to = [](std::vector<Aim> v, int level, u64 held = 60000) { return TurnsTo(v, 0, level, held); };
    CHECK(to({{0, true, false, false, 15}, {1, true, false, true, 3}}, 0) == 1);     // the one he is with hides, the other stands before him
    CHECK(to({{0, true, false, true, 15}, {1, true, false, true, 3}}, 4) == 1);      // he fights the first, the other is much nearer
    CHECK(to({{0, true, true, true, 10}, {1, true, true, true, 9}}, 4) == kNobody);  // both alike: he stays
    CHECK(to({{0, true, false, true, 20}, {1, true, true, false, 20}}, 4) == kNobody);   // one shot from behind does not make him forget whom he fights
    CHECK(to({{0, true, false, false, 60}, {1, true, true, false, 20}}, 0) == 1);
    CHECK(to({{0, true, false, false, 40}, {1, true, false, false, 20}}, 0) == kNobody); // nobody whom he could notice
    CHECK(to({{0, true, false, false, 15}, {1, true, false, true, 3}}, 0, 1000) == kNobody);
    CHECK(to({{0, true, false, true, 15}, {1, true, false, true, 3}}, 4, 4000) == kNobody);
    CHECK(to({{0, true, false, true, 15}, {1, false, false, true, 1}}, 4) == kNobody);   // dead, or he does not stand there
    CHECK(to({{0, true, false, true, 30}, {1, true, false, true, 12}, {2, true, true, true, 10}, {7, true, false, true, 2}}, 4) == 7);
    // Wherever two stand and whatever they did: never to and fro, he has noticed the one he went to or not.
    for (int k = 0; k < 16; ++k) for (double a = 0; a < 60; a += 1.5) for (double b = 0; b < 60; b += 1.5) for (int l : {0, 4}) for (int m : {0, 4}) {
        const std::vector<Aim> v{{0, true, (k & 1) != 0, (k & 2) != 0, a}, {1, true, (k & 4) != 0, (k & 8) != 0, b}};
        CHECK(!(TurnsTo(v, 0, l, 9000) == 1 && TurnsTo(v, 1, m, 9000) == 0));
    }
}

static void Turns() {
    CHECK(ClearlyNearer(20, 8, 9000) && !ClearlyNearer(20, 8, 7000));      // two fight him: to the one who is clearly nearer
    CHECK(!ClearlyNearer(20, 14, 9000) && !ClearlyNearer(6, 2, 9000));
    for (double a = 1; a < 60; a += 1) for (double b = 1; b < 60; b += 1) CHECK(!(ClearlyNearer(a, b, 9000) && ClearlyNearer(b, a, 9000)));
    const std::vector<Turn> v{{0, true, true, 10, 0}, {1, true, true, 40, 0}, {2, true, false, 30, 0}, {3, true, false, 120, 0}, {4, false, true, 5, 0}};
    CHECK(NextTurn(v, 0, 1000) == kNobody);
    CHECK(NextTurn(v, 0, kBossTurn) == 2);                     // the nearer one of two who never had it; he only stands there
    std::vector<Turn> w = v;
    w[2].last_ms = 5000;
    CHECK(NextTurn(w, 0, kBossTurn) == 1);
    w[1].last_ms = 9000;
    CHECK(NextTurn(w, 0, kBossTurn) == 2);                     // round they go; 3 is too far away and 4 is dead
    w[0].can = false;
    CHECK(NextTurn(w, 0, 0) == 3);                             // its player is dead: at once, to anybody
    CHECK(NextTurn({{0, true, true, 10, 0}}, 0, 90000) == kNobody);   // alone
    CHECK(NextTurn({{0, true, true, 10, 0}, {5, true, false, 80, 0}}, 0, 90000) == kNobody);
    const std::vector<Turn> gone{{0, true, false, 90, 0}, {1, true, false, 6, 0}};     // its player has walked off
    CHECK(NextTurn(gone, 0, kBossIdle - 1) == kNobody);
    CHECK(NextTurn(gone, 0, kBossIdle) == 1);
    CHECK(NextTurn({{0, true, true, 90, 0}, {1, true, false, 6, 0}}, 0, kBossIdle) == kNobody);   // he shoots at it from there
    CHECK(NextTurn({{0, true, false, 90, 0}, {1, true, false, 80, 0}}, 0, 90000) == kNobody);   // nobody is near
}

static void MadeInPlay() {
    std::map<u64, MadeRec> rows;
    const Guid drone{1, 1}, dog{2, 2};
    const auto one = [](PlayerId by, Guid setup, u64 body, float x) { return MadeWire{35, by, setup, {body, 9}, {x, 0, 0}}; };
    rows[1] = {one(0, drone, 100, 0), {}, 1000};
    rows[2] = {one(0, drone, 101, 10), {}, 1000};
    CHECK(Twin(rows, one(1, drone, 200, 9), 3000) == 2);           // the guest's alarm sent one as well: it is the host's nearest
    rows[2].claims.push_back({1, {200, 9}});
    CHECK(rows[2].BodyIn(1) == Guid(200, 9) && rows[2].BodyIn(0) == Guid(101, 9) && !rows[2].BodyIn(5));
    CHECK(rows[2].Is({200, 9}) && rows[2].Is({101, 9}) && !rows[2].Is({201, 9}));   // whoever asks: numbers change with a reconnect
    CHECK(Twin(rows, one(1, drone, 201, 9), 3000) == 1);           // his second is the other one
    rows[1].claims.push_back({1, {201, 9}});
    CHECK(Twin(rows, one(1, drone, 202, 9), 3000) == 0);           // his third is one more
    CHECK(Twin(rows, one(7, drone, 700, 9), 3000) == 2);           // an eighth player's game has its own pair
    CHECK(Twin(rows, one(7, dog, 700, 9), 3000) == 0);
    CHECK(Twin(rows, one(7, drone, 700, 200), 3000) == 0);         // at another camp
    CHECK(Twin(rows, one(7, drone, 700, 9), 30000) == 0);          // the next alarm
    CHECK(Twin(rows, one(0, drone, 102, 9), 3000) == 0);           // one game never means the same one twice
}

static void AskedAgain() {
    Asked guest;
    Heard host;
    guest.Add(7, Bytes{1}, 1000);
    CHECK(host.New(7));                                        // it came
    guest.Add(8, Bytes{2}, 5000);                              // this one the dying line lost
    const auto again = guest.Again(20000);
    CHECK(again.size() == 2 && again[0] == Bytes{1} && again[1] == Bytes{2});
    CHECK(!host.New(7));                                       // not a second revival
    CHECK(host.New(8));
    CHECK(guest.Again(62000).size() == 1);                     // old ones came, or are of no use any more
    guest.Clear();                                             // another world
    CHECK(guest.Again(62000).empty());
    for (u64 i = 100; i < 700; ++i) CHECK(host.New(i));
    CHECK(!host.New(699));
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
static float Turned(const Quat& a, const Quat& b) {           // degrees between them
    return 2 * std::acos(std::min(1.f, std::fabs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w))) * 57.29578f;
}
static Quat Any(int i) { return pose::Norm({std::sin(i * 1.7f), std::cos(i * 2.3f), std::sin(i * 0.9f + 1), std::cos(i * 0.31f)}); }
static BodyPose Round(const BodyPose& p, std::size_t& bytes) {
    Bytes b;
    Writer w(b);
    WriteBody(w, p);
    bytes = b.size();
    Reader r(b);
    BodyPose q;
    CHECK(ReadBody(r, q));
    CHECK(q.human == p.human && q.joints == p.joints && q.rot.size() == p.rot.size() && q.pos.size() == p.pos.size());
    for (std::size_t i = 0; i < p.rot.size(); ++i) { CHECK(q.rot[i].joint == p.rot[i].joint); CHECK(Turned(q.rot[i].is, p.rot[i].is) < 0.35f); }
    for (std::size_t i = 0; i < p.pos.size(); ++i) { CHECK(q.pos[i].joint == p.pos[i].joint); CHECK(std::fabs(q.pos[i].is.x - p.pos[i].is.x) < 0.001f && std::fabs(q.pos[i].is.z - p.pos[i].is.z) < 0.001f); }
    for (std::size_t n = 0; n < b.size(); ++n) { Reader cut(b.data(), n); BodyPose part; CHECK(!ReadBody(cut, part)); }   // a part of it is nothing
    return q;
}
static void Bodies() {
    for (int i = 0; i < 2000; ++i) CHECK(Turned(Unpack32(Pack32(Any(i))), Any(i)) < 0.35f);
    CHECK(Turned(Unpack32(Pack32({})), {}) < 0.01f);

    std::vector<Joint> rest(pose::kJoints), now;
    for (std::size_t i = 0; i < rest.size(); ++i) rest[i].pos = {0, 0, 0.1f};
    now = rest;
    for (int i = 1; i < pose::kJoints; ++i) now[static_cast<std::size_t>(i)].rot = Any(i);
    now[1].pos = {0.1f, -0.2f, 0.93f};
    for (const int k : pose::kHands) now[static_cast<std::size_t>(k)].rot = {};
    now[27].pos = {0.05f, 0, 0.2f};
    BodyPose p = TakeBody(now.data(), rest.data(), pose::kJoints, true);
    CHECK_EQ(p.rot.size(), kHumanTurns.size() + 1);            // and the point of the right hand that something hangs on
    std::size_t bytes = 0;
    const BodyPose q = Round(p, bytes);
    CHECK(bytes <= 116);
    std::vector<Joint> copy = rest;
    for (auto& j : copy) j.rot = Any(500);                     // what his own game's animation has him do
    PutBody(q, copy.data(), rest.data(), 1);
    for (const u16 j : kHumanTurns) CHECK(Turned(copy[j].rot, now[j].rot) < 0.35f);
    CHECK(Turned(copy[12].rot, Any(500)) < 0.1f);              // a finger
    CHECK(std::fabs(copy[1].pos.z - 0.93f) < 0.001f && std::fabs(copy[27].pos.z - 0.2f) < 0.001f);
    CHECK(!Moved(p, q));
    now[7].rot = pose::Norm(pose::Mul(now[7].rot, {0.03f, 0, 0, 1}));   // 3.4 degrees
    CHECK(Moved(p, TakeBody(now.data(), rest.data(), pose::kJoints, true)));

    // Anything else: what is not told is at rest.
    std::vector<Joint> bones(300), dog;
    for (std::size_t i = 0; i < bones.size(); ++i) bones[i].rot = Any(static_cast<int>(i));
    dog = bones;
    dog[4].rot = Any(77); dog[299].rot = Any(78); dog[20].pos = {3, 0, -12.5f};
    const BodyPose d = Round(TakeBody(dog.data(), bones.data(), 300, false), bytes);
    CHECK_EQ(d.rot.size(), 2);
    CHECK_EQ(d.pos.size(), 1);
    std::vector<Joint> it(300);
    PutBody(d, it.data(), bones.data(), 1);
    for (std::size_t i = 0; i < it.size(); ++i) CHECK(Turned(it[i].rot, dog[i].rot) < 0.35f);
    CHECK(std::fabs(it[20].pos.z + 12.5f) < 0.001f);
    for (auto& j : dog) { j.rot = Any(900); j.pos = {1, 1, 1}; }
    Round(TakeBody(dog.data(), bones.data(), 300, false), bytes);
    CHECK(bytes + 4 <= kMostBody);                             // with its time in one field

    // A catcher with tentacles: 187 joints, 110 of them out of place. Whole it is cut, and what is missing would be seen at rest; in parts all of it arrives.
    std::vector<Joint> still(187), boss;
    for (std::size_t i = 0; i < still.size(); ++i) still[i].pos = {0, 3.5f, 0};
    boss = still;
    for (std::size_t i = 40; i < 150; ++i) boss[i].pos = {0, 0.2f, 0};
    for (std::size_t i = 0; i < 187; i += 3) boss[i].rot = Any(static_cast<int>(i));
    const BodyPose whole = Round(TakeBody(boss.data(), still.data(), 187, false), bytes);
    CHECK(TakeBody(boss.data(), still.data(), 187, false).cut && whole.cut);      // who gets it from an older game knows it too
    CHECK(!d.cut && !p.cut);
    CHECK_EQ(PartsOf(187, false), 3);
    CHECK_EQ(PartsOf(80, false), 0);
    CHECK_EQ(PartsOf(80, true), 0);
    std::vector<Joint> shown(187);
    for (auto& j : shown) { j.rot = Any(5); j.pos = {9, 9, 9}; }
    for (u8 k = 0; k < 3; ++k) {
        const BodyPose part = Round(TakeBody(boss.data(), still.data(), 187, false, k), bytes);
        CHECK(!part.cut && part.part == k && bytes + 4 <= kMostBody);
        PutBody(part, shown.data(), still.data(), 1);
        CHECK(k == 2 || shown[186].pos.x == 9);                // the others' joints are left alone
    }
    for (std::size_t i = 0; i < 187; ++i) CHECK(Turned(shown[i].rot, boss[i].rot) < 0.35f && std::fabs(shown[i].pos.y - boss[i].pos.y) < 0.001f);
    std::vector<Joint> wild(kPartJoints * kParts), calm(wild.size());
    for (auto& j : wild) { j.rot = Any(900); j.pos = {1, 1, 1}; }
    for (u8 k = 0; k < kParts; ++k) { const BodyPose part = Round(TakeBody(wild.data(), calm.data(), static_cast<u16>(wild.size()), false, k), bytes); CHECK(!part.cut && bytes + 4 <= kMostBody); }
    { Bytes bad; Writer w(bad); BodyPose x = TakeBody(boss.data(), still.data(), 187, false, 2); x.part = 3; w.U8(2); w.U16(187); w.U8(3); Reader in(bad); CHECK(!ReadBody(in, x)); }

    BodyPose a = d, b = d;
    b.rot[0].is = pose::Norm(pose::Mul(a.rot[0].is, {0.2f, 0, 0, 1}));
    b.pos[0].is = {4, 0, 0};
    const BodyPose m = MixBody(a, b, 0.5f);
    CHECK(std::fabs(m.pos[0].is.x - 3.5f) < 0.01f);
    CHECK(std::fabs(Turned(m.rot[0].is, a.rot[0].is) - Turned(m.rot[0].is, b.rot[0].is)) < 0.3f);
    a.joints = 80;
    CHECK(MixBody(a, b, 0.1f).pos[0].is.x == 4);               // of another body: nothing to mix
}
static void Trails() {
    Trail<int> t;
    const int *a = nullptr, *b = nullptr;
    CHECK(t.empty());
    for (int i = 0; i < 6; ++i) t.Push(1000 + i * 100, i);     // four are kept
    CHECK(t.Around(1350, a, b) > 0.49 && *a == 3 && *b == 4);
    CHECK(t.Around(900, a, b) == 0 && *a == 2);                // before them all: the oldest
    CHECK(t.Around(9000, a, b) == 1 && *b == 5);
    t.Push(5000, 6);                                           // it stood for 3.5 s
    CHECK(t.Around(3000, a, b) == 0 && *a == 5);
    CHECK(t.Around(4950, a, b) == 0.5 && *a == 5 && *b == 6);
    t.Push(200, 7);
    CHECK(t.Around(300, a, b) == 1 && *a == 7 && *b == 7);
}
int main() {
    Bodies();
    Trails();
    Turns();
    Fates();
    WhoseItIs();
    AskedAgain();
    MadeInPlay();
    Wishes();
    std::puts("ok");
}
