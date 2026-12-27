// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The enemies of the table as they stand here, for what they do besides moving (shots, throws). Game thread, features with an order above 30.
// A vehicle counts as one too: it shoots and throws for who thinks for its crew.
#include "../types.hpp"

namespace st2::enemies {

constexpr double kLate = 250;      // ms a copy is shown behind its owner
u64 Mine(u64 cid);                 // the table's name of one that this game thinks for, 0: it does not
u64 Lately(u64 cid);               // its name if it changed hands a moment ago, 0 otherwise
bool Theirs(const u8* e);          // somebody else's game thinks for this entity; any thread
std::string Why(u64 cid);          // for tests: what is known of it here
u8* Whoever(u64 id);               // the entity of one whoever thinks for it, nullptr: not here
bool Of(u64 id, PlayerId player);  // that player's game thinks for it, or did until a moment ago
u8* Copy(u64 id);                  // the entity of one that somebody else's game thinks for, nullptr: not here

} // namespace st2::enemies
