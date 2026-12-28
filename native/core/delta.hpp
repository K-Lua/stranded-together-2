// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What is new in some bytes for one who has others that are much like them: two saves of the same world. The result is made to be compressed
// afterwards. Who applies it checks a sum over the outcome: the wrong old bytes give a wrong result, never a crash.
//   u32 size of the first part; first part: per piece Var new bytes, Var bytes to copy, Var where from, against where the last copy ended
//   (zigzag); second part: all new bytes.
#include <algorithm>

#include "bytes.hpp"

namespace st2 {

inline Bytes MakeDelta(const Bytes& old, const Bytes& now) {
    constexpr std::size_t kBlock = 24, kStep = 8;
    constexpr unsigned kTable = 21;
    const auto hash = [](const u8* p) {
        u64 a, b, c;
        std::memcpy(&a, p, 8);
        std::memcpy(&b, p + 8, 8);
        std::memcpy(&c, p + 16, 8);
        return static_cast<std::size_t>(((a * 0x9E3779B97F4A7C15ull ^ b) * 0xC2B2AE3D27D4EB4Full ^ c) * 0x165667B19E3779F9ull >> (64 - kTable));
    };
    std::vector<u32> at(std::size_t{1} << kTable, ~0u);
    for (std::size_t i = old.size() < kBlock ? 0 : (old.size() - kBlock) / kStep * kStep + kStep; i; ) { i -= kStep; at[hash(old.data() + i)] = static_cast<u32>(i); }
    Bytes first, second;
    Writer w(first);
    std::size_t done = 0, i = 0, next = 0;      // written so far; looked at so far; where the old bytes go on if nothing moved
    const auto length = [&](std::size_t from, std::size_t to) {
        std::size_t n = 0;
        const std::size_t most = from < old.size() ? std::min(old.size() - from, now.size() - to) : 0;
        for (u64 a, b; n + 8 <= most; n += 8) {
            std::memcpy(&a, old.data() + from + n, 8);
            std::memcpy(&b, now.data() + to + n, 8);
            if (a != b) break;
        }
        while (n < most && old[from + n] == now[to + n]) ++n;
        return n;
    };
    while (i + 8 <= now.size()) {
        std::size_t from = next + (i - done), n = length(from, i);
        if (n < 8) {
            n = 0;
            if (i + kBlock <= now.size()) if (const u32 p = at[hash(now.data() + i)]; p != ~0u) { from = p; n = length(from, i); }
            if (n < kBlock) { ++i; continue; }
            while (i > done && from && old[from - 1] == now[i - 1]) { --i; --from; ++n; }
        }
        w.Var(i - done);
        w.Var(n);
        const i64 moved = static_cast<i64>(from) - static_cast<i64>(next);
        w.Var(static_cast<u64>(moved) << 1 ^ static_cast<u64>(moved >> 63));
        second.insert(second.end(), now.begin() + static_cast<std::ptrdiff_t>(done), now.begin() + static_cast<std::ptrdiff_t>(i));
        done = i += n;
        next = from + n;
    }
    second.insert(second.end(), now.begin() + static_cast<std::ptrdiff_t>(done), now.end());
    Bytes out;
    Writer o(out);
    o.U32(static_cast<u32>(first.size()));
    o.Raw(first.data(), first.size());
    o.Raw(second.data(), second.size());
    return out;
}

// False: this is no delta for these bytes, or its result is not `size` bytes long.
inline bool ApplyDelta(const Bytes& old, const Bytes& delta, std::size_t size, Bytes& now) {
    Reader all(delta);
    const std::size_t n = all.U32();
    const u8* p = all.Take(n);
    if (!p) return false;
    Reader first(p, n);
    now.clear();
    now.reserve(size);
    std::size_t next = 0;
    while (first.left()) {
        const u64 fresh = first.Var(), copy = first.Var(), z = first.Var();
        const std::size_t from = next + static_cast<std::size_t>(z >> 1 ^ (0 - (z & 1)));
        const u8* b = all.Take(static_cast<std::size_t>(fresh));
        if (!first.ok() || !b || from > old.size() || copy > old.size() - from || now.size() + fresh > size || copy > size - now.size() - fresh) return false;
        now.insert(now.end(), b, b + fresh);
        now.insert(now.end(), old.begin() + static_cast<std::ptrdiff_t>(from), old.begin() + static_cast<std::ptrdiff_t>(from + copy));
        next = from + static_cast<std::size_t>(copy);
    }
    const std::size_t rest = all.left();
    if (now.size() + rest != size) return false;
    const u8* b = all.Take(rest);
    now.insert(now.end(), b, b + rest);
    return true;
}

} // namespace st2
