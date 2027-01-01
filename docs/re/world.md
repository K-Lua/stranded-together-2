# The shared world (structures, roads, vehicles, weather, disasters)

DS2.exe build 23923251, image base 0x140000000. Read in the code, then used by the mod and tested with a host and one guest, a few points with
two guests. Marks: **live** = seen in running games, **P** = read in the code, **L** = likely, **G** = guess. Unmarked statements are P. What was seen live is in section 12. Bindings: `tools/re/bindings/world.json`.
Cargo, lockers and storages are in `cargo.md`; facts are in `missions.md`.

## 1. Short answer

| State | Owner | Identity on every machine | Observe | Apply |
|---|---|---|---|---|
| Structure exists | host | u32 instance id + category + position (0.5 m) | `RequestCreate` 0x141263280, `RequestRemove` vt+0x20 | build a descriptor, `RequestCreate`; `RequestRemove` |
| Structure level, materials, durability | host | the same | read object fields at 2 Hz | materials + flag +0x3cb; `SetDurability` |
| Mines, auto-pavers, rebuilders | host | the structure's instance id | the same census | the same |
| Road section, rail | host: finished, condition | area + road hash; rebuilder's id | read all every 2 s | write the section; `Monorail_AddCondition` |
| Stage vehicle | host spawns, driver simulates | locator GUID (entity +0x720) | info list | teleport / controller |
| Other vehicle | the same | host's net id | info list | `Vehicle_QueueSpawn` |
| Weather | host | layer, region index | clock + region table | write table, freeze the roll |
| Time of day | host | none needed | hour and day | write hour, or `Time_Set` |
| Earthquake | host | resource GUID | detour `Earthquake_Start` | `Earthquake_Start` |
| Flood, fire, sandstorm | host | fact GUIDs + weather | fact sync | fact sync |
| Materials in store (off, [stocks] on=1) | host | construction id, the same everywhere | detours on add and take | write the six amounts (section 9.1) |
| Monorail trains (off, [trains] on=1) | lowest player number in the area | line and direction | detour `Train_Move` | pace, or `Train_Place` out of sight (section 4) |
| The ship (off, [ship] on=1) | host (a fact) | its anchor | compare fact and place | `Ship_Move`, `Ship_Sail` for who is aboard (section 15) |
| Crystals and other pickups | each player has his own | u32 item id, the same everywhere | - | - (section 9) |

Nothing in these tables has a "second player" slot. Every table is keyed by object, so 8 players cost nothing extra as long as our
own protocol never says "the other player". The only per-player thing is the vehicle seat.

## 2. Globals

All null until the world exists. Main ones: constructions 0x14623ead8, vehicles 0x14623fa20, weather 0x14623fa10, roads 0x14623f9f8,
monorail 0x14623f9c8, gimmicks 0x14623f9b0, environment 0x14623fa08, collectibles 0x14623f960, raw materials 0x14623e528 (not
studied), disasters 0x14623ead0, entity manager 0x14623deb0, GameModule 0x14623e338, state flags 0x14623e4c0.

The global save 0x140714be0 / load 0x140715f60 call each manager's writer/loader. They list what the game itself calls persistent,
and so what a joining player needs. If joiners load the host's save (see `save-flow.md`), all of it starts equal.

## 3. Structures

### 3.1 Objects

`DSConstructionManager` (0x14623ead8, vtable 0x143286cc8):

| Offset | Meaning |
|---|---|
| +0x48 / +0x58 | `DSConstructionObject*[slot]` / `DSConstructionInfo*[slot]` |
| +0x60 | SRWLOCK for objects and queues |
| +0xb0 | next player instance number; id = n + 11000 (InterlockedAdd) |
| +0xb8 / +0xc0 | count / pointer, all objects: **walk this** |
| +0xf0 | map instance id -> object |
| +0x100 + category*0x10 | list per category |
| +0x370 / +0x378 | pending creates |
| +0x380 / +0x388 | pending creates of other online users (validated); 0x141264fd0 takes one a frame, and only for loaded cells, so it need not run empty: do not wait for it |
| +0x390 | pending removals; the same `Construction_Update` takes the object off all lists, so afterwards its number finds nothing |
| +0x740 / +0x748 | entities waiting for their spawn, nearest first, up to 50 a frame (0x141268e40). A create has left +0x370 long before its object exists |
| +0x751 | the local player's build is pending |

`DSConstructionObject` (0x420 bytes, vtable 0x14328a598, 93 slots):

| Offset | Meaning |
|---|---|
| +0x28 / +0x29 | u8 category / subcategory |
| +0x30 | u8 netType: 0 stage, 1 own, 2 other online user |
| +0x34 | state: 0 removing, 1 inactive, 2 unrealized, 3 realized |
| +0x38 | weak entity part (entity = p - 0x20), null when far away |
| +0x68 | ContentID: **per machine, never send** |
| +0x70 | u32 instance id |
| +0xb0, +0xf0, +0x130 | WorldTransforms of 0x40 bytes: what streaming and the HUD measure the distance from, where it stands, the same for the save (live; the one at +0x80 is 0 for facilities of the level). Virtual +0x90 copies +0xf0 to +0xb0 and renews the marker |
| +0x258 | its marker, may be null: 0x141199d20 sets its area, 0x141199aa0 its place (WorldTransform) |
| +0x1e4, +0x1f0 | online user handle, server id |
| +0x1f8 | `DSConstructionOnlineMaterial*`: what others paid |
| +0x218 | float durability |
| +0x280 | int[6] own materials |
| +0x380 | SRWLOCK for materials and durability |
| +0x3b7, +0x3bc, +0x3cc | building, usable, removing. Building is copied from the request (+0x94) at 0x14127b566 and cleared at 0x141288431. That alone never ends: vt+0x238 (object, i32 level, u8, u8) starts the building, vt+0x240 ends it. LIVE, a shelter of net type 1 and one of 2, 13 s |
| ladder +0x4f8, +0x4fc | let go (always 1 for net type 2), landed. From the request +0x32b, +0x32a. A player's own, watched in a running game: both 0, +0x4fb 0, never +0x3b7; it turned for 1.0 s, then +0x4fc became 1 |
| +0x3cb | "materials changed": the update works out the level again |
| +0x3f5 | u8 level |

`DSConstructionInfo` is the saved record: +8 ContentID, +0x10 transform, +0x80 area, +0x160 id, +0x164 category, +0x168 type, +0x16c
netType, +0x1e0 level, +0x1e8 server id. Objects of **all** areas are in the list at once (live: 2079 of area 200,
265 of area 100, 1 of 800; the area is u16 at object +0x32), whether an entity exists or not, so apply to the object.

Type = (0x100 stage, 0x200 own, 0x400 net) + category. Categories: 0 delivery base, 1 prepper shelter, 2 safety house, 3 postbox,
4 watch tower, 5 catapult, 6 generator, 7 rain shelter, 8 enemy post, 9 zipline, 10 ladder, 11 rope, 12 bridge, 13 road rebuilder
(auto-paver), 14 catapult shell, 15 chiral bridge, 16 jump stand, 17 mining site, 18 mining station, 19 jammer, 20 transponder,
21 electric wall, 22 shield, 23 fixed gun, 24 turret terminal, 25 monorail rebuilder, 26 hot spring, 27 mining shelf, 28 search
light, 29 weapon factory, 30 mech factory, 31 factory terminal, 32 water gun, 33 chiral shock cannon, 34 compact light. Subcategory
0-2 bridge 30/45/80 m, 3-4 ladder.

All classes share the base virtuals, so one code path serves everything from ladder to auto-paver. Signs are a system of their own
(section 19). The online handler 0x143214070 (`DSNetPlayerTracePointOnlineHandler`) is about the traces of other people, not about cairns: there is no cairn in the program.

### 3.2 Create

Every new structure passes `RequestCreate(mgr, desc*)` 0x141263280. It takes the lock and may be called from any thread. The queue
is consumed on the game thread by 0x141266400, which streams the asset and then creates the object.

