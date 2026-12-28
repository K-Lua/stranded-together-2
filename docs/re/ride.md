# Two players in one truck

DS2 build 23923251. PROVEN = seen live or certain from the data, [P] = read in code only, [G] = guess. Code: `native/mod/features/ride*.cpp`, `world_vehicles.cpp`.

## 1. The idea

The truck has two seats side by side, the driver's on the **right** (PROVEN: his root is at x +0.40, y 1.80, z 2.56 in the vehicle's frame, x to the right). The game never puts a player into the
left one. There are helpers and animations for NPC passengers in the data, but no action of the player uses them.

A friend's truck is a copy without a driver in this game. So the local player can take the game's **own** ride action on it: its prompt, its getting on and off, its camera, its rules for damage, boots
and saves. The mod changes only what would make him the driver:

| What | How |
|---|---|
| the prompt | `Player_CanRideVehicle` 0x140edd4b0 gets the game's own answer when a friend sits in a truck that has nobody beside him and goes slower than 1.5 m/s; else 0 as before |
| the seat | the mover's attachment to the driver's seat gets an offset of 0.8 m to the left, blended in while he climbs in from the left |
| the wheel | the player's controller `Update` 0x141f4e8b0 is not run for him: the truck gets what the friend's controller says |
| the hands | two-bone IK onto the thighs, at the end of his own animation: `pose::RestHands` |
| getting off | `PlayerRide_SideOff` 0x14100ff80 is told "left" for him, and "right" for a driver who has company |

`At(manager, 0x7ad8)`, the vehicle "driven by the local player", names the truck for a passenger as well. `Mine()` in world_vehicles.cpp takes him out, so he owns nothing and tells nothing.

## 2. The game's ride action

`DSPlayerRideVehicleActionPlugin` (vtable 0x14325e168): +0x28 input, +0x38 player data (+0xc68 ridden vehicle), +0x58 mover accessor, +0x18a SetDriver done, +0x18b engine started, +0x220 target
vehicle, +0x2a0 kind (1 truck, 2 bike, 3 coffin board), +0x2a8 its controller, +0x3b0 side he came from.

States (plugin at +0x190, player entity +0x98, mover accessor +0xb0, step +0x198, timer +0x180):

| State | vtable | enter, exit |
|---|---|---|
| RideOn | 0x14325b6f0 | 0x140f98d00, 0x140f999b0; steps in 0x140f9a390 |
| Drive | 0x14325bce8 | 0x140f8eb60, 0x140f8f400 |
| RideOff | 0x14325bdd0 | 0x140f976a0, 0x140f97b00 |

- RideOn step 0: `Vehicle_SetDriver`, then the side from `PlayerRide_SideOn` 0x140f9b4c0 (0 left, 1 right, 2 front or top, 3 coffin board only). It is asked once: the mod's place to see that he is a passenger.
  Step 1 attaches the mover to the seat's helper, step 2 starts the engine.
- The mover is [accessor +8]: +0x7f0 (byte) attached 1 or 2, +0x840 the 4x4 offset in the helper's frame with its translation at +0x870, +0x880 the helper's GUID (PROVEN).
- RideOff: `PlayerRide_SideOff(plugin)` once. An order at PlayerSystem +0x2264bc (byte) with the side at +0x2264c0 goes before the stick; a door that is blocked is not taken whatever is ordered [P].
  `RideOffVehicleForciblyWithAction(side, action)` 0x140d9b790 writes the same three fields.
- Engine: vehicle +0x4f4 bit 0 on, bit 1 off, bit 5 [P].

## 3. Who sits where

The host gives the seat. `kRider` (type 45), number = the vehicle's, one field: the player beside its driver. A guest who got on asks (`kBeside`) until the object names him; a refusal gets him off the
game's way. The host removes it when he says he got off, when the driver is gone for a second or the passenger for five.
A passenger gets off when nobody is at the wheel any more, when the seat is refused, and when the line is down.

LIVE, one game and two players without one (`tests/live/ride_alone.py`):

| What | Seen |
|---|---|
| a friend asks for the seat of a full truck, and the player at a full truck | refused, the ride goes on |
| the player gets off at 4.9 m/s | on his feet, no life lost, the truck goes on without him, engine 2 |
| the driver's line is cut without a word | the player is out about 16 s later (10 s until the line counts as down), stands, engine 0 |
| the passenger's line is cut | his seat is free after about 15 s, the driver drives on |
| the driver dies | the passenger's seat is free, the truck is there again after the way back, nobody at its wheel |
| the truck breaks (life 0) | engine 5, both out, he walks |

The others draw his body at the seat of **their** copy of the truck, and `VehicleOf(player)` answers for a passenger as well as for a driver. The seat hangs on a part of the truck that swings on its springs,
up to 0.2 m against the vehicle's origin. So the frame carries his place relative to that **joint** of the truck (24, found by the name of the helper the mover is attached to), and after the vehicle has moved in a
frame the body is put exactly there. Before that step it is 24 to 53 mm behind on the average at 10 m/s, up to 0.33 m over a bump (LIVE); at rest 0.1 mm.

