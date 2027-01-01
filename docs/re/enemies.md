# Enemies and combat

DS2.exe build 23923251, base 0x140000000. Tags: **[S]** seen live, in a host and a guest at one bandit camp; **[P]** proven by reading the code only, **[L]** likely, **[G]** guess.
Seen live with bandits, one catcher (boss area), the BTs of the open world, animals and ghost mechs (soldiers and a Deng). Addresses live in `tools/re/bindings/enemies.json`.

## 1. Short version

1. All NPC enemies share one damage component family and most share one "low" component family. That gives three levers that cover almost everything:
   - **Freeze**: the message MsgDSAISuspend / MsgDSAIActive to the entity, and a hook that keeps the brain off [S]. Not the low component's own suspend, see section 5.
   - **Hit capture**: `NpcOnMsgDamage` 0x1418b2370, every NPC type including BTs, animals and bosses.
   - **Defeat capture**: `NpcOnDefeated` 0x1418afb40, one function reached by every NPC damage component, with a defeat type.
2. A ContentID (entity+0x320) is local to a machine. The shared identity is the spawn NameHash (u32) or the spawn GUID (entity+0x288).
3. The AI carries its target as a ContentID. The game reads the player as **type 0, slot 0, serial 0 = id 0** in many places, and `GetContentInfo(0)` is always the local player. So an enemy naturally fights only the player on its own machine.
4. Therefore: one simulating owner per enemy, normally the player it is fighting. Everyone else runs a frozen, driven copy. This works for N players without teaching the AI about remote bodies. Remote targeting (section 6) is an improvement to add later, not a requirement for the first version.

## 2. Singletons

| Global | What | Notes |
|---|---|---|
| 0x14623DEB0 | World / entity manager | per type id tables +0x20e0+type*0xe8; damage queue +0x18/+0x20, critical section +0x30; time +0x128 [P] |
| 0x14623F348 | DSBanditManager* | [P] |
| 0x14623F130 | DSGhostMechManager* | same base class as the bandit manager [P] |
| 0x14623F058 | gazer manager* | SRW lock at +0 and +0x68, info array +0x18 stride 0x100, active list +0x20/+0x28 [P] layout, [L] name |
| 0x14623F020 | DSCatcherManager* | territories +0x10 count / +0x18 ptrs, **active territory +0x20**, SRW lock +0x70 [P] |
| 0x14623F050 | support hunter manager | [L] |
| 0x14623EC28 | DSNpcManager* | Higgs, RedSamurai, Neil/EwMine, RescuedNpc; lock +0x68 [P] |
| 0x14623F350 / 0x14623F538 | animals / chiral creatures | [L] |
| 0x14623E010 | AI manager | stimulus manager at **+0xb8** [P] |
| 0x14623DF40 | players | +0x38 count, +0x40 PlayerGame*[]; player+0x48 entity, +0x290 content info [P] |
| 0x143FD8F50 | content info service (static object) | first argument of GetContentInfo [P] |

All of these are null or empty before a world is loaded. The managers are built in 0x141ec2c70 [P].

## 3. Identity

