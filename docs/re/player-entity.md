# Player and entities (DS2.exe build 23923251, image base 0x140000000)

Static analysis only; nothing here was run live. Tags: **PROVEN** (read directly in code or RTTI), **LIKELY** (strong
indirect evidence), **GUESS**. Addresses are also in `tools/re/bindings/player-entity.json`.

## 1. What to build on

1. Every machine keeps exactly **one** Player and one DSPlayerEntity: its own Sam. Partners are ordinary entities of
   another type, never a second DSPlayerEntity (section 7).
2. Observe Sam from one place: the status block the game writes each frame at `Player+0x290` (section 5).
3. Move partner bodies with `EntitySetWorldTransform` + `EntityPropagateTransform`; use `EntityPlace` for jumps.
4. Each player owns his own vitals. Nobody writes another machine's health; hits travel as events and the owner applies them.
5. Identity is ours (Steam id / session slot). The Sam entity GUID is random on every spawn and useless across machines.

## 2. Singletons

| Address | Object | |
|---|---|---|
| 0x14623DF40 | PlayerManagerGame* | PROVEN |
| 0x14623DEB0 | EntityManagerGame* | PROVEN |
| 0x14623DF58 | DSMovableSceneManagerGame* | PROVEN |
| 0x14623E338 | GameModule* (+0x5A0 fast travel system) | PROVEN |
| 0x14623E4C0 | DSGameState* | PROVEN |
| 0x14623E9C8 | DSPlayerSystem* (size 0x2266C0) | PROVEN |
| 0x14623E638 | DSPBDManager* | LIKELY |
| 0x14A1DED00 | DSUIController* (+0x210 health gauge) | PROVEN |
| 0x1462473C8 | GUID-keyed fact database | LIKELY |

All can be null in the title menu and while loading. Check each time; do not cache across a load.

### PlayerManager

Four lists of `{int count; int capacity; Player** items}`: +0x08 normal players, +0x18 and +0x28 two special kinds,
**+0x38 all players** (count +0x38, items +0x40). +0x48 on: cached Player* per filter. No lock seen, so read on the game thread.

- `GetLocalPlayer(0)` 0x140268D90. `GetLocalPlayerEntity()` 0x140AC48A0 returns the entity or null. PROVEN.
- vt+0x08 Add 0x140754770, vt+0x10 Remove 0x1407549F0. Adding a normal player raises MsgRemotePlayerJoined and claims one of
  16 slots (0x260 bytes each) at `[0x14623E390]+0xEE420`. That is multiplayer code left in the engine; the AI topic should
  check whether those slots feed enemy perception.

### Player / PlayerGame (size 0x800, vtable 0x143191B68)

| Offset | Content |
|---|---|
| +0x10 | player GUID |
| +0x48 | Entity* (null while spawning) |
| +0x58 | byte, not human (LIKELY) |
| +0x60 | faction |
| +0x70 | int index; **0 is "the player" everywhere** |
| +0xC8 | last active camera; transform at `*(+0x18)+0x20` |
| +0xE8 | net object, null when local |
| +0x148.. | spawn request: setup ref, +0x151 requested, +0x152 use transform, +0x158 transform |
| +0x290 | status block, section 5 |

Virtuals: +0x40 RequestSpawn 0x140751BC0, **+0x70 Teleport 0x140752560** `(player, WorldTransform*, int mode, void*, bool)`.
Spawn body 0x140751CC0: makes a random GUID, raises the spawn point by 0.2 m, sends MsgPostSpawnPlayerCharacter.

## 3. Entity (size 0x330, vtable 0x143119BC8)

