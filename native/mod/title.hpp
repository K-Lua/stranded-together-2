// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
#include <string>
// The title menu. It is no place of its own: the newest save is loaded already and one state bit holds it behind the menu.
// A guest's has other entries: what he waits for, Options, Quit (docs/re/title.md).
namespace st2::title {
bool Setup();
void Frame();
void Start(const std::string& how);   // as soon as the menu is there
bool Ready();      // the menu is on the screen
bool Continue();   // what choosing "Continue" does
bool Leave();      // what choosing a save does before that save is asked for
bool NewGame();    // host: he answers the questions of a new game, or watches how it opens
bool Return();     // from a running world: what System > Return to Title Menu does; false: not possible in this game version
std::string Describe();   // JSON fields
}
