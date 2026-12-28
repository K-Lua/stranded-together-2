// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A friend's vehicle runs here too: engine, exhaust, wheels that turn. docs/re/ride.md. Game thread, but for the hook.
#include <functional>
#include <unordered_map>

#include "../common.hpp"
#include "ride_rules.hpp"

namespace st2::ride {

// Into the block of a controller that the vehicle reads.
inline void Write(u8* c, const Controls& f) {
    At<float>(c, 0x08) = f.accel;
    At<float>(c, 0x0C) = f.lean;
    At<float>(c, 0x10) = f.steer;
    At<float>(c, 0x14) = f.scale;
    At<u64>(c, 0x18) = 0;
    At<u16>(c, 0x24) = f.flags;
    At<float>(c, 0x38) = f.throttle;
}

bool SetupEngines();
// Every frame, for a loaded copy with another player at the wheel. open: the seat beside him is free. The game lets nobody get on a vehicle that
// counts as driven, so it then does not; the engine runs on.
void Engine(u8* v, const Controls& c, bool open);
void EnginesDone(const std::unordered_map<u8*, u64>& here);   // after them: whose turn did not come has nobody at the wheel any more. here: the vehicles there are
int Engines();
// A save remembers who sat at the wheel (+0x505), and puts him there again. While it is written: nobody in the friends' vehicles, nor in carrier,
// where this player only sits beside. Any thread.
void Unmanned(u8* carrier, const std::function<void()>& write);

} // namespace st2::ride