| Offset | Content |
|---|---|
| +0x10 | GUID (16 bytes) |
| +0x20 | weak pointer anchor |
| +0x68 | EntityResource reference; valid when `ref[0] != 0 && (ref[1] >> 52) & 0x80`, object at `*(ref[0]+0x20)` |
| +0x70 | EntityRep* (rep+0x78 back to the entity) |
| +0x80 / +0x88 / +0x90 | parent / first child / next sibling |
| +0x98 | u64 flags, changed atomically |
| +0xA0 | component container for FindComponent |
| +0xC0 / +0xC8 / +0xD0 | Mover* / Model* / Destructibility* (+0x70 invulnerable) |
| +0xE8 | WorldTransform: 3 doubles, then a 3x3 float rotation at +0x100 |
| +0x128 | previous transform |
| +0x198 | AIFaction |
| +0x288 | original (spawner) GUID, copied from the spawn info |
| +0x2A8 | CRITICAL_SECTION |
| +0x2D0 | message handler |

**Positions are absolute world coordinates in double.** There is no floating origin in entity transforms. PROVEN from RTTI
and the getters. Send doubles, or a 32-bit fixed point value in millimetres.

No name string or name hash was found; the name argument of CreateEntity is ignored. Use the resource GUID for the kind.

Flags at +0x98: 0 transform dirty, 1 visible, 2 hidden through the parent (LIKELY), **8 dead**, **9 asleep**, 10 attached,
12 dispensable, **28 in the world**, **29 being removed**, 34/35 sleep pending, 36/37 wake pending, 38 not prepared.
Treat an entity as usable only when bit 28 is set and bit 29 is clear.

### Functions

| Function | Address | Notes |
|---|---|---|
| GetPosition(out, e) | 0x14014B7F0 | takes the critical section |
| GetWorldTransform(out, e) | 0x14014B890 | takes the critical section |
| SetWorldTransform(e, wt) | 0x140120070 | then 0x1401201A0(e) to propagate |
| Place(e, wt, onGround, bool) | 0x140132740 | teleport; sends MsgEntityTeleported |
| SetVisible(e, bool) | 0x14013A5C0 | |
| RequestSleep / RequestWake | 0x140131200 / 0x1401312B0 | deferred in DS2: pending bits first |
| IsDead / Kill | 0x14014B4B0 / 0x14013BEF0 | |
| FindComponent(e+0xA0, rtti) | 0x14011FFA0 | binary search |
| SetParent(e, parent) | 0x140130900 | |
| SendMessage(e+0x2D0, e+0x2A8, msg, 0) | 0x1401618C0 | synchronous |
| FindEntityByGuid(?, guid) | 0x140178320 | shared lock; the GUID is the second argument |

### Threads and locks

- The entity critical section guards the transform only. The manager GUID map has its own SRW lock at manager+0x3A8.
- Create, remove, parent and sleep on the game thread. Network threads should only fill our own queue.
- The engine has its own deferred queue: 0x14011D850(manager+0x1FE8, call). LIKELY usable for work that must happen at the safe
  point; a hook on the snapshot writer (section 5) is simpler and already on the player update path.

## 4. Spawning and removal

`CreateEntity` 0x140169E60 `(EntityResource*, WorldPosition*, float rot[3][4], name unused, onGround, ...)` picks its own GUID.
For a GUID **we** choose:

1. Resolve the EntityResource. It must be loaded already: this path does not wait for streaming.
2. `FindEntityByGuid` must return null. **Adding a duplicate GUID ends in the engine's fatal error path.** PROVEN.
3. Allocate 0x1F8 bytes with the engine allocator, `EntitySpawnInfoCtor` 0x14016B170 `(mem, wt, resource, guid)`.
4. `EntitySpawnStart` 0x14016C0E0 `(info, 0)`. Result: weak pointer at +0x178, done +0x172, failed +0x173.

Spawn info fields: +0x40 wanted GUID, +0x58 transform, +0x99 place on ground, +0xA0 instigator, +0xC8 original GUID,
+0x170 add to world, +0x198 resource reference.

Remove with 0x140134D60(e) (deferred, LIKELY safe from update code). Direct removal is 0x140176A40.
The script export CreateEntityFromSpawnSetup is an empty stub in this build.

**Shared identity for world entities.** GUIDs of level-placed entities should be equal on every machine (LIKELY). Entities
spawned at runtime get random GUIDs, but +0x288 keeps the spawner's GUID, which may identify them (probe 3). For everything our
mod spawns: GUID = hash(session id, owner slot, counter), so all players name the object the same way without a table.