Recipe (the game's own short example is 0x1413132b0; 0x1412df280 is something else). `InitDescriptor` sets area, level 1 and full
durability itself, the new id is at desc +0x6c:
1. `CreateDescriptor(mgr, category)` 0x14125b570.
2. `InitDescriptor(desc, WorldTransform*, netType, id)` 0x1412d8f50.
3. Fields: +0x70 level, +0x72 area, +0x84 durability, +0x94 = 0x101, +0xcc int[6] materials, +0xe8 user handle. Per class: bridge
   +0x328 subtype, +0x32c angle; chiral bridge +0x328 angle, +0x32c type; jump stand +0x328 angle; ladder +0x33c type; rope +0x328
   length, +0x700, +0x710 direction; compact light +0x32c.
4. `RequestCreate`.

**netType, the main choice:**

| | 1 (own) | 2 (other user) |
|---|---|---|
| Limit | counts against `LimitOfPlayerCreation`; 0x141265eb0 removes the oldest own build or refuses | cap 2268, evictable |
| Checks | none | buildability and "cell loaded", unless +0x9e or +0xad is set |
| Saved | yes | yes, with its netType (the save writer has no filter for it) |
| UI | "yours" | likes and the other user's name |

Used: 2 with +0x9e = 1 on every machine that did not build it, 1 on the builder's. Then nobody loses an own bridge because a friend
built one, and the host's save keeps friends' builds.

**Copying a structure = the save's own path**, one for all categories (read again in the code, `world_structures.cpp` uses it):
- Write: vt+0x118 `(obj, u8 rec[400] zeroed, Array<user>* empty)`, then `FreeUserArray` 0x140afb7e0. Rope points: vt+0x138 = size (rope
  0x1e8, others 0), vt+0x128 `(obj, buf, size)`: buf[0] number of points (at most 30), buf[1] flag, 4 floats per point.
- Record: +0 category, +1 level, +2 netType, +5 flags (0x10 = was visible), +6 u16 area, +0xc id, +0x10 transform, +0x50 ContentID and
  locator GUID, +0x68 durability, +0x84 int[6] materials, +0xa0 size of the rope part, +0xa4 server id. Clear flag 0x10, ContentID, GUID and
  server id before it goes to another game.
- Read: `DescriptorFromRecord(ignored, rec)` 0x14125dfe0 (sets +0x9e), for a rope desc vt+0x10 `(desc, buf)`, then `RequestCreate`.
  With netType 2 the level is worked out from the materials.

How the online path does it: every online kind has a handler (interface 0x1432124c8) and slot 16 = "make the world object from the
server's". Constructions 0x140c957f0, vehicles 0x140c59040, signs 0x140c471d0, traces of other people 0x140c3f5d0. We copy what slot 16 does at the end
(descriptor + `RequestCreate`); we do not fake server objects, because these need server ids, futures and JSON-like info.

### 3.3 Identity

Stage structures have fixed ids. Player-made ids are 11000 + n: equal in all games that loaded the same save, but two players who build
at the same time get the same new id. So:
- **Every player counts in a range of its own**: mgr +0xb0 is moved to 8,000,000 x player number (+ what is used already). The host keeps
  the game's own numbers. No build has to wait for an answer, and no two are equal. LoadSave puts the counter back: set it again.
- Compare id + category + position before any change. On a mismatch count and skip, never guess.
- An own build over the limit removes the oldest netType 1 object with reason 0x12, on a guest also the host's out of the save: skip
  `RemoveInternal` 0x14127ee70 there, creation goes on.

### 3.4 Upgrade, repair, damage

- The terminal pays through `LevelUpCommand_OnCharge` 0x1412b12b0, which calls `AddOwnMaterials(obj, int[6]*, silent)` 0x14128d010.
- Lever: hold obj +0x380 exclusive, write the materials, set +0x3cb = 1. The object's update starts the level-up with effects and sound. It runs only near the player and the mark is not saved, so the mod
  compares level and materials (0x14128dbd0) once for every structure of a map its player comes to.
- Scripts give materials with silent = 1 (0x1412d9f30), in every game: only silent = 0 is a payment to send.
- One total per structure, kept by the host. A guest sends the **amount paid** (a delta with a request number), the host adds it and
  broadcasts totals. Never send totals from guests: with 3 or more payers the last one would win.
- What a guest says of a structure (paid, repaired, removed) carries his world, his run and a number. He keeps it until the host has answered that number, says it again after a reconnect, and leaves
  the structure alone until then. The host does a number once and drops words of another world.
- On the machines, own materials (+0x280) = the host's total, and leave +0x1f8 to the real online service. (DS1 put the payments of guests
  in "others"; it works, but then own + others differs per machine.)
- Durability: `SetDurability` vt+0xd8 (0x14127fd10; no-op for auto-paver and monorail, for mines while +0x440 is set), repair vt+0xa0. The game lowers it through `AddDamage` 0x14128a5f0 (1 timefall, 2/3 disaster, 4 destroys itself, 5 wildfire).
  Guests skip `AddDamage`; the host sends durability when it moved by 1 % or crossed a visible step.
- Repair: guest's `RepairCommand_OnCharge` 0x1412b10c0 sends the amount, the same way as materials.

### 3.5 Remove

`RequestRemove(obj, reason, bool, bool)` = vt+0x20 (0x14127f5f0; ladder and others override it, so hook the message handler 0x141376000
**and** the base). `RemoveConstructionByPlayer(id)` 0x1412d9c80 is the script version: reason 1, flags 1, 1; it needs the entity. Use the
virtual for objects without one. A guest's removal is a request to the host. All removals end in `RemoveInternal(obj, reason, b, c)`
0x14127ee70. Reasons: 1 dismantled, 2 decayed, 3 and 0xd disaster, 6 and 0x13 destroyed, 7 temporary, 10 could not be made, 0x12 over the limit.

### 3.6 Do not upload

A session blocks the game's servers as a whole (`platform.md`), so nothing below is needed there. A friend's structure must never reach the public server as ours. Writers: SetConstructionMaterials 0x140ae31d0 / 0x140ae4d50,
UpdateObject 0x140ae2fe0, ReCreateObject 0x140ae1f90 / 0x140c8a8b0, DeleteObject 0x140adb4d0. Suppress by object (instance id in our
session table), not globally. `platform.md` covers a full offline switch, which is simpler if we choose it.

## 4. Roads, monorail, mines, transponders

- **Auto-paver** = structure of category 13, **monorail rebuilder** = 25, **mine** = 17/18, **transponder** = 20. Their materials and level are
  section 3.4 without changes; ids are fixed by the level.
- Road sections: `DSRoadManager` 0x14623f9f8: +0x28 SRWLOCK, +0xc0 count, +0xc8 pointer, stride 0x1c, sorted, all areas: +4 u32 area, +8 u32 hash, **+0xc float condition 0..100**, +0x10 float progress 0..1
  while it is built, +0x14 building, +0x15 completed, +0x16 to be looked at, +0x18 flags (0x40 = is being completed). Saved raw. Manager: +0xe0 look at the marked ones, +0xe1 at all, +0xe2 a condition changed.
  `Road_FindSection(mgr, hash, area)` 0x141ed5970 takes no lock; with area 0 it takes the area the player is in. An auto-paver knows its hash (+0x428 -> +0x58 -> +0x60).
- Every game wears its own sections with its own rain (0x141ec9d10). The update (0x141ed54f0, once a second) does something only for sections of the area its player is in. At condition 0 with +0x14 clear it takes
  the section away and puts its auto-paver back to level 1 without materials (0x14126b590 -> 0x1413073e0).
