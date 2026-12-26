# Bodies and animation (DS2.exe build 23923251, image base 0x140000000)

Drawing the other players as real characters with real animation. Labels: PROVEN (read in the code or parsed from the data), LIKELY, GUESS.
Everything here is static analysis; nothing has run in the game yet. Entity basics (transforms, GUIDs, removal) are in `player-entity.md`.

## 1. What to build on

- **Every main human uses the same 80-joint skeleton.** The player, Tomorrow, Fragile, Rainy, Tarman, Die-Hardman and the porters have the same
  joints, order, parents and `SkeletonLayoutHash` **0x449C2F83** (player, Tomorrow, Fragile, Sam's and the porter's actors compared joint by joint;
  the others by hash). A pose taken from Sam fits any of them index by index. No name mapping, unlike DS1. PROVEN
- **Cutscene actors are passive bodies.** Their EntityResource has only a skinned model, art parts, external animation, foot placement, LOD and
  stencil components: no AI, mover, controller or player component. PROVEN from data
- **Tomorrow in the porter suit is found**: EntityResource `aeec4a27-6e4c-7e48-96f3-f1a4275da35b`, reached from root `30527b0a-d974-1a45-b4ca-85785823abbe`. PROVEN
- The engine has direct calls for each step: load by UUID, create an entity from a resource, add a capsule, show or hide a part.
- One animation function per skinned model per update (0x14027D670) is enough to read Sam's pose and to write the others'.

## 2. The bodies

`python tools/re/ds2_archive.py bodies` checks this table against the installed game (all five pass). Run it after every game update.

| Name | Root UUID (group) | EntityResource UUID (group/index) | Children[n] | Parts (hidden) | Closure |
|---|---|---|---|---|---|
| **Tomorrow, porter suit** | 30527b0a-d974-1a45-b4ca-85785823abbe (1132) | **aeec4a27-6e4c-7e48-96f3-f1a4275da35b** (1132/1071) | 2 | 29 (10) | 338 groups, 25 MB |
| **Sam, porter suit** | 130f2b85-09d9-dc4a-9696-83e765cf4689 (2532) | **da8898ed-bc1c-1848-a2f7-d78d16ebc156** (10821/9) | 12 | 20 (0) | 16 MB |
| Sam, casual clothes | 09d714b0-7e03-9948-b3fe-6c8e02d19df4 (699) | 8cdbcb45-2985-fe42-86d6-5998c0554d6a (1046/13) | 4 | 23 (1) | 13 MB |
| Fragile | b31b142c-c428-4a4e-87f7-a46cd6e6147f (9721) | 63f4eaf1-2704-8244-a625-6861e63f1359 (10832/7) | 3 | 27 | 10 MB |
| Generic porter | fa24f251-524e-bf43-bf0d-bebe8245f3b9 (23599) | b2369a61-1dc8-5d47-903c-370b0c4599c2 (53283/104) | 1 | 61 (30) | 5 MB |

Closure = core data of the group and everything it pulls in. Textures and meshes stream on top of that. Fragile's outfit was not identified
(her face data stops the reader). The porter has 61 parts with 30 hidden, so it is probably a mix-and-match set (LIKELY).

### Tomorrow, porter suit (group 1132, `l600_nr3/package.00.00.core`)

The identification: all her parts use textures named `tmr_*_epi_v00` ("epi" = epilogue): body, boots, gloves, innr, upch, gpch, cant, munt, hood.
The group is the epilogue sequence and no other group has those textures. PROVEN

- SpawnSetup `12a659a4-b799-984c-8665-15fbd77b8db0` (1132/3029). Skeleton `c96eee61-9718-9849-a8e4-fc6a7bd4192c` (28950/0).
- **Hood**: hood down is the default. Part `63374d43-3f95-2f46-b806-398e5073eac8` (hood down, 1132/1512) is shown; part
  `9255213b-8597-ff4f-9d99-9435a5eac96d` (hood up, 1132/1385) has `IsHideAndDisableDefault`. Swap them with EnableModelPart (section 6). PROVEN
- Also hidden by default: canteen, gloves, chest pouches and some mounts. Whether bare hands look right is probe 5.
- Extra actors in the same group follow her skeleton through `CoverModelFromArtPartsToArtPartsComponentResource` (source skeleton c96eee61):
  loose hair `213d4f43-c118-ed46-8f2e-bb755ea75457` (204 joints) and necklace `899c1804-e6d1-ba4f-af28-6d8961bb0b33` (57 joints). The body has its own hair
  part (`tmr_hair_epi`), so the first version does not need them. Cigarette 9d6eef36-..., photo 96ab6d17-... are props.
