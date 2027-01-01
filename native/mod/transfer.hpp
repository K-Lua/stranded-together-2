// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The host's world to every guest: the game's own "memory" save slot, sent as one bulk message. No file on either side, and a guest's
// own saves are never written. After things that matter happened the host's world is also kept in a file of the mod's own (session_save.hpp).
#include "common.hpp"
#include "title_rules.hpp"

namespace st2::transfer {
bool Setup();                      // hooks; false: something is missing and there can be no session
void Frame();                      // once a frame, before the features
bool InSession();                  // this game stands in the session's world: the host always, a guest once the host's world is loaded, and after a lost line only when he has the whole table again
bool Snapshot();                   // host, for tools: make one now
bool Load(std::string& why);       // load the newest blob held here (guest; or the host's own, to test it)
bool Keep(const std::string& path, std::string& why);      // host, for tests: the newest snapshot into a file, a spot
bool From(const std::string& path, std::string& why);      // and back to one, from the world or the title. Nothing played from there goes into a file
bool KeepLoaded(std::string& file);            // the save that is being loaded, into a file of its own, as it is: a spot. Once for each save. False: there is no copy
void Spoil(int copies);            // for tests: so many copies of the world are damaged (guest) or cannot be made (host)
bool StartKept(const std::string& ref);        // host, in the title: play on from the mod's own save "<n>", or "old<n>" of 0.1.0; false: not now, ask again
bool Searching();                  // host, in the title: that is not known yet
bool SessionAhead();               // host, in the title: a session of his is ahead of the game's newest save
bool HasGameSave();                // there is one of those at all
bool PlaySession();                // plays on from that session; false: not now
u64 Player();                      // whose files these are: a mark of the Steam account, 0 while Steam has not said it
u64 World();                       // a number for the world played here: a new one with every load of the host. A guest has his host's, 0 while none is loaded
u64 HostCampaign();                // host: the same number for the world played here
u64 Campaign();                    // guest: a number for the campaign of the world loaded here, the same after every load and another one with each New Game. 0: none loaded
void HostPlays(u64 world);         // guest: the host's number; a different one than was loaded here: the world is fetched anew
void AskAgain();                   // guest: fetch the host's world once more
Phase HostPhase();                 // guest: what the host does
bool HostBegins();                 // guest: a new game, he answers its first questions
title::Coming Arrival();           // guest: how far the host's world is
bool Left();                       // guest: he went back to the menu himself, and is not fetched into the world again
void Rejoin();                     // until he chooses so
bool QueueLoad(u8 type, u8 slot, u8 reason);   // what the load menu does
std::string Describe();            // JSON fields
} // namespace st2::transfer