- `Road_SetCompleted` 0x141ed1d60: +0x18 |= 0x40, +0x14 = 1, +0x10 = 1, +0x16 = 1, manager +0xe0 and +0xe2 = 1. `Road_ForceDestroy` 0x141ee5df0 (a script's): +0xc = 0, +0x14 = 0, +0x16 = 1, manager +0xe0 and
  +0xe1 = 1. Both take the lock and know only the area the player is in; the mod writes the same fields. A section that a guest finished on the other map is written there, too: the host's save then holds it as being
  completed, and the game does the rest when somebody arrives.
- Repair of a road: `0x141ed1ed0(_, hash, delta)`, 1.0 = 100, from the auto-paver's repair (vt+0xa0, 0x141307ab0).
- Monorail: `DSMonorailManager` 0x14623f9c8, lines +0x18/+0x20 (stride 0x3b8), parts of a line +0x320/+0x328 (stride 0x40): +8 float condition 0..100, +0x38 u32 number of the rebuilder. A part is never "not
  done". `Monorail_AddCondition(_, number, delta)` 0x141e6def0, 1.0 = 100.
- **What the mod does:** the host's roads and rails are the truth. A row (finished, condition) exists for what differs from the save. What a guest's player finishes or mends he tells the host; the host adds what
  was mended to his own condition. The guest's own rain does not count: 1 and more beside the row, or beside the save where there is no row, is put right (`GuestTrack`, world_rules.hpp, tested by tests/world_tests.cpp).
  LIVE, two games (tests/live/roads.py): worn, mended by a guest, repaired at the auto-paver, gone in both, paid for by a guest and there again in both; a rail worn and mended.
- **The monorail's trains**: moved by `Train_Move(train, dt)` 0x141e65ac0 with the time of the frame, which stands still while the player is in a menu or a scene. So the place of a train is not a function of the clock, and
  each game had them somewhere else. `Train_Place(train, metres)` 0x141e66cc0 puts one down, +0x128 is its next stop, `Train_Route` 0x141e66e90 works out the way to it.
- What the mod does (world_trains.cpp): the trains of the lowest player number in an area count for all there. A train more than 15 s off is put to its place when nobody is within 400 m, any other runs a little faster or slower
  until it is right (0.6 to 1.4 times when the player is within 30 m). Trains of one line and direction are matched in their order along the line.
- **Mines**: `ConstructionDoMining(int id)` 0x1412dac40 is called by the level's scripts in every game. It sends a message to the mine's entity (0x1412dacf0), so a game that has none loaded should dig nothing (READ; called by hand beside a station it made nothing either, what else it needs is not known). It asks for pieces on the mine's shelf (carrier type 23) with the reason 0x16 at request +0x69; cargo.cpp lets that through
  on the host only with `kHostMines` in cargo.cpp, which is off in 0.5.0 (`mined_skipped` counts the others): until then every game gets its own. What a mine holds is in the table of the stores (9.1).
- Footpaths (`DSNetRoadSyncManager` 0x143213550, logs in the road manager) form from walking. Each machine walks its own and the
  ghosts could be fed in later. Cosmetic; leave out of the first version.

## 5. Vehicles

### 5.1 Objects

`DSVehicleManager` (0x14623fa20): +0x10 SRWLOCK of the spawn queue +0x18/+0x20; +0x30 array of 0x110-byte infos, at most 114, count +0x7950;
info +8 ContentID, +0x10 transform, +0x80 area, +0xa0 entity; mgr +0x7ad8 = vehicle the local player drives.

`VehicleEntity` (0x10e0; bike 0x13e0, truck 0x14a0, coffin board 0x1280):

| Offset | Meaning |
|---|---|
| +0x320 | entity handle (per machine) |
| +0x340 | physics instance (+0x120 speed) |
| +0x490 | 1 truck, 2 bike, 3 coffin board |
| +0x494 / +0x49c | custom parts bits / colour |
| +0x498 | origin: 0 stage, 1 own, 2 other user, 3 special |
| +0x4b0 | driver's entity handle, -1 = none |
| +0x4e4 | engine: 0 off, 1 starting, 2 running, 3 stopping, 5 broken (life 0, for good), 6 drowned (water +0x594 above 1.3, for a truck 2, or +0x4f4 bit 14; back to 0 when it is out of the water); 5 and 6 cannot be mounted |
| +0x505 | 1 player driver, 2 other driver |
| +0x518 | signed speed |
| +0x5c0 | driving controller |
| **+0x720** | **GUID of the locator: the same in all games, zero for player-made ones** |
| +0xe8 | WorldTransform as an entity; +0x740 is the last teleport's |
| +0x348 | physics body |
| +0x4a8 / +0x510 | ContentID wanted at the spawn / i16 area |
| +0x4f4 | bit 29: the manager removes it with its next update |
| +0x910 / +0x914 | life / max |
| +0x91c | repair state 0..1 |
| +0xcf0 | headlights: ride.md, section 4 |
| +0x9b4 | float, seconds left without power after an electric hit; counts down in each game, the mod sends the owner's |
| +0x960 | battery object: +8 (0x968) charge, +0xc (0x96c) max |
| +0x1068 / +0x1070 | server id / user handle. The set-up (0x141f5b3bd) gives every vehicle of origin 1 **this machine's** user, whatever the spawn record says [P] |

### 5.2 Spawn and remove

- **Identity:** the save keeps a vehicle's ContentID (saved record 0xb0, +0x50) and gives it back at loading, so all games that loaded the
  host's save have the same number for the same vehicle. Vehicles made later get numbers that mean something in one game only.
- The spawn record's +0x58 has to be a string of the game (the empty one, 0x143b34ca0), +0x6e the area or -1. 0 as battery = full.

- `Vehicle_QueueSpawn(mgr, record*)` 0x141f25ed0: any thread. Record 0x78: transform, +0x40 kind, +0x44 origin, +0x48 parts, +0x4c battery,
  **+0x50 `IVehicleSpawned*`** (dtor, `OnSpawned(this, entity*)`), +0x58 server id string, +0x60 user, +0x68 colour. The callback is how we
  bind our net id to the entity. Our object must outlive the queue.
- When the vehicles' data (0x14a1d5ce8, count +0x20) is not loaded, the consumer throws the whole queue away **without any callback**: look before
  queueing, and take a callback object back after a while.
- Leave record byte +0x6c at 0. The consumer 0x141f26130 treats 3 as "enemy vehicle": it asks the bandit or ghost mech manager for a place and
  drops the record when another vehicle is near. 3 and 5 also run the eviction below.
- **Eviction:** `Vehicle_MakeRoom(mgr, kind)` 0x141f25bb0 removes a vehicle when there are 64 trucks, or 16 bikes, or 16 coffin boards.
  It runs every update and picks by the **local** player. With 8 players spread out, a guest can lose the truck a friend is driving.
  Detour 0x141f259a0 (the picker): return null on guests, and on the host skip vehicles that any player drives or stands near.
- Remove: set +0x4f4 bit 29 and let `Vehicle_Update` do it, or `RemoveEntity(entityMgr, entity, 0, 0)` 0x140176a40 on the game thread.
- A vehicle asked for twice (the host was slow, the guest asked again) comes twice. The host does not ask for a second one while the first is on its way (`Waiting`), and `Bind` takes away one that comes
  for a number that has its vehicle already (bit 29).
- Garages: 5.6.

### 5.3 Who simulates

The driver's machine simulates; without a driver the host does. Handover needs a number that only grows (owner epoch), given by the host:
1. Guest presses ride. The game mounts at once; the guest asks the host for the seat.
2. The host grants (epoch + 1) or refuses because someone was first. On a refusal the guest is put off through the normal ride-off.
3. State packets with an old epoch are dropped by everyone.
4. On ride-off the driver sends the final transform and speed; the host takes over once speed < 0.5 m/s or after 2 s. A driver who
   disconnects gives the vehicle back to the host.

### 5.4 Driving a copy

**What the mod does (live):** no controller. After the vehicle's own `UpdateInput` 0x141f66e10 `(vehicle, float dt)` it calls what the game itself
calls there, `Body_SetTransform(vehicle +0x348, WorldTransform*, vec4* velocity, vec4* spin)` 0x14243bf40, with the pose of the driver's game.
- An error under 1.5 m goes into the **velocity** (6 x the error per second), a larger one into the position. A body whose place is written in every frame hops:
  0.19 and 0.68 m from frame to frame in place of 0.41. Through the velocity it is 0.39 to 0.43 m.
- Far corrections and unloaded vehicles: `Vehicle_RequestTeleport(vehicle, WorldTransform*, u32 flags, i16 area or -1)` 0x141f6c540, the function
  the game uses in 27 places; 0x141f5fa10 is only its last step.
- vehicle +0x4F4 |= 4 wakes a sleeping body. +0x4EC bit 0x40 means "was ridden". The save filter 0x141f68540 always keeps origin 0 and 1 and the coffin boards; origin 2 (found in the
  world, of another user) only with a bit of 0x20040 set or less than 150 m away [P]. So the host's save would lose such a vehicle parked far off by a guest: the mod sets 0x40 on every vehicle a guest
  owns, loaded or not (not seen live: no vehicle of origin 2 was met). 0x141f6c060 only sets 0x20000 and takes the vehicle off the player's own list [P].
- **A vehicle of an enemy** is moved by the enemies feature, with its own driver at the wheel. Pushed along a line through the player at 8 m/s, the copy took him 7 m along. Now the first 60 ms of a contact count, as
  a hit of a vehicle does in the game alone, and it goes through him from then on: he was hit, moved 0.4 m and lay for two seconds.
- **A copy whose driver got off on a slope** rolls away before this game parks it: seen 11 m, although the table was right. So a copy that stands is held at its
  place by the same call with no speed, without the wake bit, while it is 0.1 to 6 m off. On the same slope it then stayed within 0.22 m (four rides).
- For engine sound and exhaust the copy gets a controller of ours as well: ride.md, section 4.

`Vehicle_SetDriver(vehicle, u64* rider, on, controller*, keep)` 0x141f6bde0 attaches a **controller object**, the engine's interface for
"who drives" (vtables: player 0x14325e2a0, NPC 0x1433ad028). Six slots: dtor, `Update(ctrl, dt)`, reset, is-reversing, brake, notify.
The vehicle reads only this block of it:

| Offset | Meaning |
|---|---|
| +8 | acceleration, -1..1 |
| +0xc | second axis: lean/pitch (L) |
| +0x10 | steering |
| +0x14 | scale, 1.0 |
| +0x18, +0x1c | written back by the vehicle too |
| +0x24, +0x25 | u8 flags, brake/boost (L) |
| +0x28 | (G) |
| +0x30 | the vehicle |
| +0x38 | raw throttle / target speed (L) |

**The mod must not call `SetDriver` for a friend.** It reads the rider's entity without a check while it holds the vehicle's lock: without a valid rider that is a fault, and the lock stays taken
for ever, which hangs the game (ride.md, section 4). A handle whose top byte is 0 is taken for **the player** and also written to mgr +0x7ad8. It refuses when a driver is attached or the state is 5/6.

- Seat lock (live): detour `Player_CanRideVehicle(search, vehicle)` 0x140edd4b0 and answer 0 when another player sits there, unless it is a truck whose second seat is free (ride.md). The game asks it for the nearest vehicle
  (0x140edcfe0: search +0x58 = its info, +0x218 bit 8 = near enough, bit 2 = can ride). `Vehicle_MsgGetUsability` and `Vehicle_MsgGetLockedUsability` are **not** asked for this:
  a player with only those locked got on and had to be put off again.
  Before that question it must be the nearest vehicle, in reach and in front. The original then casts a 0.3 m sphere up from the vehicle's middle, and anything there means no [P].
  `vehicles state` shows the last question as `asked`: old or absent = out of reach, `yes` false and `taken` false = something above it, `taken` = a friend sits there.
- **A friend's copy against the local player** (LIVE): the character mover (Jolt's virtual character) takes over the speed of a body that touches it, and only bodies of the
  layers 3 and 20 are kept from that (list 0x146281290; contact +0x5E = "may push", tested at 0x14247f402). A copy gets its speed anew in every frame, so it never slows down: the player
  was carried along, up to 15 m. No handler of the player for being hit by a vehicle was found; the falls and staggers it has come from attacks (`MsgDamage`, `MsgDSAttackHit`).
  The mover asks its listener about every contact: `Capsule_ContactValidate(capsule +0x50, contact)` 0x1402fd9c0, false = there is no such contact. The mod answers false for a copy that comes
  at 2 m/s or more until the two have been apart for 0.3 s, unless he stands on top of it (0.6 m or more along its own up axis, so a slope does not matter; once it has tipped over, by the height in the world: `OnTop`, vehicle_rules.hpp): it goes through him. A slower one still nudges him.
  Then the player's own fall takes over (LIVE): `PlayerFall_LosesFooting` 0x140fd47f0 of DSPlayerFallActionPlugin feels for the ground under him, takes the vehicle he is inside for a steep slope, and
  he lies on the ground for 4.3 s (action 21) up to 1.2 m away. The mod answers 0 there while a copy at that speed is around him (`Within`) or touched him less than 0.3 s ago; the contact alone
  is not enough, it can stop while he is still inside. Six hits at 6 to 7 m/s and a truck uphill: he stands on, where he was.
