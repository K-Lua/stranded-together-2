// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// When the body of another player may be solid. It must never hold, push or throw the local player: what stands in him, moves fast or is
// in no shape for an upright capsule lets everybody through. Knows only distances and times.
#include <cmath>

#include "../common.hpp"

namespace st2::solid {

// Both capsules have a radius of 0.4 m (the game's own), so two players touch at 0.8 m.
inline constexpr double kInside = 0.6;       // closer than that they are in each other: the way is free at once
inline constexpr double kTouch = 0.95;       // the local player leans on the body, or the body on him
inline constexpr double kApart = 1.2;        // only from here on it becomes solid (again)
inline constexpr double kHigh = 2.2;         // so far above or below it does not matter
inline constexpr double kFast = 8;           // metres per second: a vehicle, a fall, a correction of the network
inline constexpr u64 kPatience = 1500;       // ms of touching, then the body gives way: nobody is locked in by one in a doorway
inline constexpr u64 kSettle = 500;          // ms everything has to be right before it becomes solid

struct Look {
    double side = 0, up = 0;                 // from the local player to the body, metres
    double speed = 0;                        // of the faster one
    bool fit = false;                        // both walk about on their own feet, upright
};
class Rule {
public:
    bool Step(u64 now, const Look& l) {
        const bool level = std::fabs(l.up) < kHigh;
        if (!l.fit || !(l.speed < kFast) || (level && !(l.side >= kInside))) { on_ = false; fit_since_ = touch_since_ = 0; return false; }
        if (!fit_since_) fit_since_ = now;
        if (!on_) {
            touch_since_ = 0;
            on_ = now - fit_since_ >= kSettle && (!level || l.side >= kApart);
            return on_;
        }
        if (!level || l.side >= kTouch) touch_since_ = 0;
        else if (!touch_since_) touch_since_ = now;
        else if (now - touch_since_ >= kPatience) on_ = false;
        return on_;
    }
private:
    bool on_ = false;
    u64 fit_since_ = 0, touch_since_ = 0;
};

// How long a body stays in the world after its capsule was put away. A vehicle remembers what each wheel touched last and asks that once more
// at the start of its next step, before it looks again. A capsule taken out of the world in between has no answer: the game crashed on
// that. So it is put far away first and deleted later, after a time and after a number of frames, since one long frame has no step in it.
inline constexpr u64 kPartMs = 1000;
inline constexpr unsigned kPartFrames = 30;
class Parting {
public:
    bool Over(u64 now) {
        if (!frames_) since_ = now;
        if (frames_ < kPartFrames) ++frames_;
        return frames_ >= kPartFrames && now - since_ >= kPartMs;
    }
private:
    u64 since_ = 0;
    unsigned frames_ = 0;
};

// How fast something is, measured over a tenth of a second.
class Speed {
public:
    double Step(u64 now, const double pos[3]) {
        if (!ms_) { ms_ = now; Keep(pos); }
        if (now - ms_ >= 100) {
            speed_ = std::sqrt((pos[0] - at_[0]) * (pos[0] - at_[0]) + (pos[1] - at_[1]) * (pos[1] - at_[1]) + (pos[2] - at_[2]) * (pos[2] - at_[2])) * 1000 / static_cast<double>(now - ms_);
            ms_ = now;
            Keep(pos);
        }
        return speed_;
    }
private:
    void Keep(const double pos[3]) { for (int i = 0; i < 3; ++i) at_[i] = pos[i]; }
    u64 ms_ = 0;
    double at_[3]{}, speed_ = 0;
};

} // namespace st2::solid
