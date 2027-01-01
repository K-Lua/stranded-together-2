// The shelter, broken things, the looks of structures and signs without a game (native/mod/features/world_things_rules.hpp).
#include "check.hpp"
#include "mod/features/rate.hpp"
#include "mod/features/world_things_rules.hpp"

using namespace st2;
using namespace st2::things;
using shared_world::Word;

static void Once() {
    Said s;
    Ears host;
    CHECK(s.Calm(0));
    s.Say({1}, 0);
    s.Say({2}, 10);
    CHECK(s.open().size() == 2 && !s.Calm(100000) && !s.Again(5000) && s.Again(5010) && !s.Again(5011));
    CHECK(host.Hear(7, 1, 1) == Word::counts && host.Hear(7, 1, 1) == Word::again);      // said again after a lost answer
    CHECK(host.Hear(7, 2, 3) == Word::early && host.Hear(7, 2, 2) == Word::counts);      // never one before the other
    CHECK(host.Hear(9, 1, 2) == Word::early && host.Hear(9, 1, 1) == Word::counts && host.Hear(9, 1, 2) == Word::counts);    // the first one was lost
    CHECK(host.Hear(8, 5, 5) == Word::counts);                                        // another run of his game counts for itself
    CHECK(s.Heard(1, 6000) && s.open().size() == 1 && !s.Calm(9000));
    CHECK(s.Heard(2, 6000) && !s.Heard(2, 7400) && !s.Calm(7499) && s.Calm(7500)); // the row may come after the answer
    s.Say({3}, 8000);
    s.Forget();
    CHECK(s.Calm(8000) && s.Say({4}, 8000).seq == 4);
}
// A shelter as the game has it: what does not fit throws one out.
static void Do(Animals& a, const std::vector<Step>& steps, int& most) {
    for (const Step& s : steps) {
        const Kind home{0, s.k.species, s.k.variant};
        if (s.what == Step::remove) --a[s.k];
        if (s.what == Step::move) --a[home], ++a[s.k];
        if (s.what == Step::add) ++a[s.k];
        i32 n = 0;
        for (const auto& [k, c] : a) { CHECK(c >= 0); if (!k.list) n += c; }
        most = std::max(most, static_cast<int>(n));
    }
    std::erase_if(a, [](const auto& x) { return x.second == 0; });
}
static void Shelter() {
    const Kind cat{0, 0x12, 0}, dog{0, 0x13, 1}, free{2, 0x12, 0};
    int most = 0;
    Animals a{{cat, 30}, {dog, 20}};
    const Animals b{{cat, 28}, {dog, 21}, {free, 1}};      // one cat set free, one thrown out by a dog that came: 50 before, 49 after
    const std::vector<Step> v = Steps(Changed(b, a));
    CHECK(v.size() == 3 && v[0] == (Step{Step::remove, cat}) && v[1] == (Step{Step::move, free}) && v[2] == (Step{Step::add, dog}));
    Do(a, v, most);
    CHECK(a == b && most <= kShelterFull);
    CHECK(Changed(b, b).empty() && Steps({}).empty());
    // Two guests bring one each at the same moment: the host adds both changes.
    Animals host{{cat, 1}};
    const Animals before = host, by1{{cat, 2}}, by2{{cat, 1}, {dog, 1}};
    Do(host, Steps(Changed(by1, before)), most);
    Do(host, Steps(Changed(by2, before)), most);
    CHECK((host == Animals{{cat, 2}, {dog, 1}}));
    // An animal at a free place that never was in this shelter
    CHECK((Steps({{free, 1}}) == std::vector<Step>{{Step::add, free}}));
}
static void Things() {
    const Broken before{{10, u8{0}}, {11, u8{3}}}, now{{10, u8{2}}, {11, u8{2}}, {12, u8{1}}};
    const auto fresh = NewlyBroken(now, before);
    CHECK(fresh.size() == 2 && fresh[0].first == 11 && fresh[0].second == 0 && fresh[1].first == 12 && fresh[1].second == 1);
    const Mend m = ToMend(now, {{10, u8{4}}, {11, u8{2}}, {13, u8{7}}});
    CHECK(m.put.size() == 1 && m.put[0].first == 13 && m.away == std::vector<u64>{12} && m.ages);
    CHECK(ToMend(now, now).put.empty() && ToMend(now, now).away.empty() && !ToMend(now, now).ages);
    unsigned count[kBuckets]{}, top = 0;
    for (u64 i = 0; i < 1024; ++i) {                       // keys as the game makes them: the place's number above, the thing's below
        const unsigned b = BucketOf((0x5B95D3AEull + i / 40) << 32 | static_cast<u32>(i * 2654435761u));
        CHECK(b < kBuckets);
        top = std::max(top, ++count[b]);
    }
    CHECK(top * 9 <= 900 - 8);                             // a row's things fit into a field
}
static void Appearance() {
    Looks a, b;
    a.Put(0, true, 77);
    CHECK(a.Has(0) && !a.Has(1) && !(a == b));
    b.Put(0, true, 77);
    b.value[3] = 5;                                        // what is left of a look that was taken off
    CHECK(a == b);
    b.Put(0, false, 0);
    CHECK(!b.Has(0) && !a.Same(b, 0) && a.Same(b, 1));
}
static void Signs() {
    Sign a, b;
    a.type = b.type = 41;
    a.at[0] = 100;
    b.at[0] = 100.2;                                       // the same one, a hair away in another game
    CHECK(SameSign(a, b));
    b.at[0] = 101;
    CHECK(!SameSign(a, b) && SignId(a) != SignId(b));
    Sign c = a, d = a;
    c.type = 42;
    d.area = 1;
    CHECK(!SameSign(a, c) && !SameSign(a, d) && SignId(a) != SignId(c) && SignId(a) != SignId(d) && SignId(a) == SignId(Sign(a)));
    // What this player put up and took away since the last look, and what the host has more or less.
    const std::vector<Sign> before{a, b}, now{b, c};
    CHECK(Without(now, before).size() == 1 && SameSign(Without(now, before)[0], c));
    CHECK(Without(before, now).size() == 1 && SameSign(Without(before, now)[0], a));
    CHECK(Without(now, now).empty() && HasSign(now, b) && !HasSign(now, a));
}
// What another game says of the shelter and how often it may say something.
static void Foreign() {
    CHECK(Fits({}) && Fits({{{0, 0x12, 0}, kShelterFull}, {{1, 0x12, 0}, kPlaceFull}}) && Fits({{{0, 0x12, 0}, -kShelterFull}}));
    CHECK(!Fits({{{0, 0x12, 0}, 32767}}) && !Fits({{{3, 0x12, 0}, -32768}}));
    Animals many;
    for (u8 list = 0; list < 64; ++list) many[{list, 0x12, 0}] = 50;
    CHECK(!Fits(many));                                       // each is little, all of them are not

    Allowance a(3, 0.5);
    CHECK(a.Take(1000) && a.Take(1000) && a.Take(1000) && !a.Take(1000) && !a.Take(2000) && a.Take(4001) && !a.Take(4002));
    for (int i = 0; i < 3; ++i) CHECK(a.Take(1e6));
    CHECK(!a.Take(1e6));                                      // never more than at first, however long it was quiet
}

int main() { Foreign(); Once(); Shelter(); Things(); Appearance(); Signs(); std::printf("ok\n"); }
