// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// When the host's world is worth a save, when one counts as done, and what the world played goes on from: tests/transfer_tests.cpp.
#include <array>
#include <initializer_list>
#include <map>

#include "../core/bytes.hpp"
#include "session_save.hpp"

namespace st2::transfer {

// What the host's disk has of the things nobody wants to lose, by one sum for each kind of them.
constexpr u64 kSaveEvery = 180000, kSaveAgain = 30000;
using Sums = std::array<u64, 6>;
struct Disk {
    bool running = false, known = false;        // a save to a file is under way; `disk` says what the file holds
    Sums disk{}, going{}, now{};                // in the file, in the save under way, as seen last
    u64 next_ms = 0, saved_ms = 0;              // not before; the last save, or load
    bool unsaved() const { return known && now != disk; }
    bool due(u64 t) const { return unsaved() && t >= next_ms; }
    void NewWorld() { known = running = false; }
    void Loaded(u64 t) { disk = now; known = true; saved_ms = t; next_ms = t + kSaveEvery; }
    void Begin(u64 t, const Sums& s) { running = true; going = s; next_ms = t + kSaveEvery; }
    // result: the game's, set to 0 when this save began. 1 done, 2 failed, still 0: the game dropped it without a word.
    bool End(u64 t, u8 result) {
        running = false;
        if (result != 1) { next_ms = t + kSaveAgain; return false; }
        disk = now = going;
        known = true;
        saved_ms = t;
        return true;
    }
};

// Why the game would not save at this moment (EDSUnsaveReason, docs/re/save-flow.md, section 8), one bit for each reason.
constexpr u64 Reasons(std::initializer_list<int> bits) { u64 m = 0; for (const int b : bits) m |= 1ull << b; return m; }
// The host's own save waits for all of them but these: 0 is none, 21 the firing range, which stops no autosave of the game's either.
constexpr u64 kNoReason = Reasons({0, 21});
// A copy for a guest waits only for what is over soon and would stay in the copy: BTs, a fall, a fight (6, adrenaline: with bandits it is
// the only bit beside 2, their area), water, bosses, cargo on its way, a zip line, danger, a bike fight, a countdown, fire, an earthquake, enemies on the hunt, a catapult, a rope. Not for a drive or an enemy's area.
constexpr u64 kBadMoment = Reasons({1, 5, 6, 7, 8, 16, 17, 18, 19, 20, 22, 25, 27, 28, 29, 31, 33, 36, 37, 38, 41});
constexpr u64 kPatience = 20000;
constexpr bool GoodForGuests(u64 reasons, u64 waited_ms) { return waited_ms >= kPatience || !(reasons & kBadMoment); }

// Which state is played, by the numbers the game gives its saves (session_save.hpp has the rest).
struct Played : kept::Now {
    kept::Id id{};                                        // the save it was loaded from, or the mod's own newest
    std::map<kept::Id, kept::Now> own;                    // the mod's saves this run has met
    void Fresh(u64 new_line) { line = new_line; base = 0; id = {}; }        // a new game
    // True: nobody knows this save, it begins a line of its own.
    bool Loaded(const kept::Id& save, const kept::Journal& game, u64 new_line) {
        id = save;
        if (const auto it = own.find(save); it != own.end()) { static_cast<Now&>(*this) = it->second; return false; }
        if (const kept::GameSave* g = game.Find(save)) { line = g->line; base = g->base; return false; }
        line = new_line;
        base = 0;
        return true;
    }
    // The mod made a save of what is played: until its file is there, it goes on from the same as before.
    void Made(const kept::Id& save) { id = save; own[save] = *this; }
    // Its file is there. He may be playing something else by now.
    void Stored(const kept::Id& save, const kept::Now& in_file) { own[save] = in_file; if (id == save) static_cast<Now&>(*this) = in_file; }
};

} // namespace st2::transfer