- The truck has no open bed. Its roof is 2.5 to 2.9 m above its origin; the game leaves a player up there behind when a friend's copy drives off. The mod carries him: what the copy moved and turned in a frame is done to him, too (`Aboard`, `Along`, vehicle_rules.hpp).
- **The sign over a vehicle** (LIVE): `Vehicle_FillMarker(vehicle, marker, camera)` 0x141f5e680 fills it in each frame and copies the user +0x1070 to marker +0x44; the HUD
  (0x1417e76b0) shows star, title, name and likes only when that is not 0. So a friend's copy carried the viewer's own account name. In a session the mod lets the function see 0 for vehicles of
  origin 1 and for those another player drives; icon and battery stay. The field itself is not changed.
- Passengers: ride.md. `PassengerSeat` (cargo carrier type 35) carries special cargo and NPCs, no player.
- Damage: `Vehicle_ApplyDamage(life, DamageInfo*, vehicle, vehicle)` 0x141f24770, life = vehicle +0x8b0, runs in every game that sees the hit, and a copy whose life came to 0 is broken for good (state 5),
  whatever the owner says later [P]. Written, switched off in 0.5.0 (`kShareHits`), never seen: the mod lets it run on a friend's vehicle for its effects and then puts the life back. The loss goes to the owner (`kHit`, summed over 100 ms) when the local player
  dealt it, or when the owner is too far away (200 m, `Told`, vehicle_rules.hpp) to have seen it himself.
- Parts and colour of a vehicle that stands in the world: virtual +0xc0 `(vehicle, u32 parts, u8 keep)` and +0xb8 `(vehicle, u32* colour)`, both need the loaded model to show it. The garage menu
  (DSParkingMenuCommandSetVehicleCustomize 0x140c19f90) writes only its own record of the vehicle; the command after it changes the entity (5.6). The mod looks once a second and tells the others of a change (LIVE, both directions).
- The host's truck and bike, 660 m away from him for two minutes and through a save and a load, are still in the table and stand where they stood (LIVE, `tests/live/vehicles_far.py`).
- Battery, life, repair: 1 Hz and on change, from the owner. Structures charging it (0x141f7f1e0) act on the owner's machine.
- Load on the vehicle: a carrier in the baggage table (cargo topic), keyed by our vehicle net id.

### 5.5 Wheels and what they touch

`KjpPhysicsVehicleInstance` (table 0x1434185a8) is updated at 0x14247a1c0 on the threads of the physics. +0x78 / +0x80 count and list of the wheels, 0x100 each (READ IN CODE):

