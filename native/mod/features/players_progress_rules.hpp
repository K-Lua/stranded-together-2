// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What a guest earned, as it is kept in a file, and what of it goes back into the host's world. Nothing here touches the game.
// Which value is whose, and why: docs/re/progress.md.
#include <nmmintrin.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "../../core/bytes.hpp"
#include "../session_save.hpp"

namespace st2::progress {

// ---- the game's play record: how many of these numbers it has
constexpr std::size_t kCounts = 0x79, kPoints = 9, kSums = 0x2F, kSince = 0xA8;
// Orders done, by kind: every game counts every order, so the host's world has them all. And one number the game makes anew with every load.
constexpr bool SharedCount(std::size_t i) { return (i >= 0x17 && i <= 0x1E) || i == 0x76; }

constexpr bool SharedPoints(std::size_t i) { return i == 7; }        // the seconds played: the game writes its own clock there all the time

struct Record {
    std::vector<u32> counts;
    std::vector<u64> points;
    std::vector<double> sums;
    Bytes since;                 // how it stood at the last rest: the report of the next one tells the difference
    bool operator==(const Record&) const = default;
};
constexpr std::size_t kLikes = 6 + 26 + 26;      // in all, by kind, and by kind those the next rest makes points of

// ---- the skills
struct Skill {
    u32 mark = 0;                // the game's own mark of it in saves
    u64 place = 0;               // on the board
    u8 seen = 0, number = 0;
    bool operator==(const Skill&) const = default;
};
struct Skills {
    std::vector<Skill> owned;
    std::vector<u32> active;     // in the order they were put on
    bool operator==(const Skills&) const = default;
};
struct SkillPlan {
    std::vector<Skill> unlock;
    std::vector<u32> off, on;    // in this order
    bool operator==(const SkillPlan&) const = default;
};
// Nothing is taken away: what the host's world has unlocked stays so. Active is what the player had active.
inline SkillPlan PlanSkills(const Skills& here, const Skills& own) {
    SkillPlan p;
    for (const Skill& s : own.owned) if (std::ranges::none_of(here.owned, [&](const Skill& h) { return h.mark == s.mark; })) p.unlock.push_back(s);
    const std::size_t same = static_cast<std::size_t>(std::ranges::mismatch(here.active, own.active).in1 - here.active.begin());
    p.off.assign(here.active.rbegin(), here.active.rend() - static_cast<std::ptrdiff_t>(same));
    p.on.assign(own.active.begin() + static_cast<std::ptrdiff_t>(same), own.active.end());
    return p;
}

// ---- a look for vehicles, one of the three the player can keep
struct Preset {
    std::array<u16, 4> parts{};
    u32 more = 0;
    std::string name;
    bool operator==(const Preset&) const = default;
};
constexpr std::size_t kPresets = 3;

// ---- all of it. What the game did not have, or an older file does not, is left as the host's world has it.
struct Progress {
    std::optional<Record> record;
    std::optional<std::vector<i64>> likes;
    std::optional<Skills> skills;
    std::optional<Bytes> music, training;        // as the game itself writes them into a save
    std::optional<std::vector<Preset>> presets;
    bool operator==(const Progress&) const = default;
};
// The game reads these two itself, and by its number for how they are written.
struct Section { u32 begin, end, version; };
constexpr Section kMusic{0x01B35E1E, 0x1F2D9C0E, 5}, kTraining{0x57EC0543, 0x098DEF7D, 2};
constexpr std::size_t kMusicBytes = 0x1910;

// ---- the file. Two of them take turns, so whatever happens to one, the one before is still there.
struct Head {
    u32 magic = 0x50325453, version = 1;         // "ST2P"
    u64 account = 0, campaign = 0, order = 0, bytes = 0, sum = 0;
};
static_assert(sizeof(Head) == 48);
enum class Part : u16 { record = 1, likes, skills, music, training, presets };

inline u64 SumOf(Head h, const u8* body) { h.sum = 0; return kept::Mix(kept::Mix(1, &h, sizeof h), body, static_cast<std::size_t>(h.bytes)); }

inline Bytes Encode(const Progress& p, u64 account, u64 campaign, u64 order) {
    Bytes body;
    Writer w(body);
    const auto part = [&](Part t, const auto& fill) {
        Bytes b;
        Writer in(b);
        fill(in);
        w.U16(static_cast<u16>(t));
        w.Blob(b);
    };
    if (p.record) part(Part::record, [&](Writer& o) {
        o.Var(p.record->counts.size());
        for (const u32 v : p.record->counts) o.U32(v);
        o.Var(p.record->points.size());
        for (const u64 v : p.record->points) o.U64(v);
        o.Var(p.record->sums.size());
        for (const double v : p.record->sums) o.F64(v);
        o.Blob(p.record->since);
    });
    if (p.likes) part(Part::likes, [&](Writer& o) { for (const i64 v : *p.likes) o.U64(static_cast<u64>(v)); });
    if (p.skills) part(Part::skills, [&](Writer& o) {
        o.Var(p.skills->owned.size());
        for (const Skill& s : p.skills->owned) { o.U32(s.mark); o.U64(s.place); o.U8(s.seen); o.U8(s.number); }
        o.Var(p.skills->active.size());
        for (const u32 v : p.skills->active) o.U32(v);
    });
    if (p.music) part(Part::music, [&](Writer& o) { o.U32(kMusic.version); o.Blob(*p.music); });
    if (p.training) part(Part::training, [&](Writer& o) { o.U32(kTraining.version); o.Blob(*p.training); });
    if (p.presets) part(Part::presets, [&](Writer& o) {
        for (const Preset& v : *p.presets) { for (const u16 x : v.parts) o.U16(x); o.U32(v.more); o.Str(v.name); }
    });
    Head h{.account = account, .campaign = campaign, .order = order, .bytes = body.size()};
    h.sum = SumOf(h, body.data());
    Bytes all;
    Writer out(all);
    out.Raw(&h, sizeof h);
    out.Raw(body.data(), body.size());
    return all;
}

struct File { u64 order = 0; Progress progress; };
// None: not a whole file of this player in this campaign. A part that is new to this version, or not as it has to be, is left out.
inline std::optional<File> Decode(const Bytes& all, u64 account, u64 campaign) {
    Head h;
    if (all.size() < sizeof h) return {};
    std::memcpy(static_cast<void*>(&h), all.data(), sizeof h);
    if (h.magic != Head{}.magic || h.version != Head{}.version || h.account != account || h.campaign != campaign || h.bytes != all.size() - sizeof h) return {};
    const u8* body = all.data() + sizeof h;
    if (SumOf(h, body) != h.sum) return {};
    File f{h.order, {}};
    Reader r(body, static_cast<std::size_t>(h.bytes));
    while (r.ok() && r.left()) {
        const Part t = static_cast<Part>(r.U16());
        const Bytes b = r.Blob();
        if (!r.ok()) return {};
        Reader in(b);
        if (t == Part::record) {
            Record v;
            if (in.Var() == kCounts) for (std::size_t i = 0; i < kCounts; ++i) v.counts.push_back(in.U32());
            if (in.Var() == kPoints) for (std::size_t i = 0; i < kPoints; ++i) v.points.push_back(in.U64());
            if (in.Var() == kSums) for (std::size_t i = 0; i < kSums; ++i) v.sums.push_back(in.F64());
            v.since = in.Blob(kSince);
            if (in.done() && v.counts.size() == kCounts && v.points.size() == kPoints && v.sums.size() == kSums && v.since.size() == kSince &&
                std::ranges::all_of(v.sums, [](double x) { return std::isfinite(x); })) f.progress.record = std::move(v);
        } else if (t == Part::likes) {
            std::vector<i64> v;
            for (std::size_t i = 0; i < kLikes; ++i) v.push_back(static_cast<i64>(in.U64()));
            if (in.done()) f.progress.likes = std::move(v);
        } else if (t == Part::skills) {
            Skills v;
            for (u64 n = in.Var(); in.ok() && n; --n) { Skill s; s.mark = in.U32(); s.place = in.U64(); s.seen = in.U8(); s.number = in.U8(); v.owned.push_back(s); }
            for (u64 n = in.Var(); in.ok() && n; --n) v.active.push_back(in.U32());
            if (in.done()) f.progress.skills = std::move(v);
        } else if (t == Part::music) {
            const u32 version = in.U32();
            Bytes v = in.Blob();
            if (in.done() && version == kMusic.version && v.size() == kMusicBytes) f.progress.music = std::move(v);
        } else if (t == Part::training) {
            const u32 version = in.U32();
            Bytes v = in.Blob();
            if (in.done() && version == kTraining.version && !v.empty()) f.progress.training = std::move(v);
        } else if (t == Part::presets) {
            std::vector<Preset> v(kPresets);
            for (Preset& x : v) { for (u16& y : x.parts) y = in.U16(); x.more = in.U32(); x.name = in.Str(1024); }
            if (in.done()) f.progress.presets = std::move(v);
        }
    }
    return r.done() ? std::optional(std::move(f)) : std::nullopt;
}

// ---- what the game's own readers want: a section with its two marks, and where they are
inline u32 Crc(u32 v) { return _mm_crc32_u32(0, v); }
// The game reads one before and after each section and ends itself at once if it is another.
inline u32 Mark(u32 tag) { const u32 h = Crc(0x12345678); return ((h >> 2) + h * 0x40 + Crc(tag) + 0x9E3779B9) ^ h; }
inline Bytes Wrap(const Section& s, const Bytes& body) {
    Bytes b;
    Writer w(b);
    w.U32(Mark(s.begin));
    w.Raw(body.data(), body.size());
    w.U32(Mark(s.end));
    b.resize(b.size() + 16);                     // it never reads up to the very end
    return b;
}
struct Entry { u64 at = 0; u32 tag = 0, pad = 0, hash = 0, pad2 = 0; };          // of the game's map: where a section is, and its version above that
static_assert(sizeof(Entry) == 24);
inline std::vector<Entry> Tags(const Section& s, std::size_t body) {
    const u32 a = Crc(s.begin) | 0x80000000, b = Crc(s.end) | 0x80000000;
    std::size_t n = 2;
    while (((a ^ b) & (n - 1)) == 0) n *= 2;     // each in its own place: nothing to resolve
    std::vector<Entry> all(n);
    all[a & (n - 1)] = {u64{s.version} << 32, s.begin, 0, a, 0};
    all[b & (n - 1)] = {4 + body, s.end, 0, b, 0};
    return all;
}

// ---- how hard the game is: the game has one level more than its number says
struct Level {
    u8 number = 0, brutal = 0;
    bool operator==(const Level&) const = default;
};
constexpr bool Sane(const Level& l) { return l.number <= 5 && l.brutal <= 1; }

} // namespace st2::progress
