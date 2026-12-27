// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The row of a boss area (kBoss), which the craters read as well.
#include "../common.hpp"

namespace st2 {

#pragma pack(push, 1)
struct BossWire { Guid area; float pos[3]{}; u16 map = 0; u8 active = 0; u32 serial = 0; };
#pragma pack(pop)

} // namespace st2