- wheel +0x78 = weak pointer to the mover (its +0x20) of what it touched last, +0xed = has contact, +0x40 / +0x50 / +0x60 the point on the wheel, on that mover and in the world.
- A wheel looks only downwards. Whoever stands beside the tyre is not touched; whoever has the wheel come down on him is (LIVE: a truck set down on a head, every time, for about half a second).
- One step: 0x1424786d0 (wheel, vehicle, dt) asks the mover of **the last step** where the touched point is now, for the speed of the wheel over it. Slot 0x40 (0x14247b6a0) asks slot 0x1D0 for the
  rotation, **then** slot 0x1B8 for the place. Without a mover the point counts as not moved. Only after that 0x1424776e0 casts the wheel again and writes the new contact. A parked vehicle that sleeps
  returns at once (0x14247a0e0) and keeps its contact until somebody gives gas.
- `PhysicsCharacterMoverRigidBody`, the capsule of a body, answers both from its body [+0xD8] and does not look whether that is there. Taking its component off writes 0 there (slot 0x1A8, 0x142482690)
  before the object is destroyed, which is what clears the weak pointer. A step in between crashes the game at DS2.exe+0x2481b0e (LIVE, once by itself in 0.3.0, a friend at a truck
  got on; every time when +0xD8 is emptied while a wheel is on the capsule, with the same calls: `tests/live/wheel_contact.py`, `ST2_NET=0`) or, when only the rotation is answered for it, at
  +0x2481804 (LIVE: the guard of 0.4.0 did that and so never helped).
- So the mod never takes a capsule off a living body (`player-entity.md`, "When a body is solid"). As a net it answers slot 0x40 for capsules itself, both questions under one hold of the mover's lock (+0xD0),
  and for one that is gone: not moved. `bodies: a wheel asked N times for something that is gone` in the log = the net was needed.

### 5.6 Garages and the monorail

One list for all of them, `DSParkingManager` [0x14623e628] (the functions are in `tools/re/bindings/world.json` as `Parking_*`):

| Offset | Meaning |
|---|---|
| +0 | SRWLOCK |
| +8 | 0x1000 records of 0x50 |
| +0x50008 / +0x50010 | count / pointers of the used ones, ordered by the facility's ContentID |
| +0x50018 / +0x50020 | the free ones, last in first out: a pointer is soon another vehicle |
| +0x50030 / +0x50038 | record of the vehicle that waits for the player to leave the private room / ContentID of the one he came with |
| +0x50048, 68, 88 | his own presets for new vehicles |
| +0x50240 / +0x502c0 | facilities where a train arrived |

- Record: +0 ContentID of the facility (**another one in every game** for what was built in the session: send the construction's number), +8 what the
  vehicle is (u16: kind in the low 4 bits, origin in bits 4 and 5; +0xa charge above the maximum; +0xc colour; +0x10 parts; +0x14 likes; +0x18 server id;
  +0x20 user), +0x28 state, +0x30 time, +0x38 entity, +0x41 recycled, +0x42 the entity is a vehicle of the world and not one the menu shows, +0x48 likes.
  Life and charge are not kept: storing repairs and charges.
- States: 0 stored, 1 another online user's, 3 on the monorail, 5 like 3 for another list of cargo: these last. 2 (out, or on the elevator) and 6 (in the
  field near the garage) are made by `Parking_Begin` for what stands there and freed by `Parking_Purge` when the menu closes. 4 is free.
- The menu works by commands that can be undone ([0x14623df98], +0x38 facility, +0x48 elevator): one changes the record, then
  `DSParkingMenuCommandSetVehicleEntity` brings or hides the vehicle. `MenuCommands_Commit` makes it final; only then the entity of a stored one goes and a
  recycled record is freed. Until then the commands point to the records. A taken out vehicle is made while the menu is still open.
