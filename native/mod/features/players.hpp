// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The bodies of the other players as they stand in this world now, for what hangs on them (names, gear).
#include "../types.hpp"

namespace st2::players {

inline constexpr PlayerId kEcho = 0xFE;   // no player gets this number. The test body ("players echo <model>"): the own Sam of a second ago

struct Drawn {
    PlayerId id = 0;
    u32 serial = 0;           // another one when the body was made anew: whatever hung on the old one is gone
    u8* entity = nullptr;     // valid until the next Players::Before
    double pos[3]{};          // smoothed, on the ground
    double head[3]{};         // the head joint
    std::string model;
    double late = 0;          // ms behind the sender
};
// Game thread, features with an order above 10. Only bodies that are in the world.
const std::vector<Drawn>& Bodies();
// Metres above the head joint, where the hat or the load of that player ends (0: nothing reaches above the head). After feature gear.
float Top(PlayerId id);
// What the own Sam wears by its number, 0: not told to the others; and what hangs on a player's body here under that number, nullptr: nothing.
// Entities may be used until the end of this frame.
unsigned PieceOf(const Guid& own);
u8* Worn(PlayerId id, unsigned piece);
// For the body the local player sees as himself: what his Sam wears of this kind would stick out of a character with these `covers`
// (bodies::kHat, kFace), and that character's hood as his is now. chosen: of these uses the host's are to be seen as well.
bool Covered(const Guid& resource, u8 covers, u8 chosen = 0);
void LikeSam(u8* body);
// The same for the second Sam, the one in the game's menus, and nothing of him to be seen while `hide`. False: it cannot be done.
void LikeMenuSam(u8* body, u8* sam);
bool HideSam(u8* sam, u8 covers, bool hide, u8 chosen = 0);

} // namespace st2::players
