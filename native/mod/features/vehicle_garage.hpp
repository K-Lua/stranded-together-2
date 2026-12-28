// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Between the vehicles in the world (world_vehicles.cpp) and those in the garages (vehicle_garage.cpp). Game thread.
#include "vehicle_garage_rules.hpp"

namespace st2::garage {

// One garage for everybody. Off: every game has its own garages, as in 0.4.0, and nothing below does anything. A guest's side was never seen with two real
// games, and a vehicle that is lost or doubled is worse. Not a line of the config: a guest with it on and a host without would lose what is in his garages.
inline constexpr bool kShared = false;

// Asked by the vehicles. Empty in a build without the garages.
struct Asks {
    bool (*holds)(const u8* v) = nullptr;       // an open garage has it, or its player is not granted it yet: it is nobody's to move or to tell of
    bool (*keeps)(u64 key) = nullptr;           // this player's garage took it: that it is gone from the world is told by the garage
    bool (*rests)(const u8* v) = nullptr;       // it stands where the elevator put it, which the host hears in a moment: its row is behind
};
inline Asks g_asks;
inline bool Holds(const u8* v) { return g_asks.holds && g_asks.holds(v); }
inline bool Rests(const u8* v) { return Holds(v) || (g_asks.rests && g_asks.rests(v)); }
inline bool Keeps(u64 key) { return g_asks.keeps && g_asks.keeps(key); }

// Answered by the vehicles.
struct Which { u64 key = 0; u32 token = 0; };   // its row, or while the host has none yet, the number under which it was told
Which RowOf(u8* v);
bool Here(const u8* v);
Bytes Describe(u8* v, u32& token);              // guest: what tells the host of a new vehicle; empty: the game does not list it yet
void Build(PlayerId by, const Bytes& told);     // host: makes that vehicle. Again only when it did not come
bool Made(u32 token);
Answer PutAway(u64 key, u32 token, PlayerId by);   // host: out of the world, unless it is gone already or somebody drives it
bool Touched(u8* v);                            // guest: his garage moved it or repaired it, and the host has to hear of that. false: it has no row yet
void Drop(u8* v);                               // somebody else has it: this copy goes

} // namespace st2::garage
