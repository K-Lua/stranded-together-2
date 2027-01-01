// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The lines that begin and are cut, of whoever speaks, for a feature that wants to know. The detours are those of players_voice.cpp.
#include <atomic>
#include <mutex>
#include <vector>

#include "../common.hpp"

namespace st2::voice_tap {
struct Said { Guid speaker, sentence; u64 t = 0; };      // no sentence: cut
inline std::atomic<bool> on{false};
inline std::mutex mx;
inline std::vector<Said> said;
inline void Tell(const Guid& speaker, const Guid& sentence) {
    if (!on.load(std::memory_order_relaxed)) return;
    std::lock_guard l(mx);
    if (said.size() < 64) said.push_back({speaker, sentence, NowMs()});
}
inline std::vector<Said> Take() { std::vector<Said> v; std::lock_guard l(mx); v.swap(said); return v; }
} // namespace st2::voice_tap
