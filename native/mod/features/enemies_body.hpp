// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// An enemy's body as the game draws it: its joints, read where it is thought for and written where it is a copy, and where its weapons
// hang. docs/re/enemies.md, "Pose".
#include <atomic>
#include <chrono>
#include <memory>

#include "enemies_pose.hpp"

namespace st2::npc {

// The joints of one enemy, between the game's thread and the one that animates it. Game thread, but for what the hook does.
// The game's thread never waits here: an animating thread that lost its processor while it held a lock would hold up the frame for as long
// as it gets none, once for every enemy of a camp. What is taken just then is done in the next frame.
class Puppet {
public:
    static std::shared_ptr<Puppet> Of(u8* entity);   // nullptr: it has no model, or not now. The last one to let go of it frees the enemy
    Puppet(const Puppet&) = delete;
    bool Watch();                                    // keep the joints of its next animation. False: not now
    bool Seen(std::vector<BodyPose>& out, double& ms, bool parts);   // once each: what was kept, and when. parts: a large one may be taken in parts
    void Show(std::vector<BodyPose> parts);          // stands like this instead, from its next animation on
    void Free();                                     // moves by itself again
    static void Clock(double session_ms);            // every frame, also takes out those that were let go
    static i64 Spent();                              // nanoseconds since the last call, on the threads that animate
    static void Setup();
private:
    Puppet(u8* entity, u8* model) : entity_(entity), model_(model) {}
    static void Animated(u8* model);
    void Work(u8* pose, u16 joints);
    u8* const entity_;
    u8* const model_;
    std::atomic<bool> gone_{false}, shows_{false};
    SRWLOCK lock_ = SRWLOCK_INIT;                    // all below
    std::vector<Joint> seen_;
    double seen_ms_ = 0;
    bool want_ = false, human_ = false;
    std::vector<Joint> rest_;
    std::vector<BodyPose> show_;
    float weight_ = 0;                               // how much of it is seen: it goes over into it and back smoothly
    u64 last_ms_ = 0;
};

// Adds the time it lives to a sum.
struct Stopwatch {
    std::atomic<i64>& sum;
    const std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    ~Stopwatch() { sum += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - from).count(); }
};

// Which weapon hangs where on it: in the hand, on the back. The game moves it with animations a copy does not play.
struct Arm {
    u16 weapon = 0;
    Guid link;                                       // the helper or joint it hangs on
    float local[16]{};
    friend bool operator==(const Arm&, const Arm&) = default;
};
std::vector<Arm> ArmsOf(u8* entity);
std::vector<float> LimbsAt(u8* entity);                   // for tests: hands and feet of a human, seen from where he stands
int HangArms(u8* entity, const std::vector<Arm>& arms);   // how many had to be hung elsewhere

} // namespace st2::npc