## 4. The engine of a copy

`ride_engine.cpp` gives a copy that a friend drives a controller of ours. The controls travel in the pose (six bytes). Nobody is named as its driver: +0x4b0 stays -1, so prompts, signs and enemies
see no difference [P].

**Not through `Vehicle_SetDriver`.** It holds the vehicle's lock (CRITICAL_SECTION at +0x2a8) and calls virtual +0x148 (0x141f6b720), which reads +0x320 of the driver's **entity** without looking
whether there is one. With the rider -1 that is a fault at 0x141f6b8d0. Caught or not, the lock is then never given back: a worker waits for it for ever, the main thread for the worker, and the game
hangs (LIVE, two runs). A handle of a body that has just gone would do the same. So the mod writes the fields itself, under the same lock and with nothing of the game's called while it is held:

| Field | on | off |
|---|---|---|
| +0x4fc (i32) driven | 1 | 0 |
| +0x505 (u8) by whom | 2, not the player | |
| +0x5c0 controller | ours | 0 |
| +0x9e0 bit 1 | set | cleared |
| +0x4f0 bit 9 | cleared | |
| +0x4f4 engine | bit 0 | bit 1, not 0 and 5 |
| +0x4e8 bit 8 | | cleared |
| body (+0x340) +0x438 | | 0 |

**The seat beside is free: +0x4fc = 0.** While that field is not 0, the game shows the prompt but ignores the press (LIVE; where it asks was not found). So a truck whose other seat is free gets 0 there with
our controller still on it: the engine runs on and one press gets the player in. With somebody in the seat it is 1 again.

**How it can be checked:** +0x4e4 is the engine's state: 0 off, 2 running, 3 stopping, 5 broken, 6 drowned. In the game of the one who looks it was 2 while a friend drove and 0 a moment after he got off (LIVE).

It is not given to a vehicle that is asleep, driven, broken or drowned. It is taken off when the friend gets off, when the line drops, and before the local player gets on (`SetDriver` refuses a
vehicle that has a controller). A vehicle that is no longer there is only forgotten. The controllers are never freed.

**Headlights.** D-pad left, a short press, switches them. The lamps are at vehicle +0xcf0; `VehicleLamps_Update` 0x141f219e0 sets how bright they are (+0x58) in every frame: on while the engine is in state 2, there is
power (+0x9b4 = 0) and they are wanted. Wanted is +0xa8 bit 6 (the button, 0x140ea29c7), **or that nobody is named as driver** (+0x4b0 = -1; the bit is then cleared). So a friend's copy always had them on. Bit 1 only
says that they are on. The driver's switch travels in his controls (`dark`). **Switched off in 0.5.0, never seen working** (`kShareLamps`, vehicle_rules.hpp): the mod's detour would give the copy +0xac = 0 and +0xa0 = 0 for the length of the call, the lamps' own way to say "this bright, whatever else". The
tail lights are another function (0x141f21cb0) and stay. A passenger is named as driver in his own game: there the detour writes the bit anew in every frame, so his button would do nothing.
The game has sounds named Horn (`DSVehicleSoundResource`), but no button of the player blew one: all of the pad were tried on the truck, alone and with a shoulder button (LIVE). The view button is the shout.

Slots of a controller: dtor, `Update(this, dt)`, clear, `bool Reversing`, `float Brakes`, told.

## 5. A save while two sit in the truck

Who sits in a vehicle is saved with the **player**, not with the vehicle. `Player_WriteSave` 0x140d86990 (system, record) writes his place (+0x28, WorldTransform) and -1 at +0x620, then sends the message
0x33b0347f; the ride plugin answers it (0x141009070) with the number of its vehicle in +0x620 and with the cargo it moved for the ride (+0x628 to +0x660) [P].
`Player_LoadSave` 0x140d872a0 sends 0x55eeee76 when +0x620 is set. The plugin then waits up to 10 s for that vehicle (0x141008970) and orders the ride: player data (+0x38 of the plugin) +0x3970 = 3 and
+0x39e0 = the vehicle; its `start` 0x1410047d0 takes such an order without any press [P]. So a passenger's save put him at the **wheel** after the load (LIVE).

The mod writes -1 for a passenger and a place beside the left door (`OnFoot`, ride_rules.hpp): the host, saved as passenger, stood on the ground there after the load (LIVE). A guest never takes the seat of the
host's save: with the host saved at the wheel, he was back at it and the guest stood (LIVE). The vehicle's own record has two bits of +0x505 (in its +0x4c);
they are 0 for a passenger's truck and for a friend's vehicle (`Unmanned`), else a loaded vehicle would think it is driven.
