// The other players and their markers on the map, without a game (native/mod/features/map_rules.hpp).
#include <windows.h>

#include "check.hpp"
#include "mod/features/map_rules.hpp"
#include "mod/features/presence_rules.hpp"

using namespace st2;
using namespace st2::map;

static std::vector<u8> g_game;                             // the game's 100 markers
static u8* Put(std::size_t at, u8 group, u8 index, u8 number, float x, float y, u16 area = kNowhere, float z = 10) {
    u8* m = g_game.data() + at * kMarkerSize;
    const float pos[4] = {x, y, z, z};
    const u32 shown = 3;
    std::memcpy(m + 0x10, pos, sizeof pos);
    std::memcpy(m + 0x2A, &area, sizeof area);
    std::memcpy(m + 0x2C, &shown, sizeof shown);
    m[0x30] = 1;
    m[0x60] = group; m[0x61] = index; m[0x62] = number;
    return m;
}
static void Clear() { g_game.assign(kMarkers * kMarkerSize, 0); }
static PinWire P(u8 index, u8 number, float x, float y) { return {index, number, 3, 0, {x, y, 0}}; }

static void Reading() {
    Clear();
    for (const Group& g : Read(g_game.data(), 100)) CHECK(g.points.empty());
    Put(0, 0, 0, 1, 12.34f, -5);
    Put(22, 1, 2, 2, 30, 0, 200);
    Put(20, 1, 0, 1, 10, 0, 200);
    Put(21, 1, 1, 0, 20, 0, 200);
    Put(23, 1, 3, 3, 40, 0, 100);                          // another area than the rest of its route
    Put(40, 2, 0, 1, 1, 1)[0x41] = 1;                      // no height yet
    Put(60, 7, 0, 1, 1, 1);
    Put(61, 3, 20, 1, 1, 1);
    Put(62, 3, 0, 11, 1, 1);
    Put(63, 3, 0, 1, INFINITY, 1);
    Put(64, 3, 0, 1, 1, 2e5f);
    Put(65, 3, 0, 1, 1, 1, 100, NAN);
    Put(80, 4, 0, 1, 1, 1)[0x30] = 0;
    const Table t = Read(g_game.data(), 100);
    CHECK(t[0].area == 100 && t[0].points.size() == 1 && t[0].points[0].flags == (kOnMap | kInHud));
    CHECK(std::abs(t[0].points[0].pos[0] - 12.3f) < 1e-4f);
    CHECK(t[1].area == 200 && t[1].points.size() == 3);
    for (u8 i = 0; i < 3; ++i) CHECK(t[1].points[i].index == i);
    CHECK(t[2].points.size() == 1 && t[2].points[0].flags == 0);
    CHECK(t[3].points.empty() && t[4].points.empty());
    Clear();
    Put(0, 0, 4, 1, 1, 1);
    Put(1, 0, 4, 2, 2, 2);                                 // caught in the middle of a change
    CHECK_EQ(Read(g_game.data(), 100)[0].points.size(), 1u);
}

static void OnTheLine() {
    Group g{200, {}};
    for (u8 i = 0; i < kPoints; ++i) g.points.push_back(P(i, i < 10 ? static_cast<u8>(i + 1) : u8{0}, i * 10.f, 5));
    const Bytes b = Pack(g);
    CHECK_EQ(b.size(), 324u);
    const Group back = Unpack(b);
    CHECK(back.area == 200 && back.points.size() == kPoints && Alike(back, g) && Pack(back) == b);
    CHECK(Pack({}) == Pack({100, {}}));                    // nothing to send when only the area changes
    CHECK(Unpack(Pack({})).points.empty() && Unpack({}).points.empty() && Unpack(Bytes(3)).points.empty());
    const auto bad = [&](auto change) { Bytes x = b; change(x); return Unpack(x).points.empty(); };
    CHECK(bad([](Bytes& x) { x.pop_back(); }));
    CHECK(bad([](Bytes& x) { x.push_back(0); }));
    CHECK(bad([](Bytes& x) { x[2] = 21; }));
    CHECK(bad([](Bytes& x) { x[2] = 255; }));
    CHECK(bad([](Bytes& x) { x[4] = 1; }));                // two with one index
    CHECK(bad([](Bytes& x) { x[4 + 19 * 16] = 20; }));
    CHECK(bad([](Bytes& x) { x[5] = 11; }));
    CHECK(bad([](Bytes& x) { const float f = NAN; std::memcpy(&x[8], &f, 4); }));
    CHECK(bad([](Bytes& x) { const float f = -1e6f; std::memcpy(&x[12], &f, 4); }));
}

