// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// When the host's world is worth a save, when one counts as done, and what the world played goes on from: tests/transfer_tests.cpp.
#include <algorithm>
#include <array>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>

#include "../core/bytes.hpp"
#include "session_save.hpp"

namespace st2::transfer {

// What the host's disk has of the things nobody wants to lose, by one sum for each kind of them.
// With others in the session "load the last save" after the host's death takes back what they did too: then it is never an old one.
constexpr u64 kSaveEvery = 180000, kSaveTogether = 60000, kSaveAgain = 30000;
using Sums = std::array<u64, 6>;
struct Disk {
    bool running = false, known = false;        // a save to a file is under way; `disk` says what the file holds
    Sums disk{}, going{}, now{};                // in the file, in the save under way, as seen last
    u64 next_ms = 0, saved_ms = 0;              // not before; the last save, or load
    bool unsaved() const { return known && now != disk; }
    bool due(u64 t) const { return unsaved() && t >= next_ms; }
    void NewWorld() { known = running = false; }
    void Loaded(u64 t, u64 every = kSaveEvery) { disk = now; known = true; saved_ms = t; next_ms = t + every; }
    void Begin(u64 t, const Sums& s, u64 every = kSaveEvery) { running = true; going = s; next_ms = t + every; }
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
// With others in the session not for an enemy's area or a drive either: both can last long, and a copy for a guest is made there too.
constexpr bool GoodForOwn(u64 reasons, bool together) { return !(reasons & ~(together ? kNoReason | Reasons({2, 3, 34}) : kNoReason)); }
// A copy for a guest waits only for what is over soon and would stay in the copy: BTs, a fall, a fight (6, adrenaline: with bandits it is
// the only bit beside 2, their area), water, bosses, cargo on its way, a zip line, danger, a bike fight, a countdown, fire, an earthquake, enemies on the hunt, a catapult, a rope. Not for a drive or an enemy's area.
constexpr u64 kBadMoment = Reasons({1, 5, 6, 7, 8, 16, 17, 18, 19, 20, 22, 25, 27, 28, 29, 31, 33, 36, 37, 38, 41});
constexpr u64 kPatience = 20000;
constexpr bool GoodForGuests(u64 reasons, u64 waited_ms) { return waited_ms >= kPatience || !(reasons & kBadMoment); }

// The host's mission is over, and the game would load a file of its own: the world of all goes back to that. The mod's last save (it is there
// only while no file is newer) costs the others far less. The same for one who plays from a spot: the
// game's files are of another world. But if it leads straight into the next game over, the game's way is the way out.
constexpr u64 kOverAgain = 300000;
constexpr bool FromLastSave(bool together, bool have, u64 now, u64 last) { return together && have && (!last || now >= last + kOverAgain); }

// The game's slot for a save in memory, which never reaches a file.
constexpr std::int8_t kMemory = -2;
// Where a save the game starts goes. What a guest plays is his host's, whoever starts the save and whatever else is going on: it never goes to
// one of his own. Nor does what is played from a spot: it would go over one of the player's autosaves.
constexpr std::int8_t SlotFor(bool guest, bool spot, std::int8_t asked) { return guest || spot ? kMemory : asked; }

// True until the end of the block, also when that is a fault.
struct Raised {
    bool& flag;
    explicit Raised(bool& f) : flag(f) { flag = true; }
    ~Raised() { flag = false; }
    Raised(const Raised&) = delete;
};

// Something that costs everybody failed, and most likely fails again: twice as long until the next try each time, two minutes at most.
struct Pause {
    u64 first;
    unsigned row = 0;                           // failures in a row
    u64 until = 0;
    u64 Failed(u64 now) { const u64 ms = row < 16 ? std::min<u64>(first << row, 120000) : 120000; ++row; until = now + ms; return ms; }
    bool on(u64 now) const { return now < until; }
    void Now() { until = 0; }                   // one try at once; the next failure still counts as one more in the row
    void Well() { row = 0; until = 0; }
};

// Spots, for tests: `save keep` puts the newest copy of the world into a file, `save from` plays on from one. Why not now; null: nothing is
// against it.
struct Keeping { bool host, making, held, this_world; };
constexpr const char* NotKept(const Keeping& k) {
    return !k.host ? "only the host can" : k.making ? "a snapshot is being made" : !k.held ? "no snapshot is held: save first" : !k.this_world ? "the snapshot held is of another world: save first" : nullptr;
}
// making: not a copy that only waits for its moment, it is one of the new world then; at the title one waits as long as a guest does.
// save_waits: the game wants to save, and it would never come to it. Of a spot nothing is lost.
struct Starting { bool host, there, making, busy, save_waits, spot, coming; };
constexpr const char* NotFrom(const Starting& s) {
    return !s.host ? "only the host can" : s.coming ? "a spot is about to be loaded" : s.busy ? "the game saves or loads" : !s.there ? "neither in a world nor in the title's menu"
        : s.making ? "a snapshot is being made" : s.save_waits && !s.spot ? "a save of the game's waits for its turn" : nullptr;
}
// What follows the first `words` of a command, with the blanks in it: a path.
constexpr std::string_view After(std::string_view line, int words) {
    constexpr std::string_view blank = " \t";
    const auto skip = [&](std::size_t at) { line.remove_prefix(std::min(at, line.size())); };
    for (skip(line.find_first_not_of(blank)); words--; skip(line.find_first_not_of(blank))) skip(line.find_first_of(blank));
    return line.substr(0, line.find_last_not_of(blank) + 1);
}

// Which state is played, by the numbers the game gives its saves (session_save.hpp has the rest).
struct Played : kept::Now {
    kept::Id id{};                                        // the save it was loaded from, or the mod's own newest
    std::map<kept::Id, kept::Now> own;                    // the mod's saves this run has met
    void Fresh(u64 new_line) { static_cast<Now&>(*this) = {new_line}; id = {}; }        // a new game
    // A spot. The save in it may be one of a session of his: from now on that number means the spot, until he plays the session's file itself.
    void Spot(const kept::Id& save) { static_cast<Now&>(*this) = {0, 0, true}; id = save; own[save] = *this; }
    // True: nobody knows this save, it begins a line of its own.
    bool Loaded(const kept::Id& save, const kept::Journal& game, u64 new_line) {
        id = save;
        if (const auto it = own.find(save); it != own.end()) { static_cast<Now&>(*this) = it->second; return false; }
        if (const kept::GameSave* g = game.Find(save)) { static_cast<Now&>(*this) = {g->line, g->base}; return false; }
        static_cast<Now&>(*this) = {new_line};
        return true;
    }
    // The mod made a save of what is played: until its file is there, it goes on from the same as before.
    void Made(const kept::Id& save) { id = save; own[save] = *this; }
    // Its file is there. He may be playing something else by now.
    void Stored(const kept::Id& save, const kept::Now& in_file) { own[save] = in_file; if (id == save) static_cast<Now&>(*this) = in_file; }
};

} // namespace st2::transfer
