// How a porter suit looks: what the game wants of Sam, what is told, and what of it fits Tomorrow.
#include <cmath>

#include "check.hpp"
#include "mod/features/players_suit_rules.hpp"

using namespace st2;
static suit::Look Look(u8 pattern, u8 colour) { return {pattern, colour}; }

static Bytes Raw(std::initializer_list<u8> b) { return b; }

static void FromSam() {
    suit::Look l{3, 1};
    CHECK(suit::Wanted(0, 8, l) && l == Look(0, 8));
    CHECK(suit::Wanted(6, 8, l) && l == Look(6, 1));             // a pattern covers the colour
    CHECK(suit::Wanted(0, 0, l) && l == Look(0, 1));             // never chosen
    CHECK(suit::Wanted(0, 30, l) && l == Look(0, 30) && suit::Wanted(0, 31, l) && l == Look(0, 31));
    for (const float colour : {24.f, 29.f, 32.f, 255.f, 256.f, -1.f, 1e20f}) CHECK(!suit::Wanted(0, colour, l) && l == Look(0, 31));
    CHECK(!suit::Wanted(0, std::nanf(""), l) && l == Look(0, 31));
    CHECK(!suit::Wanted(15, 1, l) && !suit::Wanted(255, 1, l) && l == Look(0, 31));
}
static void Told() {
    for (u8 p = 0; p < suit::kPatterns; ++p) {
        suit::Look l{9, 9};
        CHECK(suit::Decode(suit::Encode(Look(p, 1)), l) && l == Look(p, 1));
    }
    suit::Look l{2, 1};
    CHECK(!suit::Decode(Raw({}), l) && !suit::Decode(Raw({1}), l) && !suit::Decode(Raw({1, 1, 1}), l) && !suit::Decode(Raw({15, 1}), l) && !suit::Decode(Raw({0, 0}), l) && !suit::Decode(Raw({0, 24}), l));
    CHECK(l == Look(2, 1));                                      // what somebody sends wrongly changes nothing
}
static void OnHer() {
    for (int p = 0; p < 256; ++p)
        for (int c = 0; c < 256; ++c) {
            const suit::Look l{static_cast<u8>(p), static_cast<u8>(c)};
            if (!suit::Sane(l)) continue;
            const suit::Look her = suit::OnTomorrow(l);
            CHECK(suit::Sane(her) && her.colour <= suit::kColours && her.pattern != suit::kPizza && her.pattern != suit::kAsus);
            if (l.colour <= suit::kColours && p != suit::kPizza && p != suit::kAsus) CHECK(her == l);
        }
}

static suit::Page PageOf(std::initializer_list<std::pair<std::size_t, int>> set) {
    suit::Page p{};
    for (const auto& [at, v] : set) p[at] = static_cast<u8>(v);
    return p;
}
static suit::Page WithColour(suit::Page p, float c) { std::memcpy(&p[suit::kColour], &c, 4); return p; }
static void OwnChoice() {
    const suit::Page host = WithColour(PageOf({{suit::kCap, 5}, {suit::kMask, 7}, {2, 9}, {0x24, 1}, {0x38, 3}, {0x39, 1}, {0x3A, 1}}), 8);
    suit::Kept k;
    CHECK(!k.Any() && k.Over(host) == host);                     // never chose: the host's look as it is
    CHECK(!k.Learn(host, host) && !k.Any());                     // looked at the menu only
    suit::Page menu = host;
    menu[0x39] = 0; menu[0x3A] = 0; menu[0x3B] = 0xFF;
    CHECK(!k.Learn(host, menu) && !k.Any());                     // the menu's own marks
    CHECK(k.Learn(host, WithColour(host, 5)) && k.Has(suit::kColour) && k.Has(suit::kPattern) && !k.Has(suit::kCap));
    const suit::Page other = WithColour(PageOf({{suit::kCap, 6}, {suit::kMask, 2}, {suit::kPattern, 4}}), 1);
    CHECK(k.Over(other) == WithColour(PageOf({{suit::kCap, 6}, {suit::kMask, 2}}), 5));   // the colour also takes the host's pattern off; the host's cap stays
    suit::Page bare = other;
    bare[suit::kCap] = 0;
    CHECK(k.Learn(other, bare) && k.Over(host)[suit::kCap] == 0 && k.Over(host)[suit::kMask] == 7);        // took the cap off: that is a choice, and the colour stays his
    CHECK(k.Learn(host, [&] { suit::Page p = host; p[suit::kPattern] = 6; return p; }()) && k.Over(other)[suit::kPattern] == 6);

    suit::Kept same;
    CHECK(same.Learn(host, host, PageOf({{suit::kMask, 1}})) && same.Has(suit::kMask) && !same.Has(suit::kCap) && same.Over(other)[suit::kMask] == 7);   // off and on again

    suit::Kept again;
    CHECK(again.Read(k.File()) && again.File() == k.File() && again.Over(host) == k.Over(host));
    std::string bad = k.File();
    CHECK(!again.Read("") && !again.Any() && !again.Read(bad.substr(1)) && !again.Read(bad + "x"));
    bad[0] = 'X';
    CHECK(!again.Read(bad));
    bad = k.File();
    bad[8 + sizeof(suit::Page) + suit::kPattern] = 99;           // no such pattern
    CHECK(!again.Read(bad) && !again.Any());
    bad = k.File();
    bad[8 + 0x3A] = 1;                                           // not a choice
    CHECK(!again.Read(bad));
}

int main() {
    OwnChoice();
    FromSam();
    Told();
    OnHer();
    std::puts("ok");
    return 0;
}