- The cargo of a stored or recycled vehicle goes to the facility's warehouse slot 0x1b (monorail 0x45, state 5 0x46) at once, not at the commit.
- `Parking_MoveToField` brings what is on the monorail when a train arrives, but not while the player is near that facility (it stays on the list of arrivals until he goes). With `force` it is called for
  all of them when a map is **left** (0x140c1d6d0, from the level's OnBeforeDeInitialize). A load leaves them on the way (live).
- The ship's garage is construction 300 in the same list (live: stored there, through a load, taken out by its menu). An elevator has no ContentID: it is found in the map of all entities,
  `EntityManager` +0x398, 0x20 an entry (GUID, entity +0x10, used +0x18), +0x3a4 entries, lock +0x3a8.

What the mod can do (`vehicle_garage.cpp`; **switched off** by `garage::kShared` in 0.5.0, so every game has its own garages): each lasting record is a row of the host's. The game's records follow the rows; a guest's put, take, recycle and
change are wishes that the host grants once and answers the same way when they come again. Until then the guest's vehicle is told to nobody. Only the
host's game brings vehicles of the monorail. The host's record of a vehicle a guest took stays until his game has made the vehicle, so no save has neither.
Records are never touched while the menu is open. Recycling's materials are the stores' business (9.1).

## 6. Weather

`DSWeatherManager` 0x14623fa10. The forecast is a table of 4 layers x 64 regions x 0x60 bytes at +0x8c0 (state, start, end, 32 forecast
bytes, 32 derived bytes, rain window, flags). Current layer +0x68c0, clock in seconds +0x68c8, start of slot +0x68cc, next roll +0x68d0,
slot 600 s.

- Rolling (0x141ef3240) is a **hash of the rounded clock and the region index**, not random. Same clock and same region states give the
  same weather. One flag is the exception (entry +0x58 bit 0, "no rain where the player stands"), which uses the RNG 0x1463c4dc0 and the
  local player's region. That alone makes games drift apart.
- Host: every 10 s, and when the slot changes, send layer, clock and the entries of the current layer that changed (0x60 each, 6 KB for a
  whole layer, so a join is one small message). The save writer 0x141ef93e0 shows exactly which fields are persistent.
- Guest: write the next roll +0x68d0 behind the end of the slot (start + 606 s) with every frame, copy the entries, nudge the clock. Do it
  between two weather updates.
- **A clock can stand.** The weather update 0x141ef2c80 gets dt = 0 while [0x14623e4c0] +0x160 & 0x821211d000223, the time update 0x1406eaa90 stops while
  +0x160 & 0x82100f108167f or +0x168 & 0x14a0: the menu and the map of that player do it (live). The rate therefore travels with the clock, and a stop is sent at once. Entry +0x58 bits 1 and 2 are worked out again by each game: leave them out of comparisons.
- Layer = area 100 -> 1, 200 -> 2, others 0. `Weather_RegionAt` 0x141efa0f0 gives a position's region.
- Rain is a function of region and time, so **players in different places see different, correct weather**; only the table is shared.
- BTs, catchers and some enemies add local rain points (0x141ef8040, list +0xa0/+0xa8, owner pointer +0x20). They follow their owner, so the
  enemy topic must spawn the owner first. Send only points without an owner.
- Script `Weather_SetRegionState(area, region, type)` 0x141efbad0 is called by missions; the host's result travels in the table.
- Sandstorms (`DSSandStormAreaComponent`) and snow mode follow weather + facts (L).

## 7. Time of day

`GameWorldTimeState` = [[0x14623e338] + 0x58]: +0x20 float hour, +0x28 day, +0x2c/+0x30/+0x34 h/m/s, +0x38 cycle enabled, +0x40 rate.
Host sends hour, day, rate and the enable flag every 5 s. Guest: under 2 game minutes off, bend the rate; more, write the fields.
`Time_Set` 0x1406eaf40 only moves **forward**: a target slightly in the past adds a day. Use it only for the host's rests and cutscenes.
**Scenes set the hour**: a story scene has events on its timeline (`TimeEvent_Start` 0x14081fd40, end 0x14081fe50, a lapse 0x140822960) that set the hour through `Time_Set` and hold the clock (+0x39) until they end. They run in every game
that shows the scene, so a guest lets his game do it then and does not follow the host's hour until a second after it; the host's hour stands for all others meanwhile.
Resting in a private room must not move the shared clock unless the host decides so; guests' `Time_Advance` 0x1406eae90 is dropped.

## 8. Disasters

- **Earthquake:** `Earthquake_Start(GimmickMgr + 0x3590, GGUUID*, bool)` 0x141e25da0. In each area one player decides (the lowest number there, so the host
  wherever he is); the others skip local starts, ask him, and replay his with the GUID. State: +0x35c8 duration, +0x35cc elapsed, +0x3628 current resource. Far quakes: 0x141eb02e0. Avoid the script function for replay
  inside our own detour, it calls the same start.
- **Flood:** manager 0x14623fa18: +0x18 count, +0x20 waters, stride 0x28: +0 in use, +1 phase (0 dry, 1 rises, 2 full, 3 falls), +4 number, +8 seconds it takes, +0x14 / +0x18 seconds risen / fallen, +0x20
  resource. Its update 0x141f1cbf0 asks each water's condition over facts (`DSWaterDeformationFactCycleControl`, 0x141f1c8a0) and nothing else, so with the same facts the water is the same. Who joins while it is
  full sees it rise first. It reaches structures as `MsgDSConstructionFlooding` 0x1413760a0.
- **Fire:** `FireSpreadSimulationSystem` 0x1433f5420, a simulation on the graphics card in a window around the camera. It is started and stopped by scenarios with fixed places: by facts
  (`FireSpreadSimulationCycleFactControl` 0x142267970, `FactControl` 0x142267910) and by the weather of a region (`DSFireSpreadSimulationWeatherWatcher` 0x141d25ea0), both shared. The cells are not and cannot be
  sent: the front may differ a little between games (G). Structure damage from it comes from the host (section 3.4).
- **Avalanche:** a physics gimmick (`IsAvalanche` flag on shared gimmick data) (L). Share the trigger; boulders are local. A player hit by one
  is hit on its own machine only.
- **Sandstorm, meteor:** weather + facts, script `StartMeteo` (L).
- `DSConstructionDisasterManager` 0x14623ead0 damages structures: covered by "guests skip AddDamage".

## 9. Crystals and other pickups

`DSCollectibleManager` 0x14623f960: pool of 0x800 items at +0xca0, stride 0xa8 (+2 type, +3 state, +0x18 position, **+0x58 u32 id**), SRWLOCK
+0x776f0, taken ids at +0x77818/+0x77820 and a ring of 64 dropped ones at +0x7770c.

- LIVE, two games of one session: 824 items out in each, the same 824 ids.
- The id is the CRC-32 of the placed item's GUID, or of its position (0x141d0f970), so what is placed has the same id in every game. What is dropped gets its id from where it fell.
- What a type is (0x141d0a260): types 0 to 3, 18 to 27, 52, 53 and 58 to 61 are chiral crystals, the others five kinds of small creatures and things that grow. All go into the player's own pouch at once; none is unique. What is unique is cargo.
- **Each player has his own, on purpose.** The game grows a crystal again once its player has gone far away (0x141d1a913 -> 0x141d1a320), so it is a source for one player at his own pace. Shared, the first one to pass
  would take them from the others, and each game would bring them back at another time.
- **What he carries is in the save**: player object = Sam's entity +0x56D0, list at +0x1a34 (127 entries of 0x60, kind at +0x66), kind 3 is the crystals. Count 0x140e9d6a0, add 0x140e9d6f0 `(player, n, shown)`, within 0 and what
  he can carry. So a guest who loads the host's world has the host's crystals on him, and could pay them in a second time. The mod keeps a guest's own count for each campaign (file `crystals-<account>.st2`)
  and puts it back after every load; who comes into a campaign for the first time starts with none (world_stocks.cpp). The host tells the second of his clock (GameModule +0x160) at which his world was loaded and the one
  now: when he goes back to an older save, the guest's count goes back to what it was then, as the stores do.
- If that is ever wanted otherwise: observe `Collectible_MarkTaken(mgr, item)` 0x141d1a420 (called with the lock held: copy and leave), apply `Collectible_RemoveById(_, id)` 0x141d11230.

Lockers, shelves and storages are baggage carriers: `cargo.md`.

### 9.1 Materials in store

`DSRawMaterialSystem` = [0x14623e528]. Records of 0x70 bytes: facilities +0x28 count / +0x30, what players built +0x38 / +0x40. u64[6] the stock at +0 (crystals, resin, metal, ceramics, chemicals, special alloy), +0x60
construction id, +0x64 i16 settings, +0x66 level, +0x68 type. For mines (types 0x202, 0x203, 0x402, 0x403) the amounts are in the mine's component and exist only while its entity does. P where nothing else is said.

- Find by construction id 0x140b630c0, read 0x140b5f890, add within what fits 0x140b5fe80, take 0x140b5fcb0, never below 0.
- The terminal has commands that can be taken back: consume 0x140b60880 / 0x140b60a10, supply 0x140b60f70 / 0x140b60fc0. Taking back writes the whole old stock, so what a friend took meanwhile would be there again.
- An order's refill (0x140b5f690) and the gift at a level up (0x140b62f70) happen in every game by themselves.
- **What the mod does (world_stocks.cpp):** the host's stock is the truth and is published as totals. A guest's game tells changes, numbered, and says them again until they were heard; the host counts each once and in order. A guest's
  refill and gift are not told, the host has them himself. A command that is taken back changes only what it had changed. When two take the last of something at once, more was given out than there was: the host
  remembers that and takes it from the next that comes in.

## 10. Threads and locks

- Do all work in one place: a detour on `Construction_Update` 0x14125ed30 or `Vehicle_Update` 0x141f27980 (game thread), fed by a queue.
- Never hold two manager locks at once, and never send or allocate much inside a detour that runs under a lock (RequestCreate and
  MarkTaken do).
- Skip all applying while the state flags [0x14623e4c0] +0x160/+0x168 say loading or cutscene, and queue it. The game does the same.
- Everything can be null or unloaded: a guest 3 km away has the info but no object or entity. State must therefore be **kept as a table and
  applied again when the object appears**, not sent as one-time events.

## 11. Host table and sizes

Sync by census: the host keeps `netId -> {kind, identity, version, fields}` and sends what each guest has not confirmed. Late join, loss
and area change are then the same case. This is where the DS1 mod failed with more than two: it sent events to "the partner".
Rough volume: structures 40 bytes each, only on change; 8 driven vehicles x 60 bytes x 30 Hz = 14 KB/s per receiver; weather, time and
the rest under 1 KB/s.

## 12. Seen live

Host and one guest at 30 fps, 2026-12-24, unless it says three.

- **Same start:** same ids, levels, places, roads, vehicles and weather in both games, nothing missing. Instance ids are a safe key. Three games: equal too.
- **Late join:** a second guest who came after the first had built got his structures and vehicles, and all three tables were equal.
- **Building:** by command from every side at once, and by hand with the constructor (watchtower): same number, place and picture. Numbers of guests start at 8,011,000 and 16,011,000.
- **Rope and ladder:** copied through the save record, same course and length in both pictures. A rope's object writes its course with vt+0x128: float number of points, float "held or still falling"
  (fresh only when asked), then 16 bytes per point. The table takes a rope only once that flag is 0, 4 to 7 s after the player let go. Whoever takes the end of a rope that stands and lets go
  elsewhere tells the new course; the game lays a rope only when it makes one, so the others' copies are made again from the record.
  A player who climbs or walks along a rope holds its end all the time (the flag is 1, his action 11), so his copy is never taken away under him: a friend moved the same rope meanwhile, he climbed on, and the
  last one to let go decided the course. The host's own rope stayed his own (net type 1) in his game after a guest had moved it, and a course told while the host's copy was gone was laid when it was back.
- **Paying:** three players paid 50 and 70 into one generator at the same moment: 150 and 210 in all three games.
- **Saving:** the host saved to disk, all games ended, the host started again from that save: both guests' structures (netType 2), the payment and both their vehicles were there, and
  a guest who joined then had equal tables.
- **Rejoin:** a guest built a truck, left it 228 m away, its game was killed: after it came back all tables were equal and nothing had to be made a second time.
- **Line down** (host's process stopped for 17 s): a guest paid, repaired and removed structures before and after he noticed. All of it was in both games right after the reconnect, nothing twice.
  He rode a bike 37 m and got off meanwhile: it stayed there, in both. A truck he drove while the host did not answer for 8 s was not put back either.
- **A driver whose game hangs:** the vehicle is free for others 6 s after his line is given up.
- **The host loads an older world while the guest stays:** the guest is out of the session until he has fetched that world, 17 s in all. What was built or removed after the snapshot is undone in both,
  a structure and a bike of the guest from before it are there, all hashes equal. What the guest said while the host was loading is of the old world and dropped, in both.
- **Driving by hand:** bike and truck stand on the ground in the friend's picture and the rider sits on the bike. At most 0.8 m behind on the bike, 1.8 m with the truck over rocks, within 0.1 m at rest.
- **Seat:** friend on the bike: "can ride" false in 64 of 64 readings around it; after he got off, true in 64 of 64. With three players only one kept the seat.
- **Removal:** a vehicle removed by the guest was gone in both and did not come back.
- **Weather and time:** both clocks within a second, the hour within a few seconds of game time, same sky in pictures, also while the host is in a menu.
- **Cost:** all features listed for these runs together 0.15 to 0.5 ms a frame on average, 2 ms at worst.
- **Level by materials** (+0x3cb), rain, quake, damage and repair were seen working in the first live session.

Still open, with how to test it: `docs/live-world.md`.

**Area travel.** Moving within an area: `0x140752560(PlayerGame*, WorldTransform*, 2, 0, 0)`, in steps of 40 m. To the other area only the game's own way (P; the journey by `FastTravel_Request` is LIVE in both directions):

- Script functions `0x14074fb30(u8 flag, u32 constructionId)` and `0x14074fb80(u16 area, u8 flag, u32 constructionId)` end in ChangeArea 0x140709cc0. Called from outside they
  crash the game 3.5 s later at 0x140fc0e8f (live, also without the world features): a player action goes on for a player object that has lost its +0x3d0.
- A terminal, a transponder and the ship go through mission state 9, `DSFastTravelState` (vtable 0x1432a4e80), of the manager [0x14623eb50]. Its start 0x1413c1440 sets state bit 13
  (FastTravel), then it fades the picture out, and only then 0x1413c0390 moves the player: within the area, or by ChangeArea. It waits for the loading, fades in and clears bit 13.
- `FastTravel_Request(u32 from, u32 to, u8 wait, u8 hotspring)` 0x1413afe10 (script node DSFastTravel) queues that state. Both are construction ids; the area comes from the record of `to`
  (+0x80), the place from its object (vt+0x290). `from` has to exist: otherwise the state returns half begun and no journey is possible any more.
- The ship uses 0x140bbd560: the same request with a room at +0x1a. The travel menu calls HandlingBaggagesOnFastTravel 0x1411e34a0 before it asks.
- Test: 'structures stations [area]', then 'structures travel <id>'.

What each feature does while players are in different areas (read in the code):

- Structures: objects of all areas are in the list, so payments and wear for the other area reach the host's objects. Road sections of all areas are listed too: a guest tells the host of a road that got finished in
  his game, and every game, the host's too, finishes a road of the table when its player is there. Until then the host's save does not have it.
- Vehicles: both maps have the same coordinates, so every "is somebody near it" compares the area as well (`Apart`, world_rules.hpp; the same in cargo, enemies and scenes). A vehicle of the table is made only by a game that is in its area.
- Weather: each layer is rolled by a player who is in it. Enemies: owned by who has them in his game. Craters: area of the record.

## 13. Craters

A voidout of a catcher leaves a crater. P where nothing else is said. LIVE with the mod, two games: made in both within the same second it is one crater with the same angle and birth; it stays closed while one
player stands in it and opens in both in the same moment, 2.6 s after the last one left; a generator inside is gone in both; taken away by host or guest the ground is whole again in both.

- Way: DSCatcherAnnihilationComponent, at its end 0x141a05080 -> `Crater_FromLocator(DSCatcherCraterLocator*)` 0x1418df6a0 (+0x10 GUID, +0x20 position, +0x61 kind, +0x64 radius) ->
  `Crater_Add` 0x141ebc460 with 8.1 s delay. A territory has its locator at +0xb8. All locators: 0x14a1d3870 count, 0x14a1d3878 list.
- The blast that kills and throws is an attack of its own, in the game of who died only. Adding a crater hurts nobody.
- Records (0x78 bytes) in the environment manager [0x14623fa08]: list +0x12438 count / +0x12440 with lock +0x12430; new ones +0x12448 / +0x12450 with CRITICAL_SECTION +0x12408.
  +0x20 position, +0x38 radius, +0x3c age, +0x44 open, +0x4c delay, +0x50 number, +0x58 area, +0x5c angle, +0x60 flags (2 take away, 8 dead, bits 4 to 7 kind), +0x64 GUID, +0x74 birth in game days.
- `Crater_Update` 0x141ebcfb0 counts the delay down, but not while the player is in the Seam (bit 10). Opening (0x141ebdb10) lowers the ground, takes away collectibles and plants, removes gimmicks up to
  15 m beyond the radius, sends structures within the radius a removal with reason 0x11, and tells bandits and ghost mechs. Vehicles and cargo are not touched by it: the ground under them goes.
- **Coming back from the Seam after a voidout** (0x1413c88d0) sets the byte +0x1245d. The next `Crater_Update` then sets the delay of every record to 0, opens all closed ones of the area it is in, and clears
  the byte. Nothing else reads it. Not known: whether both run on the same thread; the mod looks at the byte right before the update.
- **On the way into the Seam** (0x1413c7512) the game waits up to 10 s for a record whose number (+0x50) is the newest (+0x12458, raised by `Crater_Add` under the CRITICAL_SECTION, read by 0x141ebca80 under
  the other lock) and is not the one it used last. Only then does it damage the cargo around the crater (0x1411dd840, 0x1411dda50). `Crater_Add` itself never looks whether there is one at that place.
- It goes away after 27, 1 or 4 game days (kind 0, 1, 2), once it is out of view. `Crater_Remove(GUID*)` 0x1418dfda0 (missions) takes it away at once.
- Saved: chunk 0x55a051c4, writer 0x141eb5130, loader 0x141ebdf80. Delay and "open" are not in it, so each crater of a save opens at the first
  `Crater_Update` after the load, and takes away what stands in it. The mod therefore knows which are held from the table, before the world is there: who joins while one is held has it closed. When the host himself
  loads, all load with him and it opens for all.
- A territory with a crater of its GUID is not started by a player coming near (0x141a0c9f0, 0x141ebc940). The start by GUID does not look.

What the mod does (world_craters.cpp): the host has a table by GUID (place, radius, angle, birth, area, kind). The game with the voidout tells him, every game adds what it lacks, with the same angle and
birth, and the host's save then holds it. It opens in all games at once: after 8.1 s, when no player is within the radius + 5 m, also none in the Seam who died there, and no boss area within 250 m is
running. For whoever comes back the mod takes the byte +0x1245d away and opens only those that are not held. Who dies in a crater that is there gets no second one: the record gets the next number instead. When two
games made the same one at once, the table's angle and birth go into the record while it is closed. The host refuses a removal of a structure by a crater (reason 17) while every crater of the table
there is closed, and gives it back through the table. A crater taken away in one game goes in all. The rules are in world_rules.hpp, tested by tests/world_tests.cpp. Test: 'craters state | make | remove'.

## 14. Traps

- `ds2db.py type` prints wrong fields for many types: it misreads the header. In the RTTI, byte +6 is the number of bases, +7 the number of
  message handlers (table +0x68) and +0xa the number of attributes (table +0x60, 0x38 bytes each).
- `Vehicle_MakeRoom` looks like a spawn function in the call graph. It removes vehicles.
- The slot 17 functions of the online handlers are not a general "update": for constructions the part read handles hot springs.
- ContentIDs and entity handles are per machine, but for what came out of the shared save (5.2). Otherwise only instance ids, GUIDs, road
  hashes and our net ids go on the wire.

## 15. The ship

Manager [0x14623e5c0]. Its anchors: [[mgr+0x10]+0x30], count +0x20, pointers +0x28; an anchor has +0x40 the value of the fact, +0x48 area, +0x50 place, +0xd8 "may sail there" (saved, no fact). The ship is construction 300. READ, not
seen live where nothing else is said.

- Where it lies is a fact of the global context; the anchor for it: 0x140bbdf30. The fact alone moves nothing.
- `Ship_Move(mgr, value)` 0x140bbd800 sets the fact, moves the construction, resets the ship's battle state and the respawn point. The construction itself is moved
  by a queue of the construction manager (+0x720, worked off by 0x141268950 -> 0x14128e3c0). LIVE, 2026-12-28: with the player 3 km away the fact changes, the ship stays at the old place although it has its entity. `Ship_Sail(mgr, 0)` 0x140bbd560 with the anchor at mgr+0xc8 is the journey of who is aboard.
- What the mod does (world_ship.cpp): every game compares the anchor nearest to its ship with that of the fact. When they differ for 4 s and no journey runs, it moves its ship, or makes the journey when its player is aboard. The bytes
  +0xd8 are the host's; what a guest's story opens is told to him.

## 16. The animals in the shelter

`DSAnimalSanctuaryManager` = [0x14623e5c8]: +0x10/+0x18 the animals (0x80 each: +0 species 0x12 to 0x1c, +0x1c variant, +0x34 likes, +0x38 number of the case it is carried in, +0x79 set free), +0x40/+0x48 the places where
some were set free (0x38 each: +0 resource, +0x18/+0x20 animals, +0x30 changed), +0x58 how many were ever brought, +0x5c which kinds. LIVE: the host's half with two players
without a game (words repeated, lost, three at one moment, save and load), the guest's half with a host without a game (his line dead for 8 s, too). Two real games side by side were not seen.

- Only the delivery at the terminal adds one (0x140bd5940), so only in the game that hands it in. It holds 50; one more throws one out.
- The places come from a list in the game's data (0x140bd3c60), so they have the same order in every game. In this version the list is empty (LIVE): an animal that is set free is only gone from the shelter.
- With places, an order to set one free would move it there in the game that hands the order in. The record knows its case by the number of that game: when somebody else carries it out than who took the order, his game
  finds no animal for it and moves none.
- **What the mod does (world_things_shelter.cpp):** the host's counts of (place, species, variant) are the truth. A guest's game compares with what it had before and tells the difference, numbered, until it was heard. Which of two
  foxes it is, and where in the shelter it stands, is each game's own.

## 17. Broken things of the level

Crates, lamps, barriers: "gimmicks". Their manager keeps a memory at +0x1230: 0x400 u64 keys (place +0xc0 and thing +0xa0, both out of the level's data, so equal in all games), +0x2000 four bits each (bit 0 how, the rest its age),
+0x2200 where the next goes, +0x2208 a map, +0x2218 the lock. LIVE by numbers: the guest's half (broken by others, aged by the host, whole again) and
the host's (broken by guests, aged once per delivery, save and load). Two real games side by side were not seen.

- Only the types 2 to 9 and 0x11 are remembered (0x141e3a1b0); all others are whole again when they stream in.
- `Broken_Note` 0x141e11580 remembers one, `Broken_Age` 0x141e112c0 makes all one older at every delivery; at five the thing is whole again.
- `Gimmick_Restore` 0x141e3f910 makes a loaded thing as the memory has it, `Gimmick_Break` 0x141e3ff10 breaks it (+0xc4 bit 0).
- **What the mod does (world_things_broken.cpp):** the memory is shared in 128 rows and one with their sum; a guest acts only when the sum is right. Things age on the host only, for everybody's deliveries. A thing that breaks in another
  game changes to its broken model here, without the pieces flying about.
- A delivery ages a second list, too ([0x14623f538] +0x88/+0x90). What it is for is not known.

## 18. How a structure looks and sounds

Each structure has six choices at +0x2f8 (8 bytes each: is one made, u32 which): hologram, music, water of a hot spring, colours of a private room. In its save record, without a need for an entity. Choose vt+0x2c8 (kinds 0 to 3) and
vt+0x2d0 (4, 5), clear vt+0x2d8. When a structure is finished the game picks one by chance, each game its own. LIVE by numbers, each half alone: hologram and music chosen, changed, taken away.
Two real games side by side were not seen.

- **What the mod does (world_things_looks.cpp):** one row for each structure with a choice, the host's. A guest tells which one of the six he changed. A look that a structure does not take is tried five times.

## 19. Signs

`DSSignboardManager` = [0x14623eb08]: +0x58 records that wait to be made (0x90 each), +0xa8/+0xb0 the signs, +0x1e0 the lock. A sign: +8 place, +0x58 type, +0x59 whose, +0x5a area, +0xa2 bit 1 on its way out. LIVE, each half alone,
with pictures. Two real games side by side were not seen.

- Whose: 1 the level's, 2 this player's, 3 other people's (from the service, none while a session runs), 5 one that asks for help and belongs to an order. A player has 100 at most, then the oldest goes.
- `Sign_QueueCreate` 0x1412a0710 makes one, `Sign_Remove` 0x1412a0770 takes one away. The manager's update counts every new own sign in the play record (u32 0x60) and tells it to orders.
- **What the mod does (world_things_signs.cpp):** every game has everybody's signs as its own ones, so the host's save keeps them and any player may take any away. A sign is known by type, area and place (0.5 m); a load puts it down on the ground, 6 to 20 cm lower in a test (LIVE). A friend's sign is
  taken out of the play record again; an order that counts signs still hears of it. Likes and the text of a sign are not shared, and over a friend's sign stands the name of the player who looks at it.

## 20. Looked at and not shared

All of it read in the code, nothing seen live.

| What | Why not |
|---|---|
| Generators, transponders | They save nothing of their own beyond what every structure saves. The battery of a vehicle is its driver's |
| Ziplines | One byte (+0x428), set when it is made. The rest is the structure and what it is linked to by its place |
| Camp equipment that rain eats away (guns, search lights, jammers, factories) | `DSConstructionCorrosionComponent`: each game by itself from the shared weather. That a jammer was hacked is a fact, and shared |
| Notes, cairns | There are none in the program. Traces of other people come from the service, which a session shuts out |
| Delivery bots | Only a name in a list of reactions and a sound of steps: no class and no store |
| Porters | They walk in each game by themselves; their load is the host's (cargo.md) |
| Enemy loot | `DSEnemiesBaggageGeneratorSystem` [0x14a1d5ca8] gives enemies pieces that exist: ordinary cargo, shared |
| Relief supply in a fight | `DSReliefSupplyForBattleSystem` [0x14a1d5ca0]: the helpers of each game throw to its own player, so each gets his. The pieces are ordinary cargo from then on |
| Footpaths | `DSNetRoadSyncManager`: looks only, each game treads its own |
| Count timers | [0x14623e518]: started by scripts and facts, which are shared; the clock runs in each game and stops with its player's menus |
| "Beat enemy" and "collect" orders (types 17, 18) | Nothing to add: how far they are is in facts, cargo pieces and enemy groups, which are shared (missions.md 2.10) |
| Reminders of the story | `DSStoryRemindManager` [0x14623e548]: each game reminds its own player |
