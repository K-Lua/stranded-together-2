// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
#include "../common.hpp"

namespace st2 {

// With the vehicle's own lock held. It is given back after a fault in f too: the game's workers wait for it, the main thread waits for them, and one
// lock kept is a game that stands still for ever.
template <class F> void LockedVehicle(u8* v, const F& f) {
    const HoldSection hold(v + 0x2A8);
    f();
}

} // namespace st2