- Her ordinary dress: 829/31726, 1715/230, 553/509 (`tmr_drss_*`). Do not use.

### Sam

- The **player's own body** uses skeleton `4706daa3-f71e-3b45-a045-eca82a0d5709` (73921/0). Sam's and the porter's actors use the very same object, so bone
  lengths match exactly. PROVEN
- The porter-suit actor has one extra component, `DSPlayerTakeOverStateComponentResource`. Its init (0x140DEDB90) copies the state of the
  **local** Sam (art parts variation, grey hair, a gear value) onto the body once. Harmless, but the look comes from the viewer's Sam, not the sender's.
- Outfits are art-parts variations. `DSPlayerBodyVariant` roots (group: `EDSPlayerModelType`): 88f7e83f-1950-0542-a629-ecc01a994707 (39986: suit),
  25c22195-c31e-4640-9459-d0f4e94bf53c (58944: suit), 84b2d269-93df-4a42-91cc-fc94905c23d3 (50108: porter), c0ad4372-a407-8c4e-85d3-7c7c96f44255 (40439: private room),
  da2f6dcf-09d8-8442-8550-4f1d4ba5de19 (65638: skeleton only), 78252543-4856-d340-8109-425aeba43bda and d108234f-5ef4-5e49-941d-1f49c1cec6c2 (34855, 43774: naked),
  de3e3ed6-097b-1d48-9dfd-38ff6f70da77 (67637: jacket), 391bcdf4-8238-7840-8ce0-d974bc8f82d1 (5491: body bag).
- 0x140B468E0(entity, ArtPartsVariationResource*) applies a variation to any entity. The take-over component uses it on an actor. PROVEN call, effect LIKELY.

### Proportions (bind pose, metres)

| | hips height | thigh + shin | upper arm + forearm |
|---|---|---|---|
| Sam | 1.000 | 0.838 | 0.475 |
| Tomorrow | 0.996 | 0.802 (0.957 of Sam) | 0.554 |
| Fragile | 0.945 | 0.797 (0.951 of Sam) | 0.518 |

Bind rotations differ by up to 11 degrees at Tomorrow's shoulder and arm and 24 at the thumbs. Copying Sam's local rotations is a good start;
the exact form is `q = bindBody * inverse(bindSam) * qSam` per joint (probe 4 chooses).

### What is not usable

- There is no "remote player" character type. `DSEchoComponent` and the hologram devices are holograms; ruled out by the user.
- `DSCopyPoseComponent` copies the current pose of another entity's model (its handler 0x14037F840 answers MsgGetAnimatedPose). One resource uses it. It copies raw
  local joints, bone lengths included, and needs a live source entity, so it cannot take a network pose. It is the proof of the layout below.

## 3. The archive (`tools/re/ds2_archive.py`)

`LocalCacheWinGame/package/`: `streaming_graph.core` (index, not packed), `streaming_links.stream` (references), `*.core` (objects, DSAR + LZ4).

- **Type id** = first 8 bytes of MurmurHash3_x64_128, seed 0x2A, of `"00000001_" + type name`. All 4,764 types resolve. PROVEN
- **Group** = the unit of loading (79,323 of them): a list of file spans, a list of types, a list of subgroups, a slice of the link stream and some
  root UUIDs (50,517 in all). Only roots can be asked for by UUID. Loading a group loads its subgroups.
- **Objects** follow each other in type-table order with no header. Each starts with its UUID, then fields in the order of the engine's own unstable
  quicksort by offset, then get/set properties by name, then a type-specific binary tail.
- **References**: one "present" byte in the object; the target is in the link stream as varints (0x40 on the first byte = other group: subgroup index, then
  object index). `UUIDRef` keeps the UUID in the object. `StreamingRef` gives group id and object index.
- Checked: the graph parses to the end; 381 of 400 random small groups parse to the exact byte. The rest contain Havok shapes. The tail of
  `FacialRigSettingWithLODResource` is unknown too; it stops the reader inside some face groups.

UUID text is little-endian for the first three fields (`uuid.UUID(bytes_le=...)`), the same as GGUUID in memory. In the mod keep the 16 raw bytes.

## 4. Loading a body at run time

**StreamingManager\*** is the global **0x146266938** (class vtable 0x143453158, created in 0x140693650). A reference (`Ref`) is one pointer to a 16-byte box
`{proxy*, u64 state}`; the proxy has GUID +0x10, object +0x20. This is the engine's own sequence (call sites 0x140977649 to 0x14097767E), PROVEN:

