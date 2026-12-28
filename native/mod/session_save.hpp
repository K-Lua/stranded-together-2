// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The mod's own saves of the host's sessions: <ST2_DIR>\saves\<account>\session<n>.st2. Written by the mod, listed by the launcher.
// The game keeps ten autosaves and then writes over the oldest, and at its start it looks for no more than ten: any save of the mod among
// them would cost the player one of his own. So the mod's are not the game's files at all.
// One file holds one line of play, and only a state that comes from what is in it goes over it: every state has a number, and what is
// played now knows the number it goes on from. Rules only, no disk (session_file.hpp has that): tests/transfer_tests.cpp.
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace st2::kept {

using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i64 = std::int64_t;
using Id = std::array<std::uint8_t, 16>;        // the game gives every save one, and every campaign

inline constexpr const wchar_t* kFolder = L"saves";
inline constexpr int kFiles = 12;               // so many stay. More lines than that: the oldest goes
inline constexpr int kNumbers = 99;             // session0 to session98
inline constexpr int kOldFiles = 2;             // 0.1.0: session0 and session1 in kFolder itself. They do not say whose they are; nothing writes to them

#pragma pack(push, 1)
struct Head {
    u32 magic = 0x56535453, version = 2;
    u64 order = 0;              // the state's number, higher than that of every state before it, whatever the PC's clock says
    i64 unix_ms = 0;            // when it was written
    u64 bytes = 0;              // what follows the head. Until here it is the head of 0.1.0 (version 1), where a number was a session's
    u64 sum = 0;                // over this head, with 0 here, and what follows
    u64 owner = 0;              // whose: the name of the folder. Never the account itself
    u64 line = 0;               // one for each line of play
    Id campaign{};              // the game's own: another one with every New Game
    u32 play_s = 0;             // played in all, by the game's clock. 0: not known
    std::uint16_t area = 0;
};
#pragma pack(pop)
inline constexpr std::size_t kOldHead = 32;

inline u64 Mix(u64 h, const void* data, std::size_t n) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    for (; n; ) {
        u64 v = 0;
        const std::size_t k = std::min<std::size_t>(n, 8);
        std::memcpy(&v, p, k);
        h = (h ^ v) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
        p += k;
        n -= k;
    }
    return h;
}
inline u64 Sum(Head h, const void* body, std::size_t n) { h.sum = 0; return Mix(Mix(h.bytes, &h, sizeof h), body, n); }

// other: of another version of the mod, or of another account. Only good ones are played, written over or dropped; all others are left alone.
enum class Is { none, busy, other, damaged, good };
struct File {
    int n = 0;
    bool old = false;           // of 0.1.0
    Is is = Is::none;
    Head head;
    u64 size = 0, time = 0;     // as the disk has them: so nobody reads a file twice
};
// From the head alone. have: how much of it could be read; size: of the whole file.
inline Is Judge(const Head& h, std::size_t have, u64 size, bool old, u64 owner) {
    if (have < kOldHead || h.magic != Head{}.magic) return Is::damaged;
    if (h.version != (old ? 1u : Head{}.version)) return Is::other;
    const std::size_t head = old ? kOldHead : sizeof(Head);
    if (have < head || !h.order || !h.bytes || size != head + h.bytes) return Is::damaged;
    return old || h.owner == owner ? Is::good : Is::other;
}
// How a file is called in st2.ini, and on the disk.
inline std::string Ref(const File& f) { return (f.old ? "old" : "") + std::to_string(f.n); }
inline bool ParseRef(std::string_view s, int& n, bool& old) {
    old = s.starts_with("old");
    if (old) s.remove_prefix(3);
    const auto r = std::from_chars(s.data(), s.data() + s.size(), n);
    return !s.empty() && s.size() <= 2 && s[0] != '-' && r.ec == std::errc() && r.ptr == s.data() + s.size() && n < (old ? kOldFiles : kNumbers);
}

inline bool Fine(const File& f) { return f.is == Is::good && !f.old; }
// The state that came last. -1: none.
inline int Newest(const std::vector<File>& files) {
    int at = -1;
    for (int i = 0; i < static_cast<int>(files.size()); ++i)
        if (Fine(files[i]) && (at < 0 || files[i].head.order > files[at].head.order)) at = i;
    return at;
}

