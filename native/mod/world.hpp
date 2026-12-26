#pragma once
// What the game is doing now, and the few engine calls every feature needs.
#include "bind.hpp"
#include "feature.hpp"

namespace st2::game {

extern bind::Var<u8*> GameModule;
extern bind::Var<u8*> GameState;       // DSGameState*
extern bind::Var<u8*> RenderConfig;
void Observe();                         // once a frame: fills g_world
bool LoadBusy();                        // a load is running or about to
int StateId();                          // GameModule's state: 1 Loading, 3 SyncingObjects, 4 PreGame, 5 InGame; 0 none
bool SaveEntryOpen();                   // a save or load is being worked on
extern const char* const kBitNames[128];

} // namespace st2::game
