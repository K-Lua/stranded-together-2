#pragma once
// The row of a boss area (kBoss), which the craters read as well.
#include "../common.hpp"

namespace st2 {

#pragma pack(push, 1)
struct BossWire { Guid area; float pos[3]{}; u16 map = 0; u8 active = 0; u32 serial = 0; };
#pragma pack(pop)

} // namespace st2
