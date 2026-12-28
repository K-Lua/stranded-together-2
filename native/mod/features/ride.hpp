// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The local player beside a friend at the wheel. docs/re/ride.md.
#include "../common.hpp"
#include "ride_rules.hpp"

namespace st2::ride {

bool Setup();
bool Friends(const u8* v);                     // another player sits at its wheel. world_vehicles.cpp; any thread
void Step(const u8* seat);                     // every frame before the game's: the vehicle the game has this player in, or nullptr
u8* Carrier();                                 // the truck he rides without driving it, or nullptr
void Forget();                                 // the world goes away
void Company(bool is);                         // somebody sits beside this player, who drives
void Follow(const Controls& c);                // what the friend does with the truck he rides
Controls Own();                                // what this player does with the vehicle he drives
// The joint of its vehicle this player's seat hangs on: a cab swings on its wheels, and its seats with it. -1: not known.
i32 SeatJoint(u8* vehicle);
// Where a joint of an entity's model is. False: it has none like that.
bool JointPlace(const u8* entity, i32 joint, double* pos, float* axes);
std::string State();                           // JSON fields, for tests

} // namespace st2::ride