| Step | Call | Notes |
|---|---|---|
| 1 | mgr vt+0x10 (0x1426D9AD0) `Register(mgr, Ref* ref, String* path, GGUUID* guid)` | `ref` starts as a null pointer. In a packed game the path is the empty String object at 0x14607AFD0 |
| 2 | optional: mgr vt+0x30 (0x1426D9FE0) `Subscribe(mgr, Ref*, u8 tag, IStreamingRefCallback*, void* user)` | not needed: poll |
| 3 | mgr vt+0x40 (0x1426DADA0) `Load(mgr, Ref*, char priority)` | **0 means unload.** The game passes 7 most often, then 9, 8, 5 |
| 4 | poll: loaded when `(int8)(box[1] >> 52) < 0` and `proxy+0x20 != 0` | the same test the engine uses everywhere |
| release | 0x1426E7560 `(any, Ref*)` | unload, unsubscribe, unregister |

`mgr+0x578` is the ObjectStreamingSystem (vtable 0x1434532A0). Its vt+0x50 (0x1426F6E10) `(sys, GGUUID*)` says whether a UUID is a root: call it before
step 1 and refuse the body when it is not. PROVEN

Locks are internal (16 by GUID hash, mgr+0x570, mgr+0x590), so any thread may call. Use the game thread anyway.

**From the root to the EntityResource.** An actor is not a root, but all five have the same path of plain references. PROVEN for all five:

```
ObjectCollection: count i32 +0x38, T** +0x40          any index: its init (0x142078490) builds a sorted list
 -> the EntityPlaceHolder (index 0 in the file)
 -> EntityPlaceHolder.EntityResource                  +0x60
 -> EntityResource.EntityComponentResources           +0x48 [0]
 -> SequenceNetworkComponentResource.SequenceNetwork  +0x20
 -> SequenceNetworkResource.EntityVariables           +0x40 [0]
 -> SequenceOriginLocatorVariable.Children            +0x20 [n of the table]
 -> SpawnSetupSequenceEntityVariable.SpawnSetup       +0x68
 -> SpawnSetup.EntityResource                         +0x28
```

The other arrays are `{i32 count, i32 capacity, T* data}`. In the mod do not trust `[0]` or `[n]`: search every array, and accept only the object whose UUID
(+0x10) is the EntityResource UUID of the table. Check every type through its vtable and every pointer before reading.

**Keep the Ref for as long as a body from it exists.** The entity holds its resource, but the group's meshes and textures belong to the group (LIKELY).
Hold one Ref per kind of body, not per player.

## 5. Creating the body

`CreateEntity` 0x140169E60 or `EntitySpawnInfoCtor` + `EntitySpawnStart` with our own GUID: see `player-entity.md` section 4. Afterwards:

1. **Refuse** the entity if FindComponent finds a player, AI or controller component. Same guard as in DS1.
2. **Raise the update rate**: `SetUpdateFrequency` 0x140131890 `(Entity*, u8)`. Values: 0 7.5 Hz, 1 15 Hz, 2 30 Hz, 3 60 Hz, 4 120 Hz, 5 144 Hz, 6 240 Hz.
   **Actors start at 1 (15 Hz)**, which would look like a slide show. Use 6: the cost is 80 joints. The value is at entity+0x22C. PROVEN
3. `MaxUpdateDistance` of the actors is FLT_MAX, so distance alone does not stop them. Sleep still does: wake with 0x1401312B0. PROVEN data, LIKELY effect
4. Add the capsule (section 7).

## 6. SkinnedModel and the pose

`entity+0xC8` is the SkinnedModel (vtable 0x14312F898, size 0x3E0). PROVEN by DSCopyPoseComponent.

| SkinnedModel | Content |
|---|---|
| +0x48 | Entity* |
| +0x58 / +0x60 | part count / parts, 0x140 each: resource GUID +0xD0, joint +0x130, flags +0x138 |
| +0x88 | flags: 4 inside the update, 5 animation wanted |
| +0xD0 | **Pose[2]**, 0xB0 each |
| +0x230 | **index of the current pose** (0 or 1) |
| +0x240 / +0x2F0 | blend pose / its weight (blending out of a sequence) |
| +0x300 / +0x328 / +0x358 | model bounds / bone boxes / bone box count |
| +0x370 / +0x374 | time factor / time left for it |