## 5. Observing the local player

### Status block, `Player+0x290`

`PlayerSnapshotWrite` 0x140E56E10 `(DSPlayerParamComponent*, float dt)` fills it once per frame. PROVEN. Hook its return
and copy the block: that is the whole observe side for movement and vitals. Offsets are relative to the block.

| Offset | Content |
|---|---|
| +0xE8 / +0xEC | health / max |
| +0xF0 / +0xF4 / +0xF8 | stamina / current max / base max |
| +0x100.. +0x118.. +0x1DC.. +0x1F0.. | further gauges with their maxima, unnamed |
| +0x134 / +0x138 / +0x13C | speeds (LIKELY) |
| +0x190 / +0x1A0 | two vectors, velocity and direction (LIKELY) |
| +0x200 | action state, `EDSPlayerActionStateExported` (LIKELY) |
| +0x210 / +0x218 | ids of the ridden vehicle; 0x1401783C0 turns one into an entity |
| +0x244..+0x274 | 13 words of action flags |
| +0x3C0 | the entity's WorldTransform |

### Action state (controller+0x7548, copied to +0x200)

0 none, 1 basic, 2 levitate, 4 pickup, 7 care for BB, 8 rest, 9 interactive, 10 climb, 11 rope, 12 natural, 13 jump,
14 ride vehicle, 15 zipline, 18 fast attack, 19 parry, 21 fall, 22 step on, 24 evade, 25 damage, 26 gesture, 27 ghost, 30 avalanche,
34 death, 35 sequence, 36 private room, 37 Heartman's room. Names PROVEN from the enum; that this field uses it is LIKELY
(8 and 14 are compared next to rest and vehicle code). Move type enum: 0 idle, 1 walk, 2 run, 3 dash. Stance: 0 stand, 1 crouch.

### Action flags (param+0x5D0..+0x600)

This is a bitset indexed by `EDSPlayerActionFlagExported` (387 flags, exactly 13 words): flag n is
`word[param + 0x5D0 + 4*(n/32)] bit (n%32)`. LIKELY, with several independent matches: the damage code tests bits 132/133
(guard right and left) and 207/208 (catch baggage right and left) as pairs, and the snapshot groups 235..239 (getting up, unconscious).

Flags worth sending: 31 vehicle driving, 32 cart driving, 63/64 boss phases, 90 in air, 91 falling, 92 blown away, 93 evasion,
98 attack mode, 101 aiming down sights, 109 reloading, 113 firing, 118 resting, 119 asleep while resting, 125 guard, 155/156 breath held,
234 holding BB, 235 getting up, 239 unconscious, 240 carried by a river, 249 sliding, 256 balance recovered, 269 stealth,
297 in a turret, 306 catapult, 310 crouch dash, 317 no backpack, 327 hiding in the coffin board.
Send them as a small mask of our own, not the raw 52 bytes.

### Component cache on DSPlayerEntity (size 0x57C0), written by init 0x140DC5070. PROVEN

+0x5658 controller, +0x5668 marker, +0x56B8 mover, +0x56C8 param, +0x56D0 inventory, +0x56D8 baggage carrier, +0x56E8 life,
+0x5700 streaming control, +0x5710 DSPlayerComponent (+0x1B8 DSPlayerState), +0x5718 equipment, +0x5720 model control.

The mover (RTTI 0x144353FA0) keeps no second position that we must also write: its teleport handler 0x140EE32B0 only marks itself for
a restart when MsgEntityTeleported arrives. So `Place` is enough and raw writes to entity+0xE8 are wrong for Sam. LIKELY.

## 6. Teleport

| Way | Address | Use |
|---|---|---|
| PlayerGame::Teleport | 0x140752560 | Sam, short distances with the ground loaded. Sends MsgDismount, then Place. Mode 0 exact, 1 and 2 snap to ground |
| Fast travel to a transform | 0x14071FEA0 | the engine's long distance path; returns without effect if GameModule+0x5A0 is null |
| Place | 0x140132740 | partner bodies |

