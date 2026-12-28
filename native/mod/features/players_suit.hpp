// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
#include "../types.hpp"

namespace st2::players {

// The suit of the body the local player sees as himself. Again and again, game thread; does nothing to a body without a porter suit.
void OwnSuit(u8* body);
// The one in the menus wears what that Sam has on: in the page for the looks it is what the cursor is on.
void MenuSuit(u8* body, u8* sam);
// What on the own head the player chose himself (bodies::kHat, kFace), for the world he stands in. The rest of a guest came with the host's save.
u8 ChosenHead();

} // namespace st2::players