| Pose | Content |
|---|---|
| +0x00 / +0x10 | root motion of this update: vector / quaternion |
| +0x20 | Skeleton* (joint count +0x30, joints +0x38, bind pose array +0x20, layout hash +0x80) |
| +0x28 | state: 1 started, **3 model matrices done** |
| +0x30 / +0x38 | begin / end of the **local joints**, 0x30 each: rotation xyzw, translation xyz (w ignored), scale |
| +0x40 / +0x48 | begin / end of the model matrices, 0x30 each (3 rows of 4). Get them through 0x14027ADB0(pose) |
| +0x98 / +0xA0 | begin / end of the float animation channels |

One update, PROVEN (`MsgEntityUpdate` handler 0x14028A5A0):

```
index ^= 1; clear root motion; local joint 0 = identity
Animate 0x14027D670(SkinnedModel*, float dt)
    MsgGetAnimatedPose -> MsgPostAnimationUpdate -> MsgModifyGameRigPose -> MsgPreModifyAnimatedPose -> MsgModifyAnimatedPose
    blend out of a sequence; copy the result into Pose[index] (0x140224D70)
    ModelMatrices 0x142680720(pose, 0, jointCount); state = 3
    if (+0x358) Bounds 0x142680250(pose, model+0x328, model+0x300)
MsgPostSkinnedModelUpdate                      attached things (hair, bags, cloth) read the pose here
```

`ForceUpdate` 0x14027EC80 `(SkinnedModel*, bool)` (vtable slot 13) does the same outside the update; it ends in 0x14027E350.
If nothing answers MsgGetAnimatedPose the model keeps its previous pose, which is what an actor without a sequence does (LIKELY).

There is **no lock around the pose flip**, unlike DS1. Reading another entity's pose from elsewhere can catch a half-written one.

### Observe, apply, suppress

**One detour: Animate 0x14027D670, work after the original returns.** It runs on the thread that updates that entity, so each side touches only its own
model.

- **Observe**: `this == localPlayerEntity+0xC8`: copy the 80 local joints of Pose[index] into a sequence-locked buffer. The network thread reads that.
- **Apply**: `this` belongs to one of our bodies (look it up in a small table by pointer): write the interpolated local joints into Pose[index], call
  ModelMatrices(pose, 0, 80), set state 3, call Bounds when +0x358 is not 0. It comes before MsgPostSkinnedModelUpdate, so attached parts follow.
- **Suppress**: nothing else writes the pose of an actor without a sequence. Foot placement answers a Modify message inside Animate, so our later write
  wins. Never bind the body to a sequence. Neutralise the blend by checking that +0x2F0 is 0.