`ContentID = (type << 56) | (slot << 41) | serial`. Type is the top byte (EDSContentType): 0 Player, 1 Bandit, 2 BanditCP, 5 Catcher, 6 Gazer, 28 CatcherDummy, 29 animal, 30 Higgs, 32 GhostMechCP, 33 MechSoldier, 34 Deng, 35 Dron, 36 BaggageDog, 37 MechBike, 38 MechOctopus, 39-42/54 chiral creatures, 43 Hunter, 44 CapsuleCatcher, 47 Hologram, 49 Neil, 50 SupportHunter (setup 2029e709-6233-4048-9ab8-f3e0d8030d56: a DSAIIndividualComponent and the BTs' damage component, no low component; so has Hunter 43) [archive], 51 EwMine, 53 RedSamurai, 56 RescuedNpc, 57 Magellan. The slot and serial depend on local spawn order. **Never send one over the network.**

Stable keys:

| Key | Where | Use |
|---|---|---|
| NameHash u32 | low component +0x5c; sneaking info +0xa0 | sneaking NPCs. Manager maps: +0xa0 NameHash -> ContentID, +0x148 NameHash -> Info* [P] |
| spawn GUID, 16 bytes | entity+0x288 | all spawned entities. Manager map +0x158 GUID -> Info* [P]. The game itself hashes it (crc32 of both halves) into mission messages (0x141a07550), so it is meant to be persistent |
| CP GUID, 16 bytes | CP info +0xd0 | camps; used by the CP script exports [P] |
| territory GUID | territory +0x10 | BT boss areas; used by ActivateCatcherTerritory [P] |

Net key to use: `(EDSContentType, GUID)`, with NameHash as a check. A runtime spawn with an empty GUID (reinforcements, printed mechs, boss adds) gets an id from the host. For bandits the GUIDs match on two machines [S].

Resolve functions [P]:
- `GetContentInfo(service, ContentID*)` 0x141cbbae0 -> DSEntityContentInfo* or null. For type 0 it ignores slot and serial.
- `EntityFromContentId(_, ContentID*)` 0x1401783c0 -> Entity* or null (checks entity+0x320).
- `SneakingNpcManager_GetInfo(mgr, ContentID*)` 0x141bd5c40.
- Map lookups need the manager's SRW lock at **+0x98** (shared).

Seen live [S]: a host and a guest who got the host's world have the same GUID, NameHash and even ContentID for every bandit, and the same
ContentID for the vehicles of a level. The rule about ContentIDs stays for enemies, since spawns made later are not covered by that.

## 4. Structures

**An entity that falls asleep (bit 9) loses its parts** [S]: damage component, life plugin and brain are freed and made anew when it wakes;
the low component stays. A pointer to a part is good for one frame only: look it up again, and take "asleep" as "has no parts".
How many are awake is limited by distance (bandits: seen up to about 480 m) and by a number per type (manager +0x30, +0x40, +0x50) [P].

**Entity**: +0x10 ObjectUUID, +0x80 parent (the vehicle it sits in, type byte 14) [S], +0x98 u64 flags (bit 8 dead, bit 9 asleep/removed: components ignore damage and suspend messages; bits 29 and 31: DoDamage returns at once; bit 11 set when a stimulus exists), +0xa0 component container (`FindComponent(container, rtti)` 0x14011ffa0), +0xc0 mover, +0xe8 WorldTransform (f64 position at +0xe8, rotation from +0x100), +0x190 AI agent, +0x198 AI faction, +0x288 spawn GUID, +0x2a8 critical section, +0x320 ContentID.
Send a message: `Entity_SendMessage(entity, msg, 0)` 0x140130c60 [P].

**DSEntityContentInfo** (one record per content, exists without a live entity): +0x08 ContentID (-1 = free), +0x10 f64[3] position, +0x88 Entity* (null when not realized).
- DSSneakingNpcInfo: +0xa0 NameHash, +0xc8 f64[3] home position [L], +0x120 CP ContentID.
- DSBanditInfo: +0x178 EDSBanditType, +0x17c condition (3 and 5 = restrained / captured) [L], +0x180 inactive reason bits 17-19.
- Gazer info: +0xa0 bit 0 = active against the player, bit 5 = available, bit 4 = other [P code, L meaning].

**DSNpcLowComponent** (rtti 0x14443f3e0): +0x48 entity, +0x5c NameHash, +0x68 flags (bit 0 visible/LOD, bit 2 suspended). Derived: DSSimpleSneakingNpcLowComponent 0x1444748b0 -> bandit, warrior, Neil soldiers, every ghost mech except MechOctopus. Higgs, MechOctopus and RedSamurai derive directly from the base and do **not** have the suspend slots. BTs have no low component.

**Sneaking NPC manager** (bandit and ghost mech, same base): +0x98 SRW lock, +0xa0 / +0x148 / +0x158 maps, +0x128/+0x130 CP info count/array, +0x138/+0x140 members per type. DSBanditManager +0x180/+0x188 = 300 bandit infos, stride 0x1e0.

**CP info**: +0x08 ContentID (-1 = free), +0x88 entity, +0xd0 GUID, +0x100 CP component.
**CP component** (DSSneakingNpcCPComponent 0x144475510): **+0x110 phase** (EDSSneakingGamePhase: 0 Normal, 1 PreCaution, 2 Caution, 3 Evasion, 4 Alert) [P], +0x1a8 f64[3] last known player position [L], +0xd0/+0xd8 members count/array: their low components [S]; there +0xf8 alert level, +0xfc value (100.0 at alert) [P writes, L meaning].

**DSNpcDamageComponent** (base rtti 0x1444327a0, vt 0x143203220): +0x50 entity, +0x60 pending result queue, +0x168 life plugin, +0x290 last defeat type.
Also +0x48 entity (same as +0x50), +0x295 "undying" (clamps gauges to 1 instead of a defeat). +0x168 may be null; the apply step does not check it. Bandits: +0xabc / +0xabd previous and new condition (0 dead, 1 faint, 2 sleep, 3 restrained, 4 none) [P].
**Life plugin**: four gauges, stride 0x28, each `+0 enabled bit, +8 previous value, +0xc value, +0x10 max` starting at +0x28. The generic defeat test 0x1418afa90 looks at life only and wants `value <= 0 and previous > 0` [P], so writing 0 into the value alone does not kill:

| Gauge | enabled | value | defeat type when <= 0 |
|---|---|---|---|
| life | +0x28 | **+0x34** (max +0x38) | 0 Dead |
| faint | +0x50 | +0x5c | 1 Faint |
| sleep | +0x78 | +0x84 | 2 Sleep |
| restrain | +0xa0 | +0xac | 3 Restrained |

This comes from GetDefeatType 0x1418afad0 [P]; the max field is proven only for life. Remaining EDSNpcDefeatType values: 4 Dying, 5 Captured, 6 PrinterDestroyed.

**Down is not the end** [P]. The bandit's step after the gauges (vt+0x260, 0x141a458b0) looks at life first: an empty life gauge sets low +0x2d8 = 3 and
clears the marks faint, sleep and restrained, whatever he was before, and "defeated?" (0x141a45f90) is true for the new condition 0 from every other one.
So who lies knocked out or tied up can be killed, and the mission is told a second time. Who is tied up while knocked out keeps the mark 17 beside 19, and
his condition at +0xabd stays 1: read 19 first. Getting up (0x141a476f0) sets the state 1 and clears all three marks.

The faint gauge counts up again while the enemy lies there (0.4 to 2.4 a second, maximum 2000 to 3000); when it is full the enemy gets up
[S]. Writing it full wakes him at once [S]. So a copy is held below full until the table says that he is up, and then filled.

**DamageInfo**: +0x00 vec, +0x10 impulse, +0x20 weak ref to the attack event (attacker, weapon and attack data hang off it), +0x60 physics material, +0x68 part index, +0x70 time, +0x7c/+0x80/+0x84 damage, +0x48 multiplier, +0x8c severity, +0x98 WorldPosition of the hit. Size 0xc0. It holds weak pointers, so it cannot be sent as raw bytes.

## 5. Functions to use

### Freeze (switch the brain off)
- **What works** [S]: `Entity_SendMessage(entity, {MsgDSAISuspend vtable 0x14311a708, 0}, 0)`; on again with MsgDSAIActive 0x14311cf80. DSAIIndividual
  handles it at 0x1418ca240: byte +0x4f40 = 1, knowledge off, references dropped; the AI update 0x140576090 checks the byte. The individual is
  `FindComponent(entity+0xa0, DSAIIndividualComponent rtti 0x1444479a0)` +0x50.
- **The game takes it back** [S]: `AIIndividual_ClearOff` 0x1405772b0 (7 callers, on AI worker threads) clears the byte whenever a behaviour ends. The mod
  hooks it and sets the byte again for the brains that have to stay off.
- **Do not use** `Low_SuspendAI` 0x141bccb40 (vt+0xd8) [S]. It sets flag bit 2 at low +0x68; the manager's selection (0x141bd3d60, asks vt+0xe8) puts such an
  enemy to sleep, and the low component's next update (0x141bcc650 -> vt+0x260) resumes it, because no scene holds it. 24 enemies went to
  sleep and woke about 100 times a second, each time with new parts.
- `IsAIActive` (vt+0x168) is false for the knocked out, the dead and those a scene holds: never switch those on.
- Suspend stops decisions. A walk or ride already begun goes on [S]: the mover is still on, see "Drive a mirror".
- Without a low component the message works only if the entity carries a DSAIIndividual. A catcher and animals do [S]; Higgs, MechOctopus and RedSamurai by the code [L].

### Drive a mirror
- `Entity_SetWorldTransform(entity, WorldTransform*, u8 relative, u8 flag)` 0x140132740 [P that it sets the transform and notifies; L on the flags; the game calls it with 1, 0]. Main thread.
- **The mover has a place of its own** [S, P]. Who goes on foot is moved by a `DSNpcGroundMover` (entity+0xC0, vtable 0x14337d010, base `DSNpcMoverBase`): both its steps (vt+0x230 0x141ca3320, vt+0x238 0x141ca3ab0)
  ask vt+0x68, which is the byte **+0x68**, and do nothing while it is 0. On, it writes its own place over ours in every frame in which we do not write, and a copy whose owner's stands still
  walks up to 3 m away and back between two frames. So the mod clears the byte for as long as it moves the copy, moves the collision body itself (`NpcMover_QueueCollision` 0x141cf8d00, else done from MsgPostSkinnedModelUpdate
  only while the byte is set), and sets the byte again in the first frame it does not, followed by EntityPlace: the handler of MsgEntityTeleported (0x141cb62a0) takes the entity's place for the mover's.
- Not through the mover's own switch, vt+0x70 (0x141ca8d30): off, it also takes the collision body away and switches the brain on (it calls AIIndividual_ClearOff), and it changes how often the model is updated.
- Other movers (drones 0x1444623b0, bikes 0x144483040, those who ride) are left on; a copy that is put back three times gets EntityPlace every frame instead.
- Who sits in a vehicle seems to be thrown out by this [L: the driven copies stood outside while the owner's sat]. Leave him and move the vehicle (`PhysicsBody_SetTransform`, docs/re/world.md): 0.06 to 0.2 m off at 8 m/s,
  0.3 s behind [S]. A copy that never got in is placed beside the owner's seat and goes along standing.
- A driver waits until all of his crew sit. With the crew in the hands of two games he was still waiting after 25 s; in one hand they left [S]: passengers belong to who has the driver.

### Pose
- An enemy's `SkinnedModel` (entity+0xC8) is animated by the same function as a player's body (0x14027D670, bodies-anim.md 6). The mod reads the joints there in the game that thinks for the enemy, and writes them there in the others,
  after the copy's own animation and before the model matrices, so that gear, IK targets and the outline follow [S].
- Humans (80 joints, layout 0x449C2F83: bandits, armed survivalists, ghost mechs [L]): the 24 joints that make a pose, 32 bit each, the hips' place and the two hand attachments: about 120 bytes. Any other skeleton: a mask of the
  joints that differ from the rest pose, and those (a catcher has 133 joints, one with tentacles 187, a kangaroo 48). enemies_pose.hpp.
- **Weapons** are child entities on an `AttachToHelperMover`; the helper (mover+0xD0) says whether it is in the hand or on the back, and animation events change it. A copy plays no such events, so the owner sends the helper and the
  local matrix (+0x60) and `Weapon_AttachTo` 0x141de4d20 hangs it there [S].

### Damage
Order [P]: `World_QueueDamage(_, entity, DamageInfo*)` 0x1401792e0 (takes the world critical section, any thread) -> flushed once per frame by 0x140178ab0 -> `Entity_DoDamage(entity)` 0x1401336d0 -> MsgDamage -> `NpcOnMsgDamage(comp, MsgDamage*)` 0x1418b2370.
- NpcOnMsgDamage: DamageInfo at msg+0x20. It builds a result struct (vt+0xc0 computes it), queues it at comp+0x60 through `NpcQueueDamageResult(comp+0x60, result*)` 0x1418b5c30, then posts MsgNpcDamage.
- Result struct: 0x100 bytes, made empty by `NpcDamageResult_ctor` 0x140bafa10 [P]. +0 f32 life damage, +4 f32 faint damage (sleep if flags bit 2), +8 f32 stagger, +0x19 u8 part group, +0x1c i32 part, +0x20 f64[3] hit position, +0x40 impulse, +0x50 direction, +0x60 local position, +0x78 weak ref, +0xa0 u64 attack flags, +0xa8 u16 attack id, +0xb0 attacker ContentID (top byte 0 = the local player, -1 nobody), +0xb8 weak ref to the attacker, +0xd8 f64[3] attacker position, **+0xfa counts as a hit** (not "defeated", as an earlier version of this text said: the calculator 0x1418b3530 sets it, and without it nothing is queued), +0xfb no record. The ranges [0,0x38) [0x40,0x78) [0x98,0x9c) [0xa0,0xaa) [0xd8,0xfd) hold no pointers.
- Component slots, the same in every NPC class [P]: +0x80 `Queue(comp, result*)` 0x1418b34d0 (mechs 0x141981160), +0x90 `(comp, u16 attackId, u8 byPlayer, u8 noRecord)`, +0x98 `AddDamage(comp, float amount in xmm1, u8 faint, u8 byPlayer, u8 noRecord)` 0x1418b2650 (mechs 0x141980730): what scripts use, good for tests.
- +0x80 first runs +0xa8 (0x1418aecf0, bandit 0x141a4d7b0), which **converts the amounts by the attack flags** (bits 27, 18). For a result that was computed in another game this would happen twice: queue it with `NpcQueueDamageResult(comp+0x60, result*)` instead.
- The damage update 0x1418aee30 works the queue off, per result: +0xf8 accept, +0x250 apply to the gauges, +0x200 undying, +0x2f8 defeated?, +0x308 NpcOnDefeated [P]. For a bandit, attacker -1 skips the "an NPC does not kill a bandit" clamp in 0x141a45360 [P].
- NpcQueueDamageResult is the narrower place to hook: every route of damage ends there, and MsgNpcDamage (blood, reaction) is still posted when the hit is not queued [P].
- **On a mirror**: in a detour of NpcOnMsgDamage read the damage, hit position, part, attack id and attacker, send them to the owner, and return without calling the original. Blood, sound and hit reaction are then missing for the shooter until the owner answers. If that feels bad, let the original run and overwrite the four gauges from the stream.
- **On the owner**: apply with the computed amounts (damage per gauge), not by re-creating a DamageInfo. Build a result and call NpcQueueDamageResult: life falls once, and at 0 he dies with the fall and the mission's count [S]. A copy is felled the same way.
- A lasting effect (attack id 324) hits once a frame with life and faint 0 [S]: do not send each of them.
- It is a per-frame path with a low call rate. Still: no allocation, no logging, no locks in the detour. Copy to a ring buffer.

### Defeat
- `NpcOnDefeated(comp, result*)` 0x1418afb40 (vt+0x308) [P]. All NPC damage classes reach it; DSAnimalDamageComponent (0x141a730d0) and DSMagellanDamageComponent (0x140bb93f0) have wrappers that call it. It asks vt+0x300 for the defeat type, sends MsgMissionNpcDefeat (0x1418afee0), counts stats and drops for a type 0 attacker, and stores the type at comp+0x290.
- With result+0xfa = 0 it returns at once: a detour must not read +0x290 then, it still holds the type of an earlier defeat [P].
- Observe here on the owner. A mirror is felled through its own damage queue, so every game counts each enemy exactly once in its own mission; whoever shares mission counters must not add them up over the players.
- BT death also goes through MsgDSBTDie (gazer 0x1419ca600, catcher 0x141a07400).
- `Entity_Die(entity, DamageInfo*)` 0x1401347e0 is the low-level kill. It skips defeat types and mission counting; use it only as a last resort for a corpse that will not settle.
- Bandit condition set/clear: 0x141af27f0(low, cond) / 0x141af2930(low, cond); ghost mech 0x141907c90(low, state) [P code, L names].

### Camps
- `SetForceAlertCP(GUID*)` 0x141babda0 sets phase 4 and all members to alert, with the last known position taken from the **local** player [P].
- `ResetAndResurrectCP(GUID*)` 0x141bac3e0, `ResetCP(GUID*)` 0x141bac2b0, `ResetAllSneakingNpc()` 0x141bac250, `ResetAndResurrectAllSneakingNpc()` 0x141bac0c0 (also resets baggage lying in camps) [P/L]. They all end in `Npc_ResetCore` 0x1418a3580, which the mission code also calls directly (14 callers) [P]. **Hook that one** for resets, and 0x1418a3b40 and 0x141bac0c0 for coming back to life: a reset on one machine must become a host event, or camps come back to life for one player only. It picks camps by the local player's position, so replay it with the explicit CP id.
- `Npc_ResurrectCore(cid, u64* campCid)` 0x1418a3b40 is what ResetAndResurrectCP ends in (its only caller); -1 = all. ResetAndResurrectAllSneakingNpc does the same inline and does **not** pass through it [P]. Npc_ResetCore itself resurrects nobody [L]; only its seventh argument (`u64*`) names the camp, -1 = all.
- `SetForceAlertCP` writes the last known position as f64[3] to CP component +0x1a8 and then calls 0x141be27a0 and vt+0x130 [P]. The mod writes the place told by the alerting game over it afterwards; whether the members have copied the local player's place by then is open [G].
- `SetForceAlertCP` does not check CP info+0x100 (the component) for null [P].
- `RemoveDeadBandits()` 0x141a63ba0 posts a message to every bandit in the info array and clears part of the saved bandit state (manager+0x208) [P]. `IsExtinctionCP(GUID*)` 0x141babbc0: export target, body not read [L].
- The phase machine is CP vt+0x1a8 (0x141bc0b60, bandit 0x141a30cb0). Observe by polling CP+0x110; no hook needed.

- **Nothing but a mission brings a camp's dead back** as far as seen. Live, one game without a guest and without our other features [S]: all 22 bandits of a camp killed; none stood again beside it (1 minute), after
  1 minute 40 s spent 2.5 km away, after a save and a load, and after another minute away, 8 minutes in all, and the manager's revive 0x141a381f0 (DSBanditManager 0x14623f348, vt+0x30) was not called once.
  In a session the same camp stayed empty for 27 minutes. In code [P] only the script exports above call 0x141a381f0 directly. The names RespawnDays and RespawnDaysFact in the exe belong to the BT managers. Not tried: resting, a day of
  game time, an order that begins at the camp.
- Seen live [S]: a fight in one game raises the camp's phase to 4 and the other game follows once; the phases fall back to equal values. A revival
  called in a guest is held back, done by the host and seen in both.

### BTs
- A gazer decides whether it is active from its distance to player id 0: 0x1419be9a0 reads GetContentInfo(0) [P]. So a gazer wakes only for the local player.
- `CatcherManager_Activate(mgr, territory, u8 byProximity)` 0x1418e1300 (takes lock +0x70) starts a boss area. It has exactly three callers [P]: the script export (`ActivateCatcherTerritory(GUID*)` 0x1418e1610); a gazer animation event (DSGazerAnimationComponent MsgAnimationEventStarts 0x1419cacf0, the catch [L]); and the manager's update 0x1418e07a0, which starts a territory (last argument 1) when 0x1418e6f30 finds one for the **local** player's position. **This is the one place to observe and to replay a boss start.** The callers skip it when an area is already active; the function itself does not check.
- The same update ends the area: when territory+0x17d is 0 it clears mgr+0x20 [P]. There is one active territory per machine, so two players in two different boss areas are fine, as each machine has its own.
- A territory whose crater (a voidout's, world.md 13) is there is never started by proximity; ActivateCatcherTerritory starts it all the same. Its middle is then a hole. That is the likely reason why a
  player who died there and came back saw no catcher: his game had one (its life was set and its end applied), but not where the others had it [L]. So the crater stays closed while the area runs, also when he comes back (world.md 13), and a
  boss more than 150 m from its owner's place is brought there.
- `CatcherManager_IsActive(mgr)` 0x1418e1060: active territory set and territory+0x140 (alive count) != 0 [P].
- Catch and drag: DSCatcherDragComponent (rtti 0x144437de0). Dragging uses a process-wide target position at 0x14623F028. Catching belongs to the caught player only; do not mirror the drag, only the player's body.
- Gazers no longer count as available while a catcher is active (0x1419be8d0) [P].

### Perception
- `StimulusMgr_CreateVisual(mgr, agent, resource, WorldTransform*, float3* velocity, agent)` 0x1404f0800 [P: the player's code calls it exactly so, with entity+0x190, the resource, entity+0xe8, a zero vector, entity+0x190]; `StimulusMgr_CreateAural` 0x1404f09f0; `StimulusMgr_Remove(mgr, stim)` 0x1404f0ed0. mgr = AIManager+0xb8. They lock themselves. Pool limit 0x200 visual stimuli.
- Stimulus: +0x28 f64[3] eye/target position, +0x58 f64[3] place, **+0x98 owner ContentID**, +0xa4 float3 velocity, +0xb0 crouch/hide factor [L], +0xb8 visibility scale [L].
- The player's stimulus is made in HumanoidComponent's update 0x1407f11c0 (component +0x148). After creation it writes **owner id 0** whatever the humanoid is [P]. A second player-like body would therefore be reported as the local player unless +0x98 is rewritten.
- `DSKnowledgePlayerVisual_Accepts` 0x141c0bb50 accepts owner type 0 (any slot), but reads the flags from GetContentInfo, which gives the local player.
- `DSAIIndividual_OnGetAimTarget` 0x1418c9d10 returns the target ContentID (msg+0x10) and position (msg+0x18). Good for reading "who is this enemy fighting".

### Projectiles
- DSBulletSystem vt 0x1433b37f8, script export `CreateBullet` 0x141fc4840 (forwards many arguments, not decoded). Do not mirror bullets as objects. A frozen mirror does not shoot; replay the owner's muzzle effect from a "fired" event, and let only the owner's bullets do damage.

### Listing what lives
- `World + 0x20e0 + type*0xe8`: +0xd8 i32 capacity, +0xe0 `Entity**` by slot, with holes; number of types i32 at World+0x5570 [P: it is how the game resolves a ContentID, 0x141bd4c40].
- A sneaking NPC's spawn GUID counts as persistent for the game only if its low component's +0x60 is set (0x141bd4720) [P code, L meaning].
- Bandit low component: +0x2d8 i32 state (3, 5 = dead or captured, 4 = incapacitated), +0x2dc bits 17 faint, 18 sleep, 19 restrained; conditions 0x12, 0x13, 0x14 [P].
- Catcher territory: +0x10 GUID, +0x20 f64[3] position, +0x108/+0x10c radii, +0x140 alive count, +0x17d active, +0x185 started by proximity [P].

### Telling a loaded save from an area change
- `IsLoadBusyAny` 0x140709c60 is true for **both**: a save entry being read (GameModule +0x340 count, +0x348 pointer array, entry +0x10 state in 5..19), or the area manager 0x146266968 being busy (0x1426e7190) [P]. Only the first half means that the world comes from a save, so the mod reads the entries itself instead of looking at state bit 31.

### Other notes
- `GetContentInfo` never reads its first argument [P]: null will do.
- Damage result: +0x60 is a 16-byte vector, +0x70 an angle, +0x74 an unread u32 that may not be a float [P that it is copied as 4 bytes]. Do not test the plain ranges for NaN as a whole.

## 6. Remote players as AI targets

Without this a bandit owned by player A ignores player B standing next to it. Options, in order of preference:

1. **Ownership follows the fight** (what the mod does). The enemy is owned by the player nearest to it or already fighting it, and goes to another who fights it as soon as he is clearly nearer. No AI hooks. One camp fighting two players at once works, each
   player fights the ones nearest to him, and who stands in the way of a shot at somebody else is hit (shots.md).
2. **Decoy stimulus** [L]. On the owner create a visual stimulus at the remote player's place with an owner id of a Hologram content (type 47), accepted by DSKnowledgeDecoyVisual (vt 0x143374f68). Enemies look and walk there; probably no shooting.
3. **Second player id** [L]. Register the remote body with AssignContentId (0x140171b30, table type 0) so it has a type 0 id with a nonzero slot, write that id to its stimulus, and detour GetContentInfo 0x141cbbae0 to return a per-player shadow info for it. The knowledge entry keeps the id (+0xb8) and place (+0x28), so chase and aim follow. Risk: 510 direct callers, and every site that hard-codes id 0 still means the local player.

4. **As a companion of the player** [P, not built]. `DSKnowledgePlayerBuddyVisualDefinition` (vt 0x143378430, accept 0x141c0b750) takes stimuli of the types 0x23 (drone) and 0x24 (dog) that belong to the player, and 0x2C (capsule catcher) always: the
   game's own enemies do attack such helpers. A body would need a ContentID of that type, a content info record, a stimulus that follows it, and its damage sent to the player it stands for. This is the way with the least that is player 0 in it; it was
   left out because every reader of the info record would have to be checked first.

DS1 lessons that still hold: a stimulus must be removed before its body is freed; a stimulus alone was ignored until its record carried the player's id; code that turns or fires resolved "player 0" separately.

## 7. Sync design for N players

**Roles.** The host keeps the enemy table: `key -> {owner player, epoch, defeat type, condition}`. Each enemy has exactly one owner. All other players hold a mirror. Nothing in this is written as "host and guest"; with 8 players there are 7 mirrors.

**Ownership.**
- Unit: single enemy, but decided per camp while the camp is calm (phase 0), so patrols stay consistent. In a fight (phase >= 2) decide per enemy.
- Owner = a player whose machine has the enemy realized (info+0x88 != null) and awake. Prefer the current target, then the nearest.
- Hysteresis from DS1: take over when a player is within 40 m and at least 15 m nearer than the owner, hold at least 10 s, no change during a grab, takedown, catch or cutscene.
- The host assigns; each change raises the epoch; packets with an old epoch are dropped. The old owner suspends before the new one resumes. A crew that changes hands while it drives goes on driving [S].
- Nobody near: no owner, no traffic, the host's record counts. Owner lost: the host reassigns after a 1.5 s lease.
- BTs: gazers go to the player whose distance woke them. A catcher area has one owner for the whole fight (the player whose machine reported the Activate first); all others get CatcherManager_Activate for the same territory GUID and a frozen boss.
- Unique bosses (Higgs, RedSamurai, MechOctopus, Neil): owner = the player who started the mission instance; do not hand over mid-fight.

**Streams** (owner -> others, only to players within interest range):
- transform and pose 10-15 Hz, unreliable; four gauges + condition + CP phase on change, reliable.
- hits: any player -> owner, reliable, with a hit id so a resend is not applied twice.
- defeat: owner -> host -> all, reliable, final for this life. Only a host "camp reset" event clears it.

**Late join / LOD.** A player who arrives later gets the host's table for the region: defeated enemies are applied as soon as the entity is realized, living ones get their gauges. Realization is by distance to the local player, so a mirror often does not exist yet: keep the last state per key and apply on MsgEntityRestoreContentID / wake.

**Smallest set of hooks**: NpcOnMsgDamage, NpcOnDefeated, CatcherManager_Activate, Npc_ResetCore. Everything else is polling plus calls.

## 8. Pitfalls

- 0x14011ffa0 needs the container address entity+0xa0, not the entity.
- Many handlers are 5-byte `jmp` thunks in a row; hook the target, not the thunk.
- AI code runs on worker threads. Detours there: no allocation, no logs, no engine calls.
- Enemy max life depends on difficulty/level settings; send the value as a fraction of max, or force one difficulty for the session.
- A mirror that is asleep (entity bit 9) ignores messages and has no parts.
- A player whose game died keeps his place, and all he owned, until he is back: hand out by the player's state, not by whether his objects are there [S].
- Type 0 attackers on the owner trigger rewards, likes and stats for the owner. When applying a remote hit, use a non-player attacker id or the wrong player gets the credit.
- `tools/re/ds2db.py` reads component RTTI wrongly: bases ptr +0x58 (count byte +6), handlers ptr +0x68 (count byte **+7**, 16 bytes each), attributes ptr +0x60 (count u16 +10, stride 0x38), byte +8 is an order-dependency count. It printed no handlers. Not fixed in the shared tool.

## 9. How to get to enemies in a test

World: the test save, area 200, players start at (-495, 135, 278).

- **Teleport**: `0x140752560(PlayerGame*, WorldTransform*, 2, 0, 0)` through the pipe's `call`. PlayerGame = first entry of the array at [0x14623DF40]+0x40. The
  transform needs memory of the game (`call` VirtualAlloc once); keep the rotation from the player's entity +0x100. Go in steps of 40 m and aim
  about 30 m above the ground: the game puts the player down on it. One long jump ends in ground that is not loaded.
- **Bandit camp** 0f6882e7..., mod id 34be2c19035f00, middle (-1036, 497, 182), 659 m from the start. (-960, 470) is a cliff 90 m away where nobody notices the
  player: about 25 bandits are awake, good for everything that needs quiet. (-1052, 540) is inside: they attack within seconds, and who
  falls is carried to a dump and wakes there.
- **Vehicles**: the type byte of the ContentID is 14 for a truck, 13 for a bike, 16 for a coffin board (0x141f26130) [P]. The mod only follows trucks; bandits on
  bikes were never met. Two games name a vehicle by its locator GUID (+0x720), or by its ContentID when it has none and is not a player's (+0x498 is 1 or 2).
- **The camp's vehicle** ContentID 0xe001a0000000251 starts at (-1048, 696, 130) with a crew of three and drives past (-1034, 650) and (-1065, 592).
- **Ghost mech camps**: a camp's locator names a BooleanFact "suspend", which is 1 in the test save: the mechs are there and sleep whatever one does. Set to 0 on the host with
  `campaign fact global <guid> bool 0` they are up in both games within 2 s, and 1 sends them to sleep. LIVE. (-1086, 1319, 138) de2b6c75372c4c869f975402260b01dd,
  (451, 825, 158) f84a3111c4e34573b0674f3808c927b3, (-690, 984, 137) 3851a11a1055449fbc15740607c1eedd, (-867, 2163, 166) 5b515a35c95949eb812b409bc6c75e61.
  A camp with one Deng (big, 40000 life) and four soldiers: (1546, 1102, 148) c8abd344a2d449d28d3cd5d47cc4c96b, good to start from (1330, 1130, 150). LIVE.
  A dead mech is put away by the game: Deng sleeps 5.4 s after his death, a soldier after 12 s, and only the weapon is left to see. LIVE.
  From the game's files, never seen awake: bikes at (1370, 1171, 158) 9901b9d08f8f4b468910821b41d916cd (set to 0, no bike was up within 250 m after 6 s) and (3282, 1211, 167) d09ed990330248faa307eefab32d7e6b; dogs at (1152, -3392, 108)
  44c6f57043e44e26b5503be244f065ce and (1651, -2581, 160) 66e230eaf48c487a8e8601930a10e20d. On the way there from the bikes in steps of 40 m both players died; why was not looked for.
- **Any kind by hand**: `tests/live/npcs.py` makes one from its SpawnSetup (`EntitySpawnInfoFromSetup` 0x14016B4B0, `EntitySpawnStart`): mech dog, drone, mech bike, Neil, and the bosses Higgs, red samurai
  and mech octopus stand, think and take damage in the open world. LIVE (one game). The finished entity has +0x288 empty, also when info+0xC8 was written before the start. Where the game finishes one,
  `EntitySpawnBody` 0x14016D350, info+0x28 refers to the setup it came from: the only thing two games can recognise such an enemy by. One blow takes 5000 of Neil's 32000 life at most, whatever its size. Without a mission: the drone attacks (hit after 12 s), dog, samurai and Neil only stand there, the bike drives off and is gone after 9 s, a support hunter after 20 s.
- **Drones** are made by missions only: they have no place in the open world [P]. No camp has a place for reinforcements either (`RespawnPoints` is empty in all, and there is no DSEnemyRespawnLocator) [P]; an alarm brought nobody without a name [S].
- **BTs of the open world**: around station 12311 (126, 1112, 246) in the rain 31 are up, the same ones in both games. Each game moves them after its own player, and they stood 1 to 25 m apart.
  The mod therefore draws a BT where its owner has it (median 0 to 0.23 m apart); its brain goes on in every game. The list of the killed ones in the gazer manager has entries of 0x14 bytes: GUID, then a float time.
- **Boss areas** (catcher territories, listed by 'enemies territories' within a few hundred metres only): 8071ed107de76 at (-776, 1035, 128), good to start from (-690, 960, 143);
  455703c85a4f5a about 200 m from (-868, 1121) and from (-960, 1200); 3f6b6a93bac60c about 290 m from (239, 814). `CatcherManager_Activate` called from outside starts them in both games:
  tar, rain and boss (lion, 80000 life) after 3 s; he walks to the player and kills him within a minute. The dead player's "Repatriate" is a hold of the pad's x.
- **Camps in general**: both managers' +0x128 count / +0x130 array of infos, position at info +0x10.
- **Camera**: World +0xa0 (3 doubles, then 9 floats, forward = floats 3 to 5); turn it with the pad's right stick until it points at the target.
- **Shooting**: hold LT for more than a second before RT, and never let a pad command run out in between, or the weapon goes down.

## 10. Open questions as live probes

2. **BT freeze.** Post MsgDSAISuspend to a gazer (a catcher has a DSAIIndividual, seen live).
3. **Remote target.** On the owner create a decoy stimulus 10 m beside a calm bandit; log DSAIIndividual_OnGetAimTarget. Target id = our id: option 2 or 3 is feasible. Never: stay with option 1.
4. **Second player id.** AssignContentId type 0 for a dummy body, stimulus with that id, count calls of GetContentInfo with nonzero slot and their threads. Decides whether option 3 is affordable.
5. **Seats.** Find what puts an NPC into a seat, so that a copy can sit down by itself.
7. **Camp reset.** Log Npc_ResetCore (arguments and caller) during rest, sleep and mission change.
