// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// How every other player is and what he is doing, for whoever shows it: his name and the map.
#include <vector>

#include "../common.hpp"
#include "players_status_rules.hpp"

namespace st2::friends {
struct Friend {
    PlayerId id = kNobody;
    Sign sign = Sign::none;
    Life line;
    u16 area = 0;                               // where he was last seen out in the world; 0: nowhere
    double pos[3]{};
};
// Of this frame, only those in the session's world. Game thread. Empty while the feature is off.
const std::vector<Friend>& All();
const Friend* Find(PlayerId id);
std::string Said(Sign s);                       // in the game's language
}