Neither short path waits for terrain. For "join the host" use fast travel, or place Sam and hold him until the ground is
loaded. DS2 has its own fast travel menu types, and game state 13 (FastTravel) marks it running; whether it goes through 0x14071FEA0
is open (probe 5). Partner bodies: interpolate; call Place only above about 10 m of error.

## 7. Why the engine must see only one player

- The lookup "find the player with index 0" is inlined all over the game: 0x14623DF40 is referenced about 1200 times in 1003
  functions; DSPlayerSystem in 357 functions; the DSPlayerEntity type in 81. PROVEN counts from a byte scan.
- A second **Player** with index != 0 would be skipped by that lookup, but joins the remote player lists and slots. Not needed.
- A second **DSPlayerEntity** is unsafe. PROVEN: init registers a marker in DSPBDManager and overwrites its player index (+0x75A0);
  the life component init 0x140E6E190 replaces the listener at DSPlayerSystem+0x6E8. In DS1 a cloned Sam crashed in init, and sleeping it
  changed the real Sam's sleep state.
- Never forward a DSPlayerSystem export for a partner. AddItem, EquipItem, RecoverFull, SetModelType, SetVisible, RideOffVehicle and
  RequestMoveTo all act on index 0, the local Sam.
- Damage: 0x140E4F7F0 ignores any entity whose DSPlayerState is not the active one, so partner bodies need our own hit detection.

With 8 players nothing here is per pair. Each machine has one Sam and N-1 bodies in an array indexed by session slot. Never store
"the partner" in a global: that is what limited DS1 to two.

## 8. Vitals, death, game over

DSPlayerLifeComponent (entity+0x56E8, size 0x670): **+0xD8 health, +0xDC max, +0x13C stamina, +0x134 current max stamina**,
+0x130 base max (LIKELY), +0xF6 last damage reason, +0xF8 attacker id; +0x158/+0x15C and +0x3DC.. are unnamed gauges.
BB value: equipment component +0x11E0, 0..100 (LIKELY).

- AddHealth 0x140E6BCC0 `(life, delta, 0, 0, u16 reason, ContentID*)`. The game's exports pass reason 0x337 and id -1.
- SetHealth 0x140E6B970 clamps, updates the HUD and at 0 raises the PlayerDied state. AddStamina 0x140E6C520.
- Damage path: MsgDamage -> 0x140E4F7F0 -> **0x140E771F0 `(life, info)`**, which applies parry, guard, armour and reactions.
- **Block damage:** increment the int at DSPlayerSystem+0x2264F8 (decrement later). AddHealth then drops losses. Never write a fixed
  value: the game uses the same counter.
- Consciousness: +0x104 now, +0x108 max (READ, 0x140E6C000). Electric weapons take no life, they empty this; at 0 he is knocked out, the way bandits mostly win. +0x120 reason and +0x128 attacker of the last knock-out.
  The last hit's result is kept at +0x2F8 (READ, 0x140E771F0): f32 life, stamina, consciousness.

### Game state bits (DSGameState +0x160/+0x168, pending +0x170/+0x178)

Bit = `EDSGameStateForScript`. PROVEN: the test function 0x1406A59E0 indexes 128 bits, and the bit SetHealth raises, 41, is
PlayerDied in the enum. Raise 0x140B30270, clear 0x140B30310 `(state, bit)`.
- **After a death** (seen live, with 100 % save): PlayerDied for 7 s, a scene of 5 s, then the Seam: bit 10 (KnotSpace) is set (the mod calls it phase dead: he is not drawn for others, and no world is sent from there), and the player floats
  25 to 30 m above the ground at the same x and y. X held for about 2 s ("Repatriate") brings him back; 10 s later bit 10 is gone. Who dies in a bandit camp wakes up outside
  it and his cargo is in a postbox of the camp. Teleport with mode 0, 130 m up, is a sure death; mode 2 puts him on the ground instead, or on the roof of what is built there (a watchtower: 20 m up).

