// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The lights a player has on: which light, on which piece of his gear, and its colour. And what glows on him without being a light: the brightness and colour
// the game gives single parts of his suit and gear. Without the game.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <tuple>
#include <vector>

#include "../../core/bytes.hpp"
#include "../common.hpp"
#include "../types.hpp"

namespace st2::lights {

struct Light {
    u8 field = 0;                   // of the gear
    Guid resource;                  // of the light component
    u8 tinted = 0;                  // it has a colour of its own instead of the one in the resource
    i16 colour[4]{};                // in 1/64; the brightness is in it
    bool SameLight(const Light& o) const { return field == o.field && resource == o.resource; }
};
constexpr std::size_t kMost = 24, kBytes = 26;
constexpr double kColourMs = 500;   // the game fades colours in every frame: that alone is told no more often

inline i16 Pack(float v) { return std::isfinite(v) ? static_cast<i16>(std::lround(std::clamp(v, -500.f, 500.f) * 64)) : i16{0}; }
inline float Unpack(i16 v) { return static_cast<float>(v) / 64; }

inline Bytes Write(const std::vector<Light>& all) {
    Bytes b;
    Writer w(b);
    for (std::size_t i = 0; i < all.size() && i < kMost; ++i) {
        w.U8(all[i].field);
        w.Raw(&all[i].resource, 16);
        w.U8(all[i].tinted);
        for (const i16 c : all[i].colour) w.U16(static_cast<u16>(c));
    }
    return b;
}
inline bool Read(const Bytes& b, std::vector<Light>& all) {
    all.clear();
    if (b.size() % kBytes || b.size() / kBytes > kMost) return false;
    Reader r(b);
    while (r.left()) {
        Light l;
        l.field = r.U8();
        l.resource = r.Pod<Guid>();
        l.tinted = r.U8();
        for (i16& c : l.colour) c = r.Pod<i16>();
        if (!l.resource || l.tinted > 1) { all.clear(); return false; }
        all.push_back(l);
    }
    return r.done();
}

// Is this worth telling? On and off at once, a colour alone not more often than that, and not for a step nobody sees.
inline bool Tell(const std::vector<Light>& now, const std::vector<Light>& told, double since_ms) {
    if (now.size() != told.size()) return true;
    bool colour = false;
    for (std::size_t i = 0; i < now.size(); ++i) {
        if (!now[i].SameLight(told[i]) || now[i].tinted != told[i].tinted) return true;
        for (int k = 0; k < 4 && now[i].tinted; ++k) colour |= std::abs(now[i].colour[k] - told[i].colour[k]) > 1;
    }
    return colour && since_ms >= kColourMs;
}

// ---- parts that glow: values of the shaders, by the name the game has for them
constexpr u32 kGlowNames[] = {0x2B11751D, 0x3A3714ED, 0x58E13A70};     // brightness, that of the Dollman and the backpack, colour of the first
constexpr u8 kGlowCounts[] = {1, 1, 3};
struct Glow {
    u8 field = 0;                   // of the gear, 0 = the body itself
    u8 has = 0;                     // a bit per name
    i16 v[5]{};                     // brightness in 1/64, the other one too, colour in 1/4096: those of name n begin at n
    u32 part = 0;                   // 0 = all of it
    auto Look() const { return std::tie(field, has, v[0], v[1], v[2], v[3], v[4]); }
    bool SamePart(const Glow& o) const { return field == o.field && part == o.part && has == o.has; }
    bool operator==(const Glow& o) const { return Look() == o.Look() && part == o.part; }
    bool operator<(const Glow& o) const { return Look() != o.Look() ? Look() < o.Look() : part < o.part; }
    static float Step(unsigned name) { return name == 2 ? 4096.f : 64.f; }
    void Put(unsigned name, const float* from) {
        has |= static_cast<u8>(1 << name);
        for (unsigned k = 0; k < kGlowCounts[name]; ++k)
            v[name + k] = std::isfinite(from[k]) ? static_cast<i16>(std::lround(std::clamp(from[k] * Step(name), -32000.f, 32000.f))) : i16{0};
    }
    void Get(unsigned name, float* to) const { for (unsigned k = 0; k < kGlowCounts[name]; ++k) to[k] = static_cast<float>(v[name + k]) / Step(name); }
};
constexpr std::size_t kGlowHead = 13, kGlowBytes = 900;      // a field of an object holds no more

// Many parts glow alike, so each look is told once with the parts that have it. The list has to be sorted.
inline Bytes Write(const std::vector<Glow>& all) {
    Bytes b;
    Writer w(b);
    for (std::size_t i = 0; i < all.size();) {
        if (b.size() + kGlowHead + 4 > kGlowBytes) break;
        std::size_t n = 1;
        const std::size_t room = std::min<std::size_t>(255, (kGlowBytes - b.size() - kGlowHead) / 4);
        while (n < room && i + n < all.size() && all[i + n].Look() == all[i].Look()) ++n;
        w.U8(all[i].field);
        w.U8(all[i].has);
        for (const i16 v : all[i].v) w.U16(static_cast<u16>(v));
        w.U8(static_cast<u8>(n));
        for (std::size_t k = 0; k < n; ++k) w.U32(all[i + k].part);
        i += n;
    }
    return b;
}
inline bool Read(const Bytes& b, std::vector<Glow>& all) {
    all.clear();
    Reader r(b);
    while (r.left()) {
        Glow g;
        g.field = r.U8();
        g.has = r.U8();
        for (i16& v : g.v) v = r.Pod<i16>();
        const std::size_t n = r.U8();
        if (!n || !g.has || g.has > 7 || r.left() < n * 4) { all.clear(); return false; }
        for (std::size_t k = 0; k < n; ++k) { g.part = r.U32(); all.push_back(g); }
    }
    return true;
}
// Other parts at once, other values not more often than colours: some of them breathe.
inline bool Tell(const std::vector<Glow>& now, const std::vector<Glow>& told, double since_ms) {
    if (now == told) return false;
    if (now.size() != told.size() || since_ms >= kColourMs) return true;
    return !std::is_permutation(now.begin(), now.end(), told.begin(), [](const Glow& a, const Glow& b) { return a.SamePart(b); });
}

} // namespace st2::lights