static void Ids() {
    const u64 id = PinId(0xFFFF, 4, 10, 19);
    CHECK(IsPin(id) && !IsPlayer(id) && PictureOf(id) == 54 && PictureOf(PinId(1, 2, 0, 7)) == 22);
    CHECK(IsPlayer(PlayerIcon(0x200)) && !IsPin(PlayerIcon(0x200)) && !IsPin(12345) && !IsPlayer(12345));
    CHECK(PinId(1, 0, 1, 0) != PinId(1, 0, 2, 0) && PinId(1, 0, 1, 0) != PinId(2, 0, 1, 0));
    for (u64 x = 0; x < 1 << 24; x += 251) CHECK(PictureOf(kPinTag << 40 | x) < 55);
    CHECK(Title("Ann", 0, 0) == "Ann - A" && Title("Ann", 4, 10) == "Ann - E10");
    for (const int mode : {0, 2, 10, 16, 24, 25, 32}) CHECK(!ModeHasIcons(static_cast<u8>(mode), ~0u));
    for (const int mode : {1, 4, 6, 14, 22, 26, 31, 33, 40, 64, 72, 255}) CHECK(ModeHasIcons(static_cast<u8>(mode), 0));
    for (const int mode : {7, 9}) CHECK(!ModeHasIcons(static_cast<u8>(mode), 0) && ModeHasIcons(static_cast<u8>(mode), 0x20));
}

// A player, and two who look at him: one from the start, one who comes only now.
struct Watched {
    PresenceWire w;
    Spot s;
    void Is(Phase p, double x, u64 now, u16 area = 100, u8 flags = 1, bool away = false, u64 bits = 0) {
        const PresenceWire last = w;
        w.area = area; w.phase = static_cast<u8>(p); w.flags = flags; w.pos[0] = x; w.bits[0] = bits;
        presence::Remember(w, last);
        See(s, w, away, now);
    }
    bool At(double x, u64 now, u16 area = 100) const {
        Spot fresh;
        See(fresh, w, false, now);
        return Seen(s, now) && Seen(fresh, now) && s.with && fresh.with && s.pos[0] == x && fresh.pos[0] == x && s.area == area && fresh.area == area;
    }
    bool Gone(u64 now) const { Spot fresh; See(fresh, w, false, now); return !s.with && !fresh.with && !Seen(s, now) && !Seen(fresh, now); }
};
static void Places() {
    Watched p;
    p.Is(Phase::room, 5, 1000);
    CHECK(p.s.with && !Seen(p.s, 1000));                   // he joined in his room: nobody knows where that is
    p.Is(Phase::world, 5, 1000);
    CHECK(p.At(5, 1000));
    p.Is(Phase::room, 900, 2000);
    CHECK(p.At(5, 900000));
    p.Is(Phase::cutscene, 901, 2000, 100, 1, false, 1ull << 3);     // a scene in there
    p.Is(Phase::room, 902, 2000);
    CHECK(p.At(5, 2000));
    p.Is(Phase::dead, 900, 2000);
    CHECK(p.At(5, 2000));
    p.Is(Phase::loading, 0, 3000, 100, 0);
    p.Is(Phase::loading, 0, 50000, 100, 0);
    CHECK(p.At(5, 63000) && !Seen(p.s, 63001) && p.s.with);
    p.Is(Phase::cutscene, 7, 70000);
    CHECK(p.At(7, 70000));
    p.Is(Phase::loading, 0, 80000, 200, 0);                // to the other continent: he is there when the load is over
    CHECK(p.At(7, 80000));
    p.Is(Phase::room, 0, 80500, 200);
    CHECK(p.s.with && !Seen(p.s, 80500));
    p.Is(Phase::world, 8, 81000, 200);
    CHECK(p.At(8, 81000, 200));
    p.Is(Phase::world, NAN, 82000, 200);
    CHECK(p.At(8, 82000, 200));
    p.Is(Phase::title, 9, 85000, 200, 0);
    CHECK(p.Gone(85000));
    p.Is(Phase::loading, 9, 86000, 200, 0);
    p.Is(Phase::world, 9, 86500, 200, 0);                  // a world of his own
    CHECK(p.Gone(86500));
    p.Is(Phase::world, 9, 87000, 200);
    CHECK(p.At(9, 87000, 200));
    p.w.phase = 99;
    See(p.s, p.w, false, 88000);
    CHECK(!p.s.with && !Seen(p.s, 88000));
    p.w.phase = static_cast<u8>(Phase::room);
    p.w.last_pos[1] = NAN;
    See(p.s, p.w, false, 89000);
    CHECK(!Seen(p.s, 89000));
}
// "Load the last save", after a death or from the menu: a guest has the host's world fetched, and until it comes stands in the old one.
static void Reloads() {
    for (const Phase phase : {Phase::dead, Phase::world}) {
        Watched p;
        p.Is(Phase::world, 5, 1000);
        p.Is(phase, 6, 2000);
        const double at = phase == Phase::world ? 6 : 5;
        p.Is(phase, 6, 3000, 100, 0);
        p.Is(phase, 7, 9000, 100, 0);
        p.Is(Phase::loading, 0, 20000, 100, 0);
        CHECK(p.At(at, 63000) && !Seen(p.s, 63001));       // one limit for all of it
        p.Is(Phase::world, 8, 70000);
        CHECK(p.At(8, 70000));
    }
}
// His game crashed, or his line broke. What he sent last stays in the table.
static void LineDown() {
    Watched p;
    p.Is(Phase::world, 5, 1000);
    p.Is(Phase::world, 5, 2000, 100, 1, true);
    CHECK(!p.s.with && !Seen(p.s, 2000));
    p.Is(Phase::world, 5, 3000);
    CHECK(p.At(5, 3000));
}