// What is played now.
struct Now {
    u64 line = 0;
    u64 base = 0;               // the newest state in a file of the mod's that it comes from. 0: none
    bool spot = false;          // it comes from a spot (`save from`): nothing of it goes into a file
};
// The file that may be written over: what it holds is what the present state goes on from. -1: a file of its own, because in every other
// one there is something that would be lost.
inline int Place(const std::vector<File>& files, const Now& now) {
    for (int i = 0; now.base && i < static_cast<int>(files.size()); ++i)
        if (Fine(files[i]) && files[i].head.line == now.line && files[i].head.order == now.base) return i;
    return -1;
}
// Which file goes when there are too many, -1: none has to. First what a player left behind when he went back within a line, a retry
// point say, beginning with the one that has the least play time more than where he went on. Then the line that rested longest, but never the
// longest played one: a dozen short tries must not cost the campaign.
inline int TooMany(const std::vector<File>& files) {
    int count = 0, oldest = -1, left = -1, longest = -1;
    i64 least = 0;
    for (int i = 0; i < static_cast<int>(files.size()); ++i)
        if (Fine(files[i]) && (longest < 0 || files[i].head.play_s > files[longest].head.play_s)) longest = i;
    for (int i = 0; i < static_cast<int>(files.size()); ++i) {
        if (!Fine(files[i])) continue;
        const Head& h = files[i].head;
        ++count;
        if (i == longest) continue;
        const Head* newest = &h;
        for (const File& f : files) if (Fine(f) && f.head.line == h.line && f.head.order > newest->order) newest = &f.head;
        if (newest == &h) {
            if (oldest < 0 || h.order < files[oldest].head.order) oldest = i;
            continue;
        }
        const i64 more = static_cast<i64>(h.play_s) - newest->play_s;
        if (left < 0 || more < least || (more == least && h.order < files[left].head.order)) { left = i; least = more; }
    }
    return count <= kFiles ? -1 : left >= 0 ? left : oldest;
}

// The saves the game made or loaded while the mod was there: which line they belong to. In <account>\game.txt; what is lost of it only
// means a file more. order: as in Head, the number of the save among all states; 0: it was there before the mod knew it.
struct GameSave { Id id{}; u64 line = 0, base = 0, order = 0; u32 play_s = 0; i64 unix_ms = 0; };
class Journal {
public:
    static constexpr std::size_t kMost = 1000;
    const GameSave* Find(const Id& id) const { for (const GameSave& g : list_) if (g.id == id) return &g; return nullptr; }
    // The launcher knows the game's files by their time only.
    const GameSave* At(i64 file_ms) const {
        const GameSave* best = nullptr;
        for (const GameSave& g : list_) if (g.order && Away(g, file_ms) < 15000 && (!best || Away(g, file_ms) < Away(*best, file_ms))) best = &g;
        return best;
    }
    void Add(const GameSave& g) {
        std::erase_if(list_, [&](const GameSave& o) { return o.id == g.id; });
        list_.push_back(g);
        if (list_.size() > kMost) list_.erase(list_.begin());
    }
    u64 Highest() const { u64 v = 0; for (const GameSave& g : list_) v = std::max({v, g.order, g.base}); return v; }
    std::string Text() const {
        std::string out = "1\n";
        for (const GameSave& g : list_) {
            char b[160];
            for (const auto x : g.id) { std::snprintf(b, sizeof b, "%02x", x); out += b; }
            std::snprintf(b, sizeof b, " %llx %llx %llx %u %lld\n", static_cast<unsigned long long>(g.line), static_cast<unsigned long long>(g.base), static_cast<unsigned long long>(g.order), g.play_s, static_cast<long long>(g.unix_ms));
            out += b;
        }
        return out;
    }
    static Journal Parse(const std::string& text) {
        Journal j;
        if (!text.starts_with("1\n")) return j;
        for (std::size_t at = 2, end; (end = text.find('\n', at)) != text.npos; at = end + 1) {
            const std::string line = text.substr(at, end - at);
            GameSave g;
            unsigned long long l = 0, b = 0, o = 0;
            long long t = 0;
            char id[33]{};
            if (std::sscanf(line.c_str(), "%32[0-9a-f] %llx %llx %llx %u %lld", id, &l, &b, &o, &g.play_s, &t) != 6 || std::strlen(id) != 32) continue;
            for (std::size_t i = 0; i < 16; ++i) std::from_chars(id + 2 * i, id + 2 * i + 2, g.id[i], 16);
            g.line = l; g.base = b; g.order = o; g.unix_ms = t;
            j.Add(g);
        }
        return j;
    }

private:
    static i64 Away(const GameSave& g, i64 ms) { return g.unix_ms > ms ? g.unix_ms - ms : ms - g.unix_ms; }
    std::vector<GameSave> list_;
};

// The game's own newest save, as far as the asker knows it.
struct GameNewest { bool there = false; u64 order = 0; u32 play_s = 0; i64 unix_ms = 0; bool same_campaign = false; };
// Is the mod's state worth more than what the game would go on from? With a number the answer is certain. A save made without the mod has
// none: then the clock counts, and more play time in the same campaign, because the clock may be wrong or an old save was tried.
inline bool Ahead(const Head& h, const GameNewest& g) {
    if (!g.there) return true;
    if (g.order) return h.order > g.order;
    return h.unix_ms > g.unix_ms || (g.same_campaign && g.play_s && h.play_s > g.play_s);
}
// Another file of the same campaign with clearly more play time than the one that came last: the player may want that one. -1: none.
inline int Longer(const std::vector<File>& files, int than) {
    int at = -1;
    for (int i = 0; than >= 0 && i < static_cast<int>(files.size()); ++i)
        if (Fine(files[i]) && files[i].head.campaign == files[than].head.campaign && files[i].head.play_s > files[at < 0 ? than : at].head.play_s + (at < 0 ? 300 : 0)) at = i;
    return at;
}

} // namespace st2::kept
