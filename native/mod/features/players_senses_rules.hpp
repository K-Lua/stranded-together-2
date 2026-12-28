// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What a friend's body does to the world, without a game: his steps, read from the pose that arrives anyway. docs/re/senses.md.
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "../common.hpp"

namespace st2::senses {

using Point = std::array<double, 3>;
inline Point operator-(const Point& a, const Point& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline double Length(const Point& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

// How the sole meets the ground. The game has a material of the shoe for each.
enum class Gait : u8 { silent, crouch, slow, walk, sprint, jump, land };
enum class What : u8 { down, up };
struct Step {
    What what = What::down;
    int side = 0;                       // 0 right, 1 left
    Gait gait = Gait::walk;
    float fall = 0;                     // land: metres a second downward
    bool operator==(const Step&) const = default;
};
struct Stance {
    Point body{};                       // where he stands
    std::array<Point, 2> ankle{};       // right, left
    float bent = 1;                     // hips above the lower ankle, by the length of his legs
};

// The game's own limits, in metres a second (0x140E8B940).
constexpr double kSlow = 2.0, kWalk = 3.4, kStill = 0.1;
inline Gait GaitOf(double speed, float bent) {
    if (speed <= kStill) return Gait::silent;
    if (bent < 0.72f && speed < kWalk) return Gait::crouch;
    return speed < kSlow ? Gait::slow : speed < kWalk ? Gait::walk : Gait::sprint;
}

// A foot that carries stands still while the body moves on, and a foot in the air is faster than the body. The limits lie apart, so that
// one that trembles between them does not step twice.
class Walk {
public:
    static constexpr double kSample = 0.030;      // s; shorter ones measure the noise of the pose
    void Reset() { *this = {}; }
    // Once a frame. What happened since the last call.
    std::vector<Step> See(double dt, const Stance& s) {
        std::vector<Step> out;
        since_ += dt;
        if (!known_ || since_ > 0.25 || Length(s.body - last_.body) > 3) {        // new here, a hole in the time, or put elsewhere
            *this = {};
            known_ = true;
            last_ = s;
            return out;
        }
        if (since_ < kSample) return out;
        const Point way = s.body - last_.body;
        const double flat = std::hypot(way[0], way[1]) / since_, rise = way[2] / since_, t = std::min(1.0, since_ / 0.2);
        speed_ += (flat - speed_) * t;
        fall_ = std::max(-rise, fall_ - 6 * since_);                              // the fastest of the last moments: it is over when the foot is there
        air_ = down_[0] || down_[1] ? 0 : air_ + since_;
        land_left_ = air_ > 0.2 ? 0.15 : land_left_ - since_;                     // the second foot lands with the first
        const double moving = std::max(flat, speed_);
        double along = 0;                                                         // how much of the body's way both feet make with him
        for (int i = 0; i < 2; ++i) {
            const auto k = static_cast<std::size_t>(i);
            const Point step = s.ankle[k] - last_.ankle[k];
            const double foot = Length(step) / since_;
            held_[k] += since_;
            along = std::max(along, flat > 0.1 ? Length(step - way) / since_ / flat : 1);
            if (down_[k] && foot > 0.5 + 0.75 * moving) {
                down_[k] = false;
                held_[k] = 0;
                out.push_back({What::up, i, rise > 1.5 ? Gait::jump : GaitOf(speed_, s.bent), 0});
            } else if (!down_[k] && foot < 0.3 + 0.35 * moving && held_[k] >= 0.06) {
                down_[k] = true;
                held_[k] = 0;
                const bool land = fall_ > kLand && land_left_ > 0;
                out.push_back({What::down, i, land ? Gait::land : GaitOf(speed_, s.bent), land ? static_cast<float>(fall_) : 0});
            }
        }
        slide_ = speed_ > 1.5 && along < 0.3 ? slide_ + since_ : 0;
        last_ = s;
        since_ = 0;
        return out;
    }
    // There was no ground under that foot: it only hung still. It may still come down.
    void Missed(int side) { down_[static_cast<std::size_t>(side)] = false; held_[static_cast<std::size_t>(side)] = 0; }
    // Both feet go where the body goes. It is for the caller to know that ground is under them, and nothing that carries him.
    bool Sliding() const { return slide_ > 0.2; }
    double speed() const { return speed_; }
private:
    static constexpr double kLand = 2.2;          // m/s: a stair is no landing
    bool known_ = false;
    double since_ = 0, speed_ = 0, fall_ = 0, air_ = 0, land_left_ = 0, slide_ = 0;
    Stance last_;
    std::array<bool, 2> down_{true, true};
    std::array<double, 2> held_{};
};

// How far a mouth is open that speaks for so many seconds, 0 to 1: syllables, some of them weak. What he says is not known, only that he speaks.
inline float MouthOpen(double seconds) {
    constexpr double kTurn = 6.283185307179586;
    const double syllable = std::abs(std::sin(kTurn / 2 * 4.3 * seconds));
    const double strength = 0.45 + 0.35 * std::sin(kTurn * 0.9 * seconds) + 0.3 * std::sin(kTurn * 1.7 * seconds + 1);
    return static_cast<float>(syllable * std::clamp(strength, 0.0, 1.0));
}

}  // namespace st2::senses
