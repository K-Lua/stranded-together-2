// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// How a porter suit looks: the game's own choice for Sam, told to the others and carried over to her suit. No game needed. docs/re/suit.md
#include <algorithm>
#include <array>
#include <cstring>
#include <string>

#include "../common.hpp"

namespace st2::suit {

inline constexpr u8 kPizza = 9, kAsus = 13, kPatterns = 15;     // the game's EDSPlayerCamouflageType, 0 is none
inline constexpr u8 kPlain = 1, kColours = 23, kGold = 30, kMirror = 31;

struct Look {
    u8 pattern = 0, colour = kPlain;
    bool operator==(const Look&) const = default;
};
inline bool Sane(const Look& l) { return l.pattern < kPatterns && ((l.colour >= kPlain && l.colour <= kColours) || l.colour == kGold || l.colour == kMirror); }

// What the game wants of the own Sam: a pattern takes the place of the colour. False: that is no look, keep the last one.
inline bool Wanted(u8 pattern, float colour, Look& out) {
    if (!(colour >= 0 && colour < 256)) return false;
    Look l{pattern, static_cast<u8>(colour)};
    if (l.pattern || !l.colour) l.colour = kPlain;
    if (!Sane(l)) return false;
    out = l;
    return true;
}
// Two suits and two metals are textures painted for Sam's suit alone. Hers gets the colours that come nearest.
inline u8 HoodOnTomorrow(const Look& l, const Look& her) { return l.pattern == kPizza ? u8{5} : her.colour; }   // the chef's is Mars Red
inline Look OnTomorrow(Look l) {
    if (l.pattern == kPizza) return {0, 8};       // Snow White
    if (l.pattern == kAsus) return {0, 2};        // Wolf Gray
    if (l.colour == kGold) return {0, 7};         // Emergency Yellow
    if (l.colour == kMirror) return {0, 8};       // Snow White
    return l;
}
inline Bytes Encode(const Look& l) { return {l.pattern, l.colour}; }
inline bool Decode(const Bytes& b, Look& out) {
    if (b.size() != 2 || !Sane({b[0], b[1]})) return false;
    out = {b[0], b[1]};
    return true;
}

// What the game's Customize Look page has set, as the game keeps it in one block: what is worn on head and face, the suit, its colours,
// Dollman's outfit. The bytes behind kSet belong to the open menu.
inline constexpr std::size_t kSet = 0x39;
using Page = std::array<u8, 0x3C>;
inline constexpr std::size_t kMask = 0, kCap = 1, kGlasses = 2, kPattern = 0x26, kColour = 0x28;
struct Choice { u8 at, size; u8 with = 0; };                    // with: chosen together with that one
inline constexpr Choice kChoices[] = {{0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 4}, {8, 4}, {0xC, 1}, {0xD, 1}, {0x10, 4}, {0x14, 4}, {0x18, 4}, {0x1C, 4}, {0x20, 4},
    {0x24, 1}, {0x25, 1}, {kPattern, 1, kColour}, {kColour, 4, kPattern}, {0x2C, 4}, {0x30, 4}, {0x34, 4}, {0x38, 1}};

// The player's own choices, one by one. A guest stands in the host's save and has the host's look on until he chooses: only what he
// changed himself in that page is his, and is put back after every load of the host's world and when he joins again.
class Kept {
public:
    // The page as it opened and as it was closed; touched, not 0: was another one in between, so what it ends with is chosen even if it is the
    // same. False: nothing chosen.
    bool Learn(const Page& before, const Page& after, const Page& touched = {}) {
        const auto changed = [&](std::size_t at) {
            for (const Choice& c : kChoices) if (c.at == at) return touched[at] || std::memcmp(&before[at], &after[at], c.size) != 0;
            return false;
        };
        bool any = false;
        for (const Choice& c : kChoices) {
            if (!changed(c.at) && !(c.with && changed(c.with))) continue;
            std::memcpy(&page_[c.at], &after[c.at], c.size);
            his_[c.at] = 1;
            any = true;
        }
        return any;
    }
    bool Any() const { return his_ != Page{}; }
    bool Has(std::size_t at) const { return his_[at] != 0; }
    Page Over(Page host) const {
        for (const Choice& c : kChoices) if (his_[c.at]) std::memcpy(&host[c.at], &page_[c.at], c.size);
        return host;
    }
    std::string File() const { return kHead + std::string(his_.begin(), his_.end()) + std::string(page_.begin(), page_.end()); }
    // False: not one of ours, or damaged. Nothing is kept then.
    bool Read(const std::string& file) {
        *this = {};
        const std::string head = kHead;
        if (file.size() != head.size() + 2 * sizeof(Page) || !file.starts_with(head)) return false;
        Kept k;
        std::memcpy(k.his_.data(), file.data() + head.size(), sizeof(Page));
        std::memcpy(k.page_.data(), file.data() + head.size() + sizeof(Page), sizeof(Page));
        for (std::size_t i = 0; i < sizeof(Page); ++i)
            if (k.his_[i] > 1 || (k.his_[i] && std::none_of(std::begin(kChoices), std::end(kChoices), [&](const Choice& c) { return c.at == i; }))) return false;
        float colour = 0;
        std::memcpy(&colour, &k.page_[kColour], sizeof colour);
        Look look;
        if (k.his_[kPattern] != k.his_[kColour] || (k.his_[kPattern] && !Wanted(k.page_[kPattern], colour, look))) return false;
        *this = k;
        return true;
    }
private:
    static constexpr const char* kHead = "ST2LOOK1";
    Page page_{}, his_{};
};

} // namespace st2::suit