static Table Of(std::initializer_list<std::pair<int, PinWire>> points) {
    Table t;
    for (const auto& [g, p] : points) { t[static_cast<std::size_t>(g)].area = 100; t[static_cast<std::size_t>(g)].points.push_back(p); }
    return t;
}
// A guest's game was given the host's markers with the host's world.
static void Guests() {
    const PinWire a = P(0, 1, 10, 10), moved = P(0, 1, 90, 10), b1 = P(0, 1, 50, 0), b2 = P(1, 2, 60, 0), c = P(0, 1, 30, 30);
    const Table host = Of({{0, a}, {1, b1}, {1, b2}}), none;
    const Table copied = Copied(host, none, none);
    CHECK(Mine(host, copied) == none);
    PinWire high = a;
    high.pos[2] = 99;
    CHECK(Mine(Of({{0, high}}), copied) == none);          // its height came in later

    const std::vector<Foreign> from_guest = {{1, Mine(host, copied)}};
    CHECK(Choose(from_guest, Of({{1, b1}, {1, b2}}), 100).pins.empty());                          // the host takes A away: nobody brings it back
    CHECK(Choose(from_guest, Of({{0, moved}, {1, b1}, {1, b2}}), 100).pins.empty());              // the host moves A
    const Choice third = Choose({{0, Of({{0, moved}})}, {1, Mine(host, copied)}}, none, 100);
    CHECK(third.pins.size() == 1 && third.pins[0].who == 0 && third.pins[0].point == moved);

    const Table with_c = Of({{0, a}, {1, b1}, {1, b2}, {2, c}});
    const Table mine = Mine(with_c, copied);
    CHECK(mine == Of({{2, c}}));
    CHECK(Mine(Of({{1, b2}, {2, c}}), copied) == mine);    // he walked to the first point of the copied route
    CHECK(Mine(Of({{0, moved}}), copied) == Of({{0, moved}}));
    CHECK(Mine(Of({{1, b1}, {1, b2}, {1, P(2, 3, 70, 0)}}), copied)[1].points.size() == 3);       // he went on with it

    CHECK(Mine(with_c, Copied(with_c, mine, copied)) == mine);     // another area of the same world: C is still his
    CHECK(Mine(host, Copied(host, mine, copied)) == none);         // the host's world once more: C is gone here, too

    // He goes on with the host's route, and a world comes in: the first two points are the host's as before.
    const Table on = Of({{1, b1}, {1, b2}, {1, P(2, 3, 70, 0)}});
    const Table all = Mine(on, copied);
    CHECK(all == on);
    CHECK(Mine(host, Copied(host, all, copied)) == none);
    const Table again = Copied(on, all, copied);           // the same world, left and entered: his point still makes it his route
    CHECK(Mine(on, again) == on);
    CHECK(Mine(Of({{1, b1}, {1, b2}}), again) == none);    // until he takes it back
}

