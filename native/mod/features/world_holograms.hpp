// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once

namespace st2::holograms {
// Does somebody who speaks as a hologram have his place there? Seen or not. Game thread.
bool PlaceOf(const double* pos);
// One speaks to this player, and the others near by see it.
bool Talking();
// The others' are shown here: not switched off, not missing in this game version, not stopped.
bool Runs();
} // namespace st2::holograms
