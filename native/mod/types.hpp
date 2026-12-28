// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The kinds of shared objects. Numbers are part of the protocol; both ends always run the same build.
#include "../core/node.hpp"

namespace st2 {
enum ObjType : u8 {
    kPlayers = kTypePlayer,     // 1: node.cpp's list
    kPresence = 2,              // made(player, 0): where a player is and what they are doing
    kBody = 3,                  // made(player, 0): pose, fast
    kLook = 4,                  // made(player, 0): the character, and how his suit looks
    kGear = 6,                  // made(player, n): what the player wears and carries
    kSession = 5,               // 0: what world the host plays
    kPins = 7,                  // made(player, 0): the player's own markers on the map
    kCargo = 10,
    kMission = 20,
    kFact = 21,
    kQpid = 22,
    kHousehold = 23,
    kScene = 24,
    kCorpus = 25,
    kEnemy = 30,
    kCamp = 31,
    kBoss = 32,
    kStructure = 40,
    kVehicle = 41,
    kWeather = 42,
    kRoad = 43,
    kPickup = 44,
    kRider = 45,                // the vehicle's number: who sits beside its driver
};
constexpr unsigned kLookFields = 2;             // whoever registers fewer never has the host's table, and is sent it again and again
enum EventId : u16 {
    kEvSave = 100,              // bulk: a world to load
    kEvSaveAsk = 101,
    kEvCargo = 110,
    kEvMission = 120,
    kEvEnemy = 130,
    kEvStructure = 140,
    kEvVehicle = 141,
    kEvChat = 150,
    kEvShot = 160,
    kEvThrow = 161,
    kEvGlow = 162,
    kEvShells = 163,
};

// Where a player is. Phase numbers: see kPhaseNames.
#pragma pack(push, 1)
struct PresenceWire {
    u16 area = 0;
    u8 phase = 0;
    u8 flags = 0;               // kInSession, kNewGame
    double pos[3]{};
    u64 bits[2]{};
    u16 last_area = 0;          // where he was last seen out in the session's world: presence_rules.hpp. 0: nowhere yet
    double last_pos[3]{};
};
#pragma pack(pop)
constexpr u8 kInSession = 1, kNewGame = 2;    // he stands in the session's world; the host answers the questions of a new game
enum class Phase : u8 { boot, title, loading, world, cutscene, room, dead, count };
inline constexpr const char* kPhaseNames[] = {"boot", "title", "loading", "world", "cutscene", "room", "dead"};
} // namespace st2