static u64 g_seen[3];
static u8* Game(u8* m, u8 type, u64 id) { g_seen[0] = reinterpret_cast<u64>(m); g_seen[1] = type; g_seen[2] = id; return reinterpret_cast<u8*>(1); }
static u8* Ours(u8* m, u8 type, u64 id) { Game(m, type, id); return reinterpret_cast<u8*>(2); }
static void Lookup() {
    static void* original = reinterpret_cast<void*>(&Game);
    const Bytes code = Gate(&original, reinterpret_cast<const void*>(&Ours));
    void* at = VirtualAlloc(nullptr, code.size(), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    CHECK(at != nullptr);
    std::memcpy(at, code.data(), code.size());
    const auto find = reinterpret_cast<u8* (*)(u8*, u8, u64)>(at);
    const auto ask = [&](u8 type, u64 id) {
        const u64 who = reinterpret_cast<u64>(find(reinterpret_cast<u8*>(7), type, id));
        CHECK(g_seen[0] == 7 && g_seen[1] == type && g_seen[2] == id);
        return who;
    };
    const u64 pin = PinId(3, 1, 2, 3);
    CHECK(ask(3, pin) == 2 && ask(3, PinId(0xFFFF, 4, 10, 19)) == 2);
    CHECK(ask(4, pin) == 1 && ask(3, 12) == 1 && ask(3, PlayerIcon(3)) == 1 && ask(3, pin | 1ull << 63) == 1 && ask(0, 0) == 1);
}

static void Scanner() {
    Clear();
    u8* real = Put(5, 2, 4, 3, 7, 8, 200);
    const u64 table = 0x1234, uses = 0xFFC00003;
    std::memcpy(real, &table, 8);
    std::memcpy(real + 8, &uses, 8);
    real[0x30] = 0x82; real[0x41] = real[0x42] = 1;
    alignas(16) u8 m[kMarkerSize];
    const float at[3] = {100, 200, 30};
    StandIn(m, real, PinId(3, 1, 2, 9), at);
    u64 v; u32 u; float z; u16 area;
    std::memcpy(&v, m, 8); CHECK(v == table);
    std::memcpy(&u, m + 8, 4); CHECK(u == 0xFFD00000);
    std::memcpy(&v, m + 0x20, 8); CHECK(v == PinId(3, 1, 2, 9));
    std::memcpy(&z, m + 0x1C, 4); CHECK(z == 30);
    std::memcpy(&area, m + 0x2A, 2); CHECK(area == kNowhere);
    CHECK(m[0x28] == 3 && m[0x30] == 0x83 && !m[0x41] && !m[0x42] && m[0x60] == 1 && m[0x61] == 1 && m[0x62] == 2);

    std::vector<u8> slots(kSlots * kSlotSize);
    const auto slot = [&](std::size_t i, u64 id, u16 icon, float x, float y, u8 used = 1, u8 shown = 1) {
        u8* s = slots.data() + i * kSlotSize;
        const float off[3] = {x, y, 0};
        std::memcpy(s, &id, 8); std::memcpy(s + 8, &icon, 2); std::memcpy(s + 0x30, off, 12);
        s[0x28] = used; s[0x29] = shown;
        return s;
    };
    CHECK(!OwnInMiddle(slots.data()));
    slot(3, PinId(1, 0, 0, 0), kMarkerIcon, 1, 1);         // a friend's
    slot(4, 7, 0x21, 2, 2);                                // not a marker
    slot(5, 8, kMarkerIcon, 3, 3, 0);
    slot(6, 9, kMarkerIcon, 3, 3, 1, 0);
    slot(7, 10, kMarkerIcon, 45, 0);
    CHECK(!OwnInMiddle(slots.data()));
    slot(200, 11, kMarkerIcon, 40, 0);
    const u8* closest = slot(255, 12, kMarkerIcon, 0, -30);
    CHECK(OwnInMiddle(slots.data()) == closest);
}

static Table Full(float at, u8 points) {
    Table t;
    for (std::size_t g = 0; g < kGroups; ++g) {
        t[g].area = 100;
        for (u8 i = 0; i < points; ++i) t[g].points.push_back(P(i, static_cast<u8>(i + 1), at + i * 10.f, static_cast<float>(g)));
    }
    return t;
}
// Other players' routes on the ground: only in groups and places the player does not use, and his own points stay as they are.
static void Ground() {
    std::vector<u8> own(kMarkers * kMarkerSize), table;
    for (int i = 0; i < 3; ++i) { u8* m = own.data() + i * 2 * kMarkerSize; m[0x30] = 1; m[0x60] = 1; m[0x61] = static_cast<u8>(i); }
    const auto route = [](int n, float x) { std::vector<PinWire> r; for (int i = 0; i < n; ++i) r.push_back({static_cast<u8>(i), static_cast<u8>(i + 1), 3, 0, {x, static_cast<float>(i), 5}}); return r; };
    table = own;
    CHECK(Lend(table.data(), {}) == 0 && table == own);
    CHECK(Lend(table.data(), {route(1, 1), route(3, 10), route(20, 20)}) == 2);       // a single point is no line
    int in[kGroups]{};
    for (std::size_t i = 0; i < kMarkers; ++i) if (const u8* m = table.data() + i * kMarkerSize; m[0x30] & 1) ++in[m[0x60]];
    CHECK(in[0] == 3 && in[1] == 3 && in[2] == 20 && in[3] == 0 && in[4] == 0);
    for (int i = 0; i < 3; ++i) CHECK(!std::memcmp(table.data() + i * 2 * kMarkerSize, own.data() + i * 2 * kMarkerSize, kMarkerSize));
    table = own;
    CHECK(Lend(table.data(), {route(20, 1), route(20, 2), route(20, 3), route(20, 4), route(20, 5), route(20, 6)}) == 4);
    table = own;
    CHECK(Lend(table.data(), {route(21, 1)}) == 0 && table == own);
}
static void Choosing() {
    const Table none;
    CHECK(Choose({}, none, 100).pins.empty());
    Table t;
    t[0] = {100, {P(0, 1, 1, 1)}};
    t[1] = {100, {P(0, 1, 1, 1), P(1, 0, 2, 2), P(2, 2, 3, 3)}};
    t[2] = {200, {P(0, 1, 1, 1)}};
    Choice c = Choose({{4, t}}, none, 100);
    CHECK(c.pins.size() == 3 && c.lines.size() == 1 && c.lines[0].size() == 3);
    CHECK(c.pins[0].group == 0 && c.pins[0].number == 0);  // alone: the letter
    CHECK(c.pins[2].number == 2 && c.pins[2].id() == PinId(4, 1, 2, 2));
    CHECK_EQ(Choose({{4, t}}, none, 200).pins.size(), 1u);
    CHECK(Choose({{4, t}}, none, 300).pins.empty());

    CHECK(Choose({{4, t}}, t, 100).pins.empty());          // the markers of the host's save, which every guest begins with
    CHECK_EQ(Choose({{4, t}, {5, t}}, none, 100).pins.size(), 3u);
    Table moved = t;
    moved[0].points[0].pos[0] += 5;
    c = Choose({{4, moved}}, t, 100);
    CHECK(c.pins.size() == 1 && c.pins[0].group == 0 && c.lines.empty());

    std::vector<Foreign> all;
    for (u32 i = 0; i < 7; ++i) all.push_back({i, Full(i * 1000.f, 10)});
    all.push_back({7, Full(9000, 1)});
    c = Choose(all, none, 100);
    CHECK(c.pins.size() == kMostPins && c.lines.size() == 35);
    for (std::size_t i = 0; i < 5; ++i) CHECK(c.pins[i].who == 7);
    int of[8]{};
    for (const Pin& p : c.pins) ++of[p.who];
    for (int i = 0; i < 7; ++i) CHECK(of[i] == 8 || of[i] == 9);
    for (u32 i = 8; i < 20; ++i) all.push_back({i, Full(i * 1000.f, 2)});
    CHECK_EQ(Choose(all, none, 100).lines.size(), kMostLines);

    const double here[3] = {9000, 0, 0};
    const std::vector<Pin> hud = ForHud(Choose(all, none, 100, 100000).pins, here);
    CHECK_EQ(hud.size(), kMostInHud);
    for (std::size_t i = 0; i < 5; ++i) CHECK(hud[i].who == 7 && hud[i].number == 0);
    for (std::size_t i = 5; i < 15; ++i) CHECK(hud[i].who == 9 && hud[i].number);
}

int main() {
    Ground();
    Reading();
    OnTheLine();
    Ids();
    Places();
    Reloads();
    LineDown();
    Choosing();
    Guests();
    Lookup();
    Scanner();
    std::puts("map: ok");
}
