// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// How a friend is and what is said about him, without a game (native/mod/features/players_status_rules.hpp).
#include <set>

#include "check.hpp"
#include "mod/features/players_status_rules.hpp"
#include "mod/title_text.hpp"

using namespace st2;
using namespace st2::friends;

static PresenceWire At(Phase phase, std::initializer_list<unsigned> bits = {}) {
    PresenceWire p;
    p.phase = static_cast<u8>(phase);
    for (unsigned b : bits) p.bits[b >> 6] |= 1ull << (b & 63);
    return p;
}
static Sign Says(Phase phase, std::initializer_list<unsigned> bits = {}, VitalsWire v = {}) { return SignOf(At(phase, bits), v); }

static void Vitals() {
    CHECK_EQ(Steps(100, 100), kFull);
    CHECK_EQ(Steps(99, 100), kFull);
    CHECK_EQ(Steps(50, 100), kFull / 2);
    CHECK_EQ(Steps(0.01f, 100), 1);                        // alive
    CHECK_EQ(Steps(0, 100), 0);
    CHECK_EQ(Steps(-5, 100), 0);
    CHECK_EQ(Steps(150, 100), kFull);
    CHECK_EQ(Steps(5, 0), kFull);                          // no life yet: nothing is wrong with him
    CHECK_EQ(Steps(NAN, 100), kFull);
    u32 words[13]{};
    CHECK(LiesBy(words) == Lies::no);
    words[118 / 32] = 1u << 118 % 32;
    CHECK(LiesBy(words) == Lies::resting);
    words[120 / 32] |= 1u << 120 % 32;
    CHECK(LiesBy(words) == Lies::asleep);
    words[239 / 32] |= 1u << 239 % 32;
    CHECK(LiesBy(words) == Lies::unconscious);
}
static void Signs() {
    CHECK(Says(Phase::world) == Sign::none);
    CHECK(Says(Phase::title) == Sign::none);
    CHECK(Says(Phase::loading, {24}) == Sign::loading);
    CHECK(Says(Phase::loading, {13, 24}) == Sign::travel);
    CHECK(Says(Phase::cutscene, {6}) == Sign::scene);
    CHECK(Says(Phase::room, {3, 0}) == Sign::room);        // at the terminal of his room he is still in the room
    CHECK(Says(Phase::dead, {41}) == Sign::dead);
    CHECK(Says(Phase::dead, {10}) == Sign::seam);
    CHECK(Says(Phase::world, {42}) == Sign::unconscious);
    CHECK(Says(Phase::world, {27}) == Sign::spring);
    CHECK(Says(Phase::world, {77}) == Sign::photo);
    CHECK(Says(Phase::world, {0, 83}) == Sign::terminal);
    CHECK(Says(Phase::world, {5, 9, 30, 49}) == Sign::ring);
    CHECK(Says(Phase::world, {4, 9, 30, 49}) == Sign::menu);
    CHECK(Says(Phase::world, {39}) == Sign::resting);
    CHECK(Says(Phase::world, {8}) == Sign::none);          // choosing a weapon: it goes on
    CHECK(Says(Phase::world, {}, {kFull, kFull, Lies::unconscious}) == Sign::unconscious);
    CHECK(Says(Phase::world, {}, {kFull, kFull, Lies::resting}) == Sign::resting);
    CHECK(Says(Phase::world, {}, {kFull, 0, Lies::no}) == Sign::exhausted);
    CHECK(Says(Phase::world, {}, {4, kFull, Lies::no}) == Sign::none);     // that is what the line is for
    PresenceWire odd = At(Phase::world);
    odd.phase = 200;                                       // whatever comes over the line
    CHECK(SignOf(odd, {}) == Sign::none);
}
static void Holding() {
    Steady s;
    CHECK(s.Take(Sign::none, 1000) == Sign::none);
    CHECK(s.Take(Sign::menu, 1100) == Sign::none);
    CHECK(s.Take(Sign::none, 1300) == Sign::none);         // too short to be told
    CHECK(s.Take(Sign::menu, 2000) == Sign::none);
    CHECK(s.Take(Sign::menu, 2000 + Steady::kHold) == Sign::menu);
    CHECK(s.Take(Sign::terminal, 3000) == Sign::menu);
    CHECK(s.Take(Sign::unconscious, 3100) == Sign::unconscious);
    CHECK(s.Take(Sign::none, 3200) == Sign::unconscious);
    CHECK(s.Take(Sign::none, 3200 + Steady::kHold) == Sign::none);
}
static void Lines() {
    CHECK(LifeOf({}) == Life{});
    CHECK(LifeOf({kHurt + 1, kFull, Lies::no}) == Life{});  // a scratch
    CHECK((LifeOf({kFull / 2, 1, Lies::no}) == Life{0.5f, true}));         // health before stamina
    CHECK((LifeOf({kFull, kFull / 4, Lies::no}) == Life{0.25f, false}));
    CHECK(LifeOf({0, kFull, Lies::no}).full > 0);
}
// Every language of the game's texts has every word, and the same languages have the title's.
static void Texts() {
    std::set<int> here, there;
    for (const Words& w : kWords) here.insert(w.language);
    for (const title::Words& w : title::kWords) there.insert(w.language);
    CHECK(here == there && here.size() == std::size(kWords));
    for (int language : here) for (int s = 1; s < static_cast<int>(Sign::count); ++s) {
        const std::string words = WordsFor(language, static_cast<Sign>(s));
        CHECK(words.empty() == (static_cast<Sign>(s) == Sign::loading));
        CHECK(words.find_first_of("<>&{}") == words.npos);  // the label reads markup
    }
    CHECK(WordsFor(4, Sign::room) == std::string("Privater Raum"));
    CHECK(WordsFor(26, Sign::menu) == std::string(WordsFor(21, Sign::menu)));
    CHECK(WordsFor(22, Sign::menu) == std::string("Menu"));
    CHECK(With("Taylor", "") == "Taylor");
    CHECK(With("Taylor", "Menu") == "Taylor - Menu");
}
static void Liked() {
    Heard h;
    CHECK(h.Take(1000));
    CHECK(!h.Take(1001));
    CHECK(h.Take(1000 + kLikeAgain));                      // as often as the other one's game lets him
}
static void Whom() {
    const std::vector<Near> two{{0, 3, true}, {4, 3.2, true}};
    CHECK(LikeWhom(two, kNoOne, false, true) == 0);
    CHECK(LikeWhom(two, 4, false, true) == 4);             // he was it, and the other one is hardly nearer
    CHECK(LikeWhom(two, kNoOne, false, false) == kNoOne);
    CHECK(LikeWhom(two, 4, true, false) == 4);
    CHECK(LikeWhom({{0, 2, false}, {4, 4, true}}, 0, false, true) == 4);
    CHECK(LikeWhom({{0, 6, true}}, kNoOne, false, true) == kNoOne);
    CHECK(LikeWhom({{0, 9, true}}, 0, true, true) == kNoOne);
    CHECK(LikeWhom({}, 3, true, true) == kNoOne);
    Stands s;
    CHECK(!s.Now({5, 5, 5}, 1000));
    CHECK(!s.Now({5.1, 5, 5}, 1600));
    CHECK(s.Now({5.1, 5, 5}, 1700));
    CHECK(!s.Now({6, 5, 5}, 1800));
}
int main() { Liked(); Whom(); Vitals(); Signs(); Holding(); Lines(); Texts(); std::puts("status ok"); }
