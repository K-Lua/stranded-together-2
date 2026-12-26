#pragma once
// When the host's world is worth a save, when one counts as done, and what the world played goes on from: tests/transfer_tests.cpp.
#include <array>
#include <utility>
#include <vector>

#include "../core/bytes.hpp"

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

// The game's saves that go on from the last one of the mod, or from the load if there is none yet. A host who loads one of them, as after a
// death, may write over the mod's file again: nothing in it is lost. Whatever else he loads is another line of play, and gets a file of its own.
class Line {
public:
    // As the game names them: slot -1 is the newest of its type, and types 0x10 (a retry point) and 0x40 have one slot only.
    void Saved(int type, int slot) { if (!GoesOn(type, slot)) after_.push_back(Name(type, slot)); }
    void Kept() { after_.clear(); }                       // the mod's own is the newest now: an older one lacks what it holds
    bool GoesOn(int type, int slot) const { for (const auto& a : after_) if (a == Name(type, slot)) return true; return false; }

private:
    static std::pair<int, int> Name(int type, int slot) { return {type, type == 0x10 || type == 0x40 ? 0 : slot}; }
    std::vector<std::pair<int, int>> after_;
};

} // namespace st2::transfer
