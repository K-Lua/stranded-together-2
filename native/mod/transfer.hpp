#pragma once
// The host's world to every guest: the game's own "memory" save slot, sent as one bulk message. No file on either side, and a guest's
// own saves are never written. After things that matter happened the host's world is also kept in a file of the mod's own (session_save.hpp).
#include "common.hpp"

namespace st2::transfer {
bool Setup();                      // hooks; false: something is missing and there can be no session
void Frame();                      // once a frame, before the features
bool InSession();                  // this game stands in the session's world: the host always, a guest once the host's world is loaded, and after a lost line only when he has the whole table again
bool Snapshot();                   // host, for tools: make one now
bool Load(std::string& why);       // load the newest blob held here (guest; or the host's own, to test it)
bool StartKept(int n);             // host, in the title: play on from the mod's own save n; false: not now, ask again
u64 World();                       // a number for the world played here: a new one with every load of the host. A guest has his host's, 0 while none is loaded
void HostPlays(u64 world);         // guest: the host's number; a different one than was loaded here: the world is fetched anew
void AskAgain();                   // guest: fetch the host's world once more
bool QueueLoad(u8 type, u8 slot, u8 reason);   // what the load menu does
std::string Describe();            // JSON fields
} // namespace st2::transfer