2 pause menu, 3 private room, 6 cutscene, 9 subspace, 10 knot space, 12 result, 13 fast travel, **14 game over, 15 faint, 16 boss battle,
18 annihilation (voidout)**, 19 movie, 20 in-game cutscene, 24 loading, 30 system pause, 31 area changing, 38 stays in the private room,
**41 player died, 42 player fainted**, 57 combat with a catcher, 58 combat with a BT, 71 bike battle, 77 photo mode, 81 avalanche.

Send this 128-bit value from every player. It tells the others when a body must be hidden (3, 6, 9, 24), when not to
teleport or spawn (13, 24, 31), and it is the simplest death signal. Do not raise these bits remotely: each has side effects on that machine.

One player's death must not end the mission for the rest. The mission failure reasons are in `EDSMissionReasonGameOver` (7 player died,
2 boss annihilation, 11 died on the beach); the mission topic owns that decision. Lou's death count for game over is a resource value.

## 9. What is visible on Sam

- Outfit: `EDSPlayerModelType` 0 suit, 1 porter, 2 private room, 5 naked, 6 jacket, 7 bare top, 8 body bag. Colour set: `EDSPlayerCamouflageType`
  0..14. Hood: 0 normal, 1 oxygen mask, 2 otter, 3 camel. Local setters: 0x140D94DC0 `(u8, u8)` the model type, 0x140D94ED0 `(u8)` the pattern of the suit (each sends MsgDsNotify); how suits look: `suit.md`.
- Worn pieces are separate entities made by the equipment component from its resource (`DSPlayerEquipmentManageComponentResource`,
  one EntityResource per piece). Index `EDSPlayerEquipmentEntityIndex`: 0 backpack, 1 Odradek arm, 2 BB pod, 3 BB, 4 canteen, 5 shoes,
  6 spare shoes, 7 ring terminal, 8 hologram, 9 Dollman, 10 ammo loader, 11 cap, 12 glasses, 13 gloves, 14 boomerang holder, 15 holster, 16 harmonica.
  A partner body can use the same EntityResources and parent them to its joints.
- Weapon in hand: `GetCurrentWeaponEntity` 0x140DC9DC0. The slot is int inventory+0x18C0; slots start at inventory+0xE0, 0x40 apart. PROVEN.
  Send the weapon's resource GUID, never the pointer or entity GUID.
- Cargo on the back: see `cargo.md`.

## 10. Observe, apply, suppress

| State | Owner | Identity | Observe | Apply on others | Breaks with 8 players if |
|---|---|---|---|---|---|
| Transform, speed, action, flags | that player | session slot | status block | SetWorldTransform on his body | bodies are not indexed by slot |
| Health, stamina | that player | session slot | status block, `kVitals` on change (feature `friends`) | the line under his name only | anyone writes another's vitals |
| Death, faint, loading, room | that player | session slot | game state bits | hide or down the body | death is treated as "the partner died" |
| Outfit, gear, weapon | that player | slot + resource GUID | equipment, inventory | attach the same resources | resources are not loaded: queue and retry |
| Hits between players | the victim | event id per attacker | our hit test | victim calls AddHealth | events are not deduplicated per attacker |
| Entities spawned by the mod | the spawner | our GUID | our table | spawn with that GUID | GUIDs lack the owner slot |

Budget: about 60 bytes per player state at 20 Hz is roughly 9 KB/s up for 7 peers. Send game state, gear and vitals on change only.

### When a body is solid (the default; `[players] solid=0` ends it)

A capsule in layer 10 (humanoid blocker, `bodies-anim.md` section 7) with the player's own size: radius 0.4 m, so two players touch at 0.8 m; its mover pushes out at 1 m/s. PROVEN from data.
`players_solid.hpp` decides, tested in `tests/pose_tests.cpp`. The capsule is a component that is made once and stays as long as the body. While the body is not solid it is held 1000 m below: taken off, it crashed the game when a wheel had
touched it (`world.md` 5.5). A body whose player is gone is hidden at once, and deleted when its capsule was away for a second and thirty frames (`solid::Parting`).

