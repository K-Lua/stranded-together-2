// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A feature keeps one kind of shared thing equal in all games. It never sees packets, peers or joins: it reads and writes objects of
// the replica, and is told which ones changed. A static object of a class derived from Feature is all it takes to exist.
#include "session.hpp"

namespace st2 {

struct World {
    bool in = false;          // a world is loaded and a player stands in it: features may act
    bool changed = false;     // `in` turned true or false with this frame, or another area/save came
    u16 area = 0;
    u32 serial = 0;           // one more with every world (load, area change)
    u8* player = nullptr;     // Player*
    u8* entity = nullptr;     // the local Sam's Entity*
    double pos[3]{};
    u64 bits[2]{};            // the game's own state bits
    Phase phase = Phase::boot;
    bool bit(unsigned n) const { return bits[n >> 6] >> (n & 63) & 1; }
};
extern World g_world;         // game thread

enum class FeatureState { ok, off, waiting, degraded, failed };

class Feature {
public:
    Feature(const char* name, int order);
    virtual ~Feature() = default;
    virtual void Setup() {}                       // once, when all its bindings were found: hooks
    virtual void Types() {}                       // before every session: session::Define(...)
    virtual void SessionStart() {}                // a new session is up (also after a reconnect with another player number)
    virtual void Before(float dt) { (void)dt; }   // before the game's update: apply what others did
    virtual void After(float dt) { (void)dt; }    // after it: publish what happened here
    virtual void Stopped() {}                     // it faulted too often and is not called again: what its hooks go by must leave the game its own way
    virtual std::string Command(const std::vector<std::string>& args) { (void)args; return Fail("unknown command"); }  // JSON
    static bool Acting();                         // a session is up, and the world loaded here is the session's
    static std::string Fail(const std::string& why);
    static std::string Ok(const std::string& fields = "");  // fields: "\"a\":1"

    const char* name;
    int order;                                    // lower runs first
    std::atomic<FeatureState> state{FeatureState::waiting};
    std::string note;                             // guarded by the status lock: use Note()
    void Note(const std::string& text);
    std::map<std::string, i64> counters;          // game thread only; copied for the status
    unsigned faults = 0;                          // since the session began, or without a break of 10 minutes
    u64 fault_ms = 0;
};
std::vector<Feature*>& Features();                // by order
Feature* FindFeature(const std::string& name);

} // namespace st2
