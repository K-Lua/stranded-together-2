// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The characters a player can be. One list for the mod, which knows how to load them (features/players_bodies.cpp), and the launcher,
// which offers them. `key` is what st2.ini and the other players get: never change one that was released.
namespace st2 {

struct Character {
    const char* key;
    const char* name;            // in the launcher
    const char* note;            // one short line under it, may be empty
    bool no_sam_voice = false;   // nothing of what Sam says, breathes or groans is heard from whoever plays this one
};
inline constexpr char kHostCharacter[] = "sam", kRecommendedCharacter[] = "tomorrow";
inline constexpr Character kCharacters[] = {
    {"sam", "Sam", "Sam Porter Bridges, as you know him"},
    {"tomorrow", "Tomorrow", "In her porter suit", true},
    {"fragile", "Fragile", ""},
    {"sam_casual", "Sam, casual", "In his everyday clothes"},
    {"porter", "Porter", ""},
    {"sam_home", "Sam, at home", "In his work clothes"},
    {"sam_jacket", "Sam, jacket", "In a Drawbridge jacket"},
    {"sam_coat", "Sam, long coat", ""},
    {"sam_bridges", "Sam, Bridges", "In the uniform of Bridges"},
    {"tomorrow_dress", "Tomorrow, dress", "", true},
    {"tomorrow_jacket", "Tomorrow, jacket", "", true},
    {"fragile_suit", "Fragile, suit", ""},
    {"fragile_coat", "Fragile, coat", "With her beret"},
    {"fragile_jacket", "Fragile, jacket", ""},
    {"rainy", "Rainy", ""},
    {"rainy_raincoat", "Rainy, raincoat", ""},
    {"rainy_jacket", "Rainy, jacket", ""},
    {"tarman", "Tarman", ""},
    {"tarman_jacket", "Tarman, jacket", ""},
    {"die_hardman", "Die-Hardman", ""},
    {"die_hardman_jacket", "Die-Hardman, jacket", ""},
    {"deadman", "Deadman", ""},
    {"deadman_coat", "Deadman, lab coat", ""},
    {"heartman", "Heartman", ""},
    {"heartman_jacket", "Heartman, jacket", ""},
    {"doctor", "The Doctor", ""},
    {"lockne", "Lockne", ""},
    {"charlie", "Charlie", ""},
    {"president", "The President", ""},
    {"neil", "Neil", ""},
    {"neil_suit", "Neil, suit", ""},
    {"lucy", "Lucy", ""},
    {"amelie", "Amelie", ""},
    {"higgs", "Higgs", ""},
    {"higgs_armor", "Higgs, armor", ""},
    {"adventurer", "The Adventurer", ""},
    {"pizza_chef", "The Pizza Chef", ""},
    {"official", "Government official", "In a dark suit"},
    {"bridges_guard", "Bridges guard", "With helmet and visor"},
    {"bandit", "Bandit", ""},
    {"skeleton", "Skeleton soldier", ""},
    {"ghost_mech", "Ghost mech", ""},
    {"ghost_mech_robe", "Ghost mech, robe", ""},
};

} // namespace st2