| Case | Rule |
|---|---|
| same spot, spawned or jumped into the local player | solid only from 1.2 m apart, for half a second at least; off in the same frame below 0.6 m |
| doorway, ladder, narrow place | touching (below 0.95 m) for 1.5 s: it gives way until both are 1.2 m apart again |
| vehicle, fall, catapult, late correction | off while the body or the local Sam is faster than 8 m/s, and on a teleport |
| rides, climbs, rests, is hurt, in a scene | the sender's flag 2 (its action state and no parent entity) and the same test for the local Sam |
| sits, lies, crouches | off while the head joint is less than 1.3 m above the feet |
| at a terminal | the local player there: off, since the game puts everybody at the same place; a body within 1 m is not drawn either, or two stand in each other in the pictures of a delivery |

PROVEN live on 2026-12-25: both on the same spot (free, walks out, then solid), walked and sprinted into (held at 0.81 m, slid round him, he does not move), both at once, jumped into (through him), pushed on and on
(gives way after 1.5 s), standing in the door of a facility while the other goes in and uses the terminal, ridden past (not solid for a rider), left while leaned on. Nobody was held or thrown.
A scene for all three, standing 1.3 m apart: off while it plays, nobody held afterwards. GUESS: that layer 10 does not touch a vehicle that somebody else drives. A friend's vehicle itself does push the local Sam along (up to 15 m): that is the vehicle, not the body.

**On a vehicle** the player hangs on it (entity+0x80 is the vehicle, PROVEN live). The pose then carries his place on it, and the others put him onto their own copy (`VehicleOf`), one frame ahead of its last
place. By his own coordinates he sat up to a metre beside the seat when it set off. **No news for 10 s** (a game that was killed): he is not drawn, though his place is kept for five minutes.

## 11. Pitfalls

- `Player+0x48` turns null on death, room changes and loads. Fetch it each frame and drop cached component pointers with it.
- DS2 sleep and wake are requests. Test flag 9, not the return of the call.
- `tools/re/ds2db.py type` misreads this build's RTTI header. Right layout: +0x06 base count, +0x07 handler count, +0x0A u16 attribute count,
  +0x40 name, +0x58 bases, +0x60 attributes (0x38 each), +0x68 handlers (type, function). Enum values are 0x30 apart, count at +0x08.
- The repo's caller index misses calls: no recorded caller does not mean unused.

## 12. Live probes, most important first

1. **Partner body.** Spawn a non-player humanoid with a chosen GUID beside Sam, move it each frame for 5 minutes. Bit 28 stays set and it follows:
   design confirmed. It snaps back or animates against us: its mover must be disabled first.
2. **Snapshot.** Log block +0xE8..+0x208 and the 13 flag words while standing, crouching, running, jumping, falling, swimming, riding, resting.
   Expect the enum values of section 5. Different values: rename from the log.
3. **Stable GUIDs.** Two machines, same save, same place: dump GUID, +0x288 and resource GUID of entities within 200 m. Same GUID: use it. Only
   +0x288 equal: use it with a rank per spawner. Neither: match by resource and position.
4. **Damage block.** Raise DSPlayerSystem+0x2264F8 by one and take a fall. No loss: safe to use while joining. Loss: another path calls SetHealth.
5. **Long teleport.** Call 0x14071FEA0 with a point 2 km away. State 13 or 24 appears and Sam lands on ground: use it to join. Nothing happens:
   log callers of 0x140752560 while using the game's own fast travel.
6. **Death.** Log game state changes through a death, a faint and a voidout. Expect 41, 42, 18 and then 14. This shows where to intercept.
7. **Gauges.** Drain battery, blood and boots one at a time and see which unnamed gauge moves.
8. **Thread.** Log the thread id in the snapshot hook. Constant: use it as the mod's tick. Changing: move the tick elsewhere and only copy here.
