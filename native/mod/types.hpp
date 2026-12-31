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
    kMade = 70,                 // the enemy's id: one a game made in the middle of play, and from what
    kLost = 75,                 // an order's number: what an order for lost cargo was made of
    kTrain = 60,                // made(player, 0): where the monorail's trains are, of who counts for his area
    kStock = 61,                // a facility's number: the materials in store there
    kShip = 62,                 // 0: where the ship may sail to
    kDirt = 83,                 // made(player, 0): how much of him is wet, muddy, bloody and so on
    kVitals = 87,               // made(player, 0): his health and stamina, and whether he lies unconscious
    kLights = 90,               // made(player, 0): the lights that player has on
    kPlaced = 91,               // made(player, its number): a grenade of his that lies and waits for a signal
    kProp = 92,                 // made(player, n): something of his in the air that does not go off
    kSigns = 93,                // made from its kind and place: a sign a player put up; 0: their sum
    kBroken = 94,               // 0 to 127: broken things of the level, some in each row; 128: their sum; 129: the animals in the shelter
    kLooks = 95,                // a structure's number: hologram, music and the like
    kTar = 97,                  // made(player, n): a pool of tar around that player, out of which hunters come
    kRules = 99,                // 0: how hard the host's game is
    kGarage = 96,               // a vehicle in a garage; 0: the whole list is there, and of which world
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
    kEvVoice = 170, kEvMoves = 171,
    kEvStock = 185,
    kEvShip = 186,
    kEvLike = 215,
    kEvEffect = 210,            // blood, sparks and the like on a player's body
    kEvScan = 220,              // f64[3]: a scan with the Odradek starts there
    kEvShelter = 225, kEvBroken = 226, kEvLooks = 227, kEvSigns = 228,
    kEvGarage = 229,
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
