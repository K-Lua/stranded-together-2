#pragma once
// The kinds of shared objects. Numbers are part of the protocol; both ends always run the same build.
#include "../core/node.hpp"

namespace st2 {
enum ObjType : u8 {
    kPlayers = kTypePlayer,     // 1: node.cpp's list
    kPresence = 2,              // made(player, 0): where a player is and what they are doing
    kBody = 3,                  // made(player, 0): pose, fast
    kLook = 4,                  // made(player, 0): model, gear, load on the back
    kGear = 6,                  // made(player, n): what the player wears and carries
    kSession = 5,               // 0: what world the host plays
    kCargo = 10,
    kMission = 20,
    kFact = 21,
    kQpid = 22,
    kHousehold = 23,
    kScene = 24,
    kEnemy = 30,
    kCamp = 31,
    kBoss = 32,
    kStructure = 40,
    kVehicle = 41,
    kWeather = 42,
    kRoad = 43,
    kPickup = 44,
};
enum EventId : u16 {
    kEvSave = 100,              // bulk: a world to load
    kEvSaveAsk = 101,
    kEvCargo = 110,
    kEvMission = 120,
    kEvEnemy = 130,
    kEvStructure = 140,
    kEvVehicle = 141,
    kEvChat = 150,
};

// Where a player is. Phase numbers: see kPhaseNames.
#pragma pack(push, 1)
struct PresenceWire {
    u16 area = 0;
    u8 phase = 0;
    u8 flags = 0;
    double pos[3]{};
    u64 bits[2]{};
};
#pragma pack(pop)
enum class Phase : u8 { boot, title, loading, world, cutscene, room, dead, count };
inline constexpr const char* kPhaseNames[] = {"boot", "title", "loading", "world", "cutscene", "room", "dead"};
} // namespace st2