What to write per joint, as in DS1: rotation from the wire; translation and scale from the body's **own** bind pose (Skeleton+0x20), except joint 0 (Sam's)
and joint 1, the hips (Sam's, translation times the leg ratio 0.957 for Tomorrow, 0.951 for Fragile, 1 for Sam). Read the bind pose from the skeleton resource,
not from the first pose seen: DS1 latched a moving pose once and got wrong legs.

**Parts**: `EnableModelPart` 0x14022D8A0 `(Model*, ModelPartResource*, bool)`, matched by the part's UUID. Hood up = enable 9255213b, disable 63374d43. PROVEN

Joint order: 0 root, 1 hips, 2-5 spine, 6-9 right arm, 10-26 right fingers, 30-31 neck, 32 head, 36-39 left arm, 40-56 left fingers, 63-66 right leg,
68-71 left leg. The other 21 (27-29, 33-35, 57-62, 67, 72-79, `MTP_*`) are attachment points. Those of the hands (27-29, 57-59) are sent when they leave the bind pose, with their place; the others stay at rest.

The face is a second skeleton (299 joints for Tomorrow) on a child entity. The first version leaves it neutral.

## 7. Being solid

DS2 makes this easier than DS1: the capsule is described by a resource and the engine has a public "add component" function.

- `Entity::CreateComponent` 0x14013A720 `(Entity*, EntityComponentResource*, bool replaceExisting)` returns the component; 0 when the entity is being
  removed. PROVEN
- The game ships exactly one `CapsuleComponentResource` (RTTI 0x144201E90, size 0x70): the player's, `7bd1682d-7a8d-2a42-b024-ee3c7c89927a` in the player group 31126.
  Always loaded with the player (LIKELY). Fields: mover resource +0x20, layer +0x28, max slope +0x2C, volumes +0x40, default volume +0x50. Its layer is 8.
- Layers: 1 static, 3 dynamic, 6 ragdoll, **8 Player, 9 AI or Remote Player, 10 Humanoid blocker**, 11 Player blocker. PROVEN (table at 0x14420E110).
- Plan: one private copy of the player's resource with **layer 10**, our own UUID and a reference count that never reaches zero; `CreateComponent(body, copy, false)`.
  Init 0x1402FCE10 reads mover, layer and slope from the resource and builds the mover (0x1402FD100). It picks the rigid body mover for an entity without a player
  controller (LIKELY: flag at component+0xB0).
- Follow the body: component+0x60 is the mover: vt+0x48 `SetTransform(mover, WorldTransform*, 0, 0)`, vt+0x100 `SetVelocity(mover, vec4*)`. The component's own
  teleport handler 0x140308760 makes the same two calls. PROVEN. Do both every tick after moving the body, velocity zero, or it falls.
- DS1 lesson: a 1.65 m capsule offers "climb"; a taller one (4 m) does not.

## 8. With N players

- **Owner**: each player owns their pose, transform, chosen body and part state. Nobody else writes them. The host only forwards.
- **Identity**: body kind = a short name from section 2 (`tomorrow_porter`), never a pointer or an index. Body entity GUID = hash(session, slot, spawn counter).
  Pose packets carry slot, spawn counter, sender time and sequence number.
- **Order**: slot 0 Sam, slot 1 Tomorrow in the porter suit; then Fragile and the porter; free choice in the launcher. Several players may choose the same body: one
  Ref, several entities.
- **Every sender is a Sam underneath**, so all wire poses are in Sam's skeleton. The receiver retargets to the body it draws, so changing body needs no new format.
- **Bandwidth**: 59 joints x 6 bytes (smallest three) + root and hips = about 400 bytes; 30 Hz = 12 KB/s per player. With 8 players and a host that relays
  everything it uploads 7 x 7 streams = 590 KB/s (4.7 Mbit/s). So lower the rate with distance per receiver, or send poses directly between players.
- **Failure is per body.** If one kind cannot be loaded, use Sam's body for that player and report it; never stop the others.
- Do not index anything by "the partner". DS1's single partner slot is why only two of eight players were in sync.

## 9. Pitfalls

- Load priority 0 is **unload** here.
- The root is a whole cutscene: placeholders, cubemap, render and fog zones. Loading makes the objects exist; it should not place them in the world
  (LIKELY: that is ObjectActivationManager's job, 0x146266940). Probe 1.
- The game itself loads and unloads group 1132 around the epilogue. The Ref keeps our copy; do not assume we are the only user.
- Never call the spawn or load functions from inside Animate: entity updates may run on worker threads (LIKELY). Queue it for the game thread.
- Remove bodies before a load, fast travel, return to the title, and before saving starts, unless probe 6 shows they stay out of the save.
- Do not write a pose when joint count or layout hash is not 80 / 0x449C2F83.

## 10. Live probes, most important first

1. **Load** root 30527b0a with priority 7 in the open world. Log the time until loaded, memory, and whether fog, light or the scene changes.
   No change: the approach stands. Change: fog/render zones register on load; then look for the group's smaller parents or clear those objects first.
2. **Walk** the path of section 4 and log type and UUID at each step. Reaching aeec4a27-... confirms every offset; a wrong type at a step tells which one is off.
3. **Spawn** her 2 m in front of Sam. Log components, entity+0x98 flags, +0x22C, thread id of Animate for her and for Sam, and calls per second.
   Different thread ids: updates run in jobs, keep the sequence lock. Calls stop when Sam looks away: force a wake or ForceUpdate.
4. **Echo**: write Sam's pose of 1 second ago into her. Compare shoulders and hands with and without the bind rotation correction. Feet slide or sink:
   adjust the leg ratio.
5. **Parts**: look at her from all sides. Bare hands or missing pieces: enable the hidden glove part (1132/35); check the hood swap.
6. **Save** with a body present, then load. A second body or an error: entities persist, so remove them before saving.
7. **Capsule**: walk into her. Log the mover's vtable (0x1434189F8 rigid body, 0x1434185F8 proxy). Sam stops: done. She falls or drifts: set transform and velocity
   later in the frame.
8. **Seven bodies** at once (2 Sam, 2 Tomorrow, Fragile, 2 porters): frame time, memory, and removal of all in one tick.
9. **Take-over component** on Sam's body: change the local outfit, spawn again. Wrong look for remote players: apply the variation with 0x140B468E0, or
   skip that component.
