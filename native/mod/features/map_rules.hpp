// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What needs no game to be decided about the map: tests/map_tests.cpp. Research: docs/re/nametag.md 9 and 14.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "../types.hpp"

namespace st2::map {

constexpr std::size_t kGroups = 5, kPoints = 20, kMarkers = kGroups * kPoints, kMarkerSize = 0x70;
constexpr u8 kLastNumber = 10;
constexpr u16 kNowhere = 0xFFFF;
enum PinFlag : u8 { kOnMap = 1, kInHud = 2 };      // as the game's own; none while the marker waits for its height

#pragma pack(push, 1)
struct PinGroupWire { u16 area = 0; u8 count = 0, zero = 0; };
struct PinWire {
    u8 index = 0, number = 0, flags = 0, zero = 0;  // number 0: a bend of a line, without an icon
    float pos[3]{};
    bool operator==(const PinWire&) const = default;
};
#pragma pack(pop)
static_assert(sizeof(PinGroupWire) == 4 && sizeof(PinWire) == 16);

// A single point is a marker, several are a route.
struct Group {
    u16 area = 0;
    std::vector<PinWire> points;
    bool operator==(const Group&) const = default;
};
using Table = std::array<Group, kGroups>;

template <class T> bool Place(const T* p) { return std::all_of(p, p + 3, [](T v) { return std::abs(v) < 1e5; }); }

// ---- the player's own markers, from a copy of the game's 100
inline Table Read(const u8* markers, u16 now) {
    Table t;
    for (std::size_t i = 0; i < kMarkers; ++i) {
        const u8* m = markers + i * kMarkerSize;
        u16 area;
        u32 shown;
        PinWire p;
        std::memcpy(p.pos, m + 0x10, sizeof p.pos);
        std::memcpy(&area, m + 0x2A, sizeof area);
        std::memcpy(&shown, m + 0x2C, sizeof shown);
        p.index = m[0x61];
        p.number = m[0x62];
        p.flags = m[0x41] ? 0 : static_cast<u8>(shown & (kOnMap | kInHud));
        if (!(m[0x30] & 1) || m[0x60] >= kGroups || p.index >= kPoints || p.number > kLastNumber || !Place(p.pos)) continue;
        for (float& v : p.pos) v = std::round(v * 10) / 10;
        Group& g = t[m[0x60]];
        if (area == kNowhere) area = now;
        if (g.points.empty()) g.area = area;
        if (g.area == area) g.points.push_back(p);
    }
    for (Group& g : t) {
        std::ranges::sort(g.points, {}, &PinWire::index);
        const auto twice = std::ranges::unique(g.points, {}, &PinWire::index);
        g.points.erase(twice.begin(), twice.end());
    }
    return t;
}

// ---- whose they are
// A guest plays in a copy of the host's world, with the host's markers in it as if they were his own. If he passed them on, one that the host
// moves or takes away would stay on everybody's map under the guest's name.
inline bool Near(const PinWire& a, const PinWire& b) { return std::hypot(a.pos[0] - b.pos[0], a.pos[1] - b.pos[1]) < 0.5f; }   // the height comes later
inline bool Has(const Group& g, const PinWire& p) { return std::ranges::any_of(g.points, [&](const PinWire& x) { return Near(x, p); }); }
// After a world came in: everything but what he had set himself before. mine has the copied points of a route he went on with, too; before: what was copied until now.
inline Table Copied(const Table& now, const Table& mine, const Table& before) {
    Table t = now;
    for (std::size_t g = 0; g < kGroups; ++g) std::erase_if(t[g].points, [&](const PinWire& p) { return Has(mine[g], p) && !Has(before[g], p); });
    return t;
}
// A route becomes his with the first point he adds; what is left of a copied one does not.
inline Table Mine(const Table& now, const Table& copied) {
    Table t = now;
    for (std::size_t g = 0; g < kGroups; ++g)
        if (std::ranges::all_of(t[g].points, [&](const PinWire& p) { return Has(copied[g], p); })) t[g] = {};
    return t;
}

// ---- on the line: one field per group
inline Bytes Pack(const Group& g) {
    const PinGroupWire head{g.points.empty() ? u16{0} : g.area, static_cast<u8>(g.points.size())};
    Bytes b(sizeof head + g.points.size() * sizeof(PinWire));
    std::memcpy(b.data(), &head, sizeof head);
    if (!g.points.empty()) std::memcpy(b.data() + sizeof head, g.points.data(), g.points.size() * sizeof(PinWire));
    return b;
}
// Another game wrote this. What is not right in every part is an empty group.
inline Group Unpack(const Bytes& b) {
    PinGroupWire head;
    if (b.size() < sizeof head) return {};
    std::memcpy(&head, b.data(), sizeof head);
    if (head.count > kPoints || b.size() != sizeof head + head.count * sizeof(PinWire)) return {};
    Group g{head.area, std::vector<PinWire>(head.count)};
    if (head.count) std::memcpy(g.points.data(), b.data() + sizeof head, b.size() - sizeof head);
    int last = -1;
    for (const PinWire& p : g.points) {
        if (p.index <= last || p.index >= kPoints || p.number > kLastNumber || !Place(p.pos)) return {};
        last = p.index;
    }
    return g;
}

// ---- which map
// The game puts none of the player's markers on the map in the other modes. more: the word behind the mode's flags.
constexpr bool ModeHasIcons(u8 mode, u32 more) {
    if (mode == 7 || mode == 9) return more >> 5 & 1;
    return mode > 32 || !(0x103010405ull >> mode & 1);
}

// ---- icons
// Everything the picture needs is in the id, and another picture is another id: the game keeps a picture as long as the id stays.
constexpr u64 kPinTag = 0x535433, kPlayerTag = 0x535432;
constexpr u64 PinId(u32 who, unsigned group, unsigned number, unsigned index) { return kPinTag << 40 | u64{who & 0xFFFF} << 24 | u64{group} << 16 | u64{number} << 8 | index; }
constexpr bool IsPin(u64 id) { return id >> 40 == kPinTag; }
constexpr u64 PlayerIcon(u32 who) { return kPlayerTag << 40 | (who & 0xFFFF); }
constexpr bool IsPlayer(u64 id) { return id >> 40 == kPlayerTag; }
// 0: the letter alone. Of 55.
constexpr unsigned PictureOf(u64 id) { return static_cast<unsigned>(std::min<u64>(id >> 16 & 0xFF, kGroups - 1) * 11 + std::min<u64>(id >> 8 & 0xFF, kLastNumber)); }

// The entry to the game's lookup of a marker. Its callers rely on every register but rax, rcx, r9 and r10 being as before, which no C++ function
// promises. So code of our own asks "the player's own kind, and an id of ours?" with rax alone. Yes: `ours` answers, for the one caller that asks
// for this kind and needs no register afterwards. No: on to the game's function, whose address stands in *original.
inline Bytes Gate(const void* original, const void* ours) {
    Bytes c;
    const auto put = [&](std::initializer_list<int> b) { for (const int x : b) c.push_back(static_cast<u8>(x)); };
    const auto address = [&](const void* p) { const u64 v = reinterpret_cast<u64>(p); for (int i = 0; i < 8; ++i) c.push_back(static_cast<u8>(v >> i * 8)); };
    put({0x80, 0xFA, 0x03, 0x75, 0x1A});                         // cmp dl, 3; jne game
    put({0x4C, 0x89, 0xC0, 0x48, 0xC1, 0xE8, 0x28});             // mov rax, r8; shr rax, 40
    put({0x3D, 0x33, 0x54, 0x53, 0x00, 0x75, 0x0C});             // cmp eax, kPinTag; jne game
    put({0x48, 0xB8}); address(ours); put({0xFF, 0xE0});         // mov rax, ours; jmp rax
    put({0x48, 0xB8}); address(original); put({0xFF, 0x20});     // game: mov rax, original; jmp [rax]
    return c;
}
static_assert(kPinTag == 0x535433);

inline std::string Title(const std::string& name, unsigned group, unsigned number) {
    return name + " - " + static_cast<char>('A' + group) + (number ? std::to_string(number) : "");
}

// ---- the scanner
constexpr u16 kMarkerIcon = 0x110;
constexpr u8 kOwnMarker = 3;                    // the kind of a marker the player set himself
// ---- the lines on the ground
// The game has a line for each of the player's five groups and makes it from his table. Here is a copy of that table: every group he does not use
// takes a route of somebody else's. How many found a place.
inline std::size_t Lend(u8* table, const std::vector<std::vector<PinWire>>& routes) {
    const auto used = [&](std::size_t i) { return (table[i * kMarkerSize + 0x30] & 1) != 0; };
    bool taken[kGroups]{};
    for (std::size_t i = 0; i < kMarkers; ++i) if (const u8 g = table[i * kMarkerSize + 0x60]; used(i) && g < kGroups) taken[g] = true;
    std::size_t lent = 0, at = 0, group = 0;
    for (const auto& route : routes) {
        if (route.size() < 2 || route.size() > kPoints) continue;
        while (group < kGroups && taken[group]) ++group;
        if (group == kGroups) break;
        std::vector<std::size_t> places;
        for (; at < kMarkers && places.size() < route.size(); ++at) if (!used(at)) places.push_back(at);
        if (places.size() < route.size()) break;
        for (std::size_t i = 0; i < route.size(); ++i) {
            u8* m = table + places[i] * kMarkerSize;
            std::memset(m, 0, kMarkerSize);
            const auto put = [m](std::size_t to, const auto& v) { std::memcpy(m + to, &v, sizeof v); };
            const float pos[4] = {route[i].pos[0], route[i].pos[1], route[i].pos[2], route[i].pos[2]};
            put(0x10, pos);
            m[0x28] = 3;                        // as the player's own
            put(0x2A, kNowhere);                // the present area
            put(0x2C, u32{kOnMap | kInHud});
            m[0x30] = 1;
            m[0x40] = 1;                        // its height is known
            m[0x60] = static_cast<u8>(group);
            m[0x61] = static_cast<u8>(i);
            m[0x62] = route[i].number;
        }
        taken[group] = true;
        ++lent;
    }
    return lent;
}

// What the compass and its plate are shown as a marker, copied from one of the game's. Nothing ever counts its users down to zero.
inline void StandIn(u8* m, const u8* real, u64 id, const float* pos) {
    std::memcpy(m, real, kMarkerSize);
    const auto put = [&](std::size_t at, const auto& v) { std::memcpy(m + at, &v, sizeof v); };
    u32 uses;
    std::memcpy(&uses, m + 0x08, sizeof uses);
    put(0x08, (uses & ~0x3FFFFFu) | 0x100000u);
    const float at[4] = {pos[0], pos[1], pos[2], pos[2]}, none[4]{};
    const unsigned picture = PictureOf(id);
    put(0x10, at);
    put(0x20, id);
    m[0x28] = kOwnMarker;
    put(0x2A, kNowhere);                        // the present area
    put(0x2C, u32{kOnMap | kInHud});
    m[0x30] |= 1;
    m[0x41] = m[0x42] = 0;
    put(0x50, none);
    m[0x60] = static_cast<u8>(picture / 11);
    m[0x61] = 1;                                // as in Answer
    m[0x62] = static_cast<u8>(picture % 11);
}
// The icon in the middle of the screen is the one the scanner removes, edits or continues a route from. When that is a friend's, the player's own one next
// to it is meant, or nothing. The game's 256 icons of the HUD, and its own measure for "in the middle".
constexpr std::size_t kSlots = 256, kSlotSize = 0x230;
constexpr float kMiddle = 2025;                 // pixels, squared
inline const u8* OwnInMiddle(const u8* slots) {
    const u8* best = nullptr;
    float least = kMiddle;
    for (const u8* s = slots; s < slots + kSlots * kSlotSize; s += kSlotSize) {
        u64 id;
        u16 icon;
        float off[3];
        std::memcpy(&id, s, sizeof id);
        std::memcpy(&icon, s + 8, sizeof icon);
        std::memcpy(off, s + 0x30, sizeof off);
        const float away = off[0] * off[0] + off[1] * off[1] + off[2] * off[2];
        if (icon == kMarkerIcon && id && !IsPin(id) && s[0x28] && s[0x29] && away < least) { best = s; least = away; }
    }
    return best;
}

// ---- where a player is, or was last
struct Spot {
    double pos[3]{};
    u16 area = 0;
    bool with = false;             // in the session's world, or on the way back into it
    bool there = false;            // the place is one
    u64 waits_ms = 0;              // since when he loads, or waits for the host's world
};
constexpr u64 kWaitLimit = 60000;
// away: his line is down. The host keeps his place and all he made for minutes, but he is not there.
inline void See(Spot& s, const PresenceWire& w, bool away, u64 now) {
    const Phase phase = w.phase < static_cast<u8>(Phase::count) ? static_cast<Phase>(w.phase) : Phase::boot;
    if (away || phase == Phase::boot || phase == Phase::title) { s = {}; return; }
    // Not in the session's world, but he was: he has it fetched once more, and still stands, or lies dead, in the old one.
    const bool waits = phase == Phase::loading || !(w.flags & 1);
    if (!waits) s.waits_ms = 0;
    else if (!s.waits_ms) s.waits_ms = now;
    s.with = w.flags & 1 || w.last_area;
    s.there = w.last_area && Place(w.last_pos);
    s.area = w.last_area;
    std::copy_n(w.last_pos, 3, s.pos);
}
inline bool Seen(const Spot& s, u64 now) { return s.there && (!s.waits_ms || now - s.waits_ms <= kWaitLimit); }

// ---- what is shown of all the others' markers
struct Foreign { u32 who = 0; Table table; };
struct Pin {
    u32 who = 0;
    u8 group = 0, number = 0;      // number 0: the letter alone
    PinWire point;
    u64 id() const { return PinId(who, group, number, point.index); }
};
struct Choice {
    std::vector<Pin> pins;
    std::vector<std::vector<PinWire>> lines;
};
constexpr std::size_t kMostPins = 64, kMostLines = 40;    // the map takes 256 icons, and ours come before the game's own
constexpr std::size_t kMostInHud = 20;

inline bool Alike(const Group& a, const Group& b) {
    return a.area == b.area && a.points.size() == b.points.size() && std::equal(a.points.begin(), a.points.end(), b.points.begin(), [](const PinWire& x, const PinWire& y) {
        return x.number == y.number && Near(x, y);
    });
}
// Of one area. What is on the map already is not shown again: a guest has a copy of the host's.
// Single markers come first, then the points of routes, and the players take turns.
inline Choice Choose(const std::vector<Foreign>& all, const Table& own, u16 area, std::size_t most_pins = kMostPins) {
    Choice c;
    std::vector<std::vector<Pin>> single(all.size()), route(all.size());
    std::array<std::vector<const Group*>, kGroups> shown;
    for (std::size_t g = 0; g < kGroups; ++g) shown[g].push_back(&own[g]);
    for (std::size_t p = 0; p < all.size(); ++p) {
        for (std::size_t g = 0; g < kGroups; ++g) {
            const Group& x = all[p].table[g];
            if (x.points.empty() || x.area != area || std::ranges::any_of(shown[g], [&](const Group* s) { return Alike(*s, x); })) continue;
            shown[g].push_back(&x);
            const bool lone = x.points.size() == 1;
            for (const PinWire& w : x.points)
                if (w.number) (lone ? single : route)[p].push_back({all[p].who, static_cast<u8>(g), lone ? u8{0} : w.number, w});
            if (!lone && c.lines.size() < kMostLines) c.lines.push_back(x.points);
        }
    }
    for (const auto* kind : {&single, &route}) {
        std::size_t most = 0;
        for (const auto& l : *kind) most = std::max(most, l.size());
        for (std::size_t i = 0; i < most; ++i)
            for (const auto& l : *kind) if (i < l.size() && c.pins.size() < most_pins) c.pins.push_back(l[i]);
    }
    return c;
}

// Single markers, then the points of routes that are nearest.
inline std::vector<Pin> ForHud(std::vector<Pin> pins, const double* from) {
    const auto away = [&](const Pin& p) { return p.number ? std::hypot(p.point.pos[0] - from[0], p.point.pos[1] - from[1]) : -1; };
    std::ranges::stable_sort(pins, {}, away);
    if (pins.size() > kMostInHud) pins.resize(kMostInHud);
    return pins;
}

} // namespace st2::map
