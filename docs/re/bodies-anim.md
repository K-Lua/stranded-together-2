# Bodies and animation (DS2.exe build 23923251, image base 0x140000000)

Drawing the other players as real characters with real animation. Labels: PROVEN (read in the code or parsed from the data), LIKELY, GUESS.
LIVE = seen in a run of the game. Entity basics (transforms, GUIDs, removal) are in `player-entity.md`.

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

`native/mod/characters.hpp` is the list with keys and names, `kSources` in `players_bodies.cpp` has the two UUIDs of each: a root the game can load and the
character's EntityResource, which comes with it. The order in both must be the same (checked when compiling). `python tools/re/ds2_archive.py bodies` checks all of them against the installed game. Run it after every game
update. All of these were loaded and looked at from the front and the side, standing and running,
and once more from the front and from behind with everything Sam can carry. LIVE

| Key | Name | EntityResource (group/index) | MB of core data it pulls in |
|---|---|---|---|
| `sam` | Sam | 10821/9 | 16 |
| `tomorrow` | Tomorrow | 1132/1071 | 25 |
| `fragile` | Fragile | 10832/7 | 10 |
| `sam_casual` | Sam, casual | 2532/880 | 16 |
| `porter` | Porter | 53283/104 | 5 |
| `sam_home` | Sam, at home | 8453/360 | 19 |
| `sam_jacket` | Sam, jacket | 3747/6 | 42 |
| `sam_coat` | Sam, long coat | 6745/619 | 10 |
| `sam_bridges` | Sam, Bridges | 15951/0 | 4 |
| `tomorrow_dress` | Tomorrow, dress | 2764/6 | 41 |
| `tomorrow_jacket` | Tomorrow, jacket | 10104/7 | 11 |
| `fragile_suit` | Fragile, suit | 2488/7 | 15 |
| `fragile_coat` | Fragile, coat | 1502/1320 | 21 |
| `fragile_jacket` | Fragile, jacket | 11837/48 | 14 |
| `rainy` | Rainy | 10822/159 | 15 |
| `rainy_raincoat` | Rainy, raincoat | 4585/6 | 12 |
| `rainy_jacket` | Rainy, jacket | 10841/6 | 15 |
| `tarman` | Tarman | 5769/6 | 13 |
| `tarman_jacket` | Tarman, jacket | 2759/348 | 39 |
| `die_hardman` | Die-Hardman | 1297/873 | 39 |
| `die_hardman_jacket` | Die-Hardman, jacket | 2756/67 | 39 |
| `deadman` | Deadman | 898/6 | 29 |
| `deadman_coat` | Deadman, lab coat | 2404/256 | 29 |
| `heartman` | Heartman | 3741/8 | 20 |
| `heartman_jacket` | Heartman, jacket | 2757/322 | 39 |
| `doctor` | The Doctor | 9269/209 | 9 |
| `lockne` | Lockne | 2782/8 | 52 |
| `charlie` | Charlie | 9777/226 | 1 |
| `president` | The President | 6890/59 | 15 |
| `neil` | Neil | 5278/7 | 13 |
| `neil_suit` | Neil, suit | 12466/151 | 16 |
| `lucy` | Lucy | 12465/119 | 23 |
| `amelie` | Amelie | 14558/637 | 17 |
| `higgs` | Higgs | 45/799 | 49 |
| `higgs_armor` | Higgs, armor | 829/23344 | 91 |
| `adventurer` | The Adventurer | 17211/8 | 5 |
| `pizza_chef` | The Pizza Chef | 1050/5407 | 21 |
| `official` | Government official | 2090/609 | 37 |
| `bridges_guard` | Bridges guard | 1786/314 | 42 |
| `bandit` | Bandit | 1468/634 | 6 |
| `skeleton` | Skeleton soldier | 14033/6 | 5 |
| `ghost_mech` | Ghost mech | 5432/7 | 13 |
| `ghost_mech_robe` | Ghost mech, robe | 30/6 | 50 |

Textures and meshes stream on top of the core data. Measured in the world: 33 to 330 ms from asking to standing there, 30 to 300 MB more private memory for
the first body of a kind, next to nothing for the second one. LIVE

Who is **not** in the list, out of 205 human actors in the data:

| Who | Why not |
|---|---|
| Everybody in the shelters and distribution centres (45 actors such as 477/8893, 1382/3083, 1944/2577), Fragile 1027/140, the Doctor 1373/1164, the President 3564/17 | only made as holograms: dark, with stripes across body and face. LIVE |
| Sam 993/1058, Higgs 978/2050 and 31127/3130, Sam 1046/13, Die-Hardman 903/4200 and 6916/205 | naked, bare-chested or in a skin of tar. LIVE |
| 2637/1841, 2754/*, 8057/2, 8059/2, Lucy 1771/4140, Tomorrow 1502/3249 and 1908/7, Neil 484/281 | bodies of tar. LIVE |
| President 1743/7017, Sam 1050/1529 and 10797/6, 843/8154, 2774/1159 | without a head, or only pieces. LIVE |
| Red Samurai 1649/7, 44/23883 | 2.5 m tall: no vehicle, ladder or terminal fits him |
| Dollman 1431/683 | 0.4 m tall. On Sam's hip he is already |
| Children (skeletons 37c7349a and a3c5799b) | never |
| Woman 1221/432 | a stand-in without finished clothes. LIVE |
| Lucy 12486/4 | gives away a scene |
| The other outfits of Tomorrow and Fragile | dirty or bloody versions of those above |

20 actors have the 80 joints but another layout (0x8978DD61, 0x8E1EA9A8): puppets and machines without a human's proportions. The faces of guests are a second
skeleton on a body from the list of holograms.

### Tomorrow, porter suit (group 1132, `l600_nr3/package.00.00.core`)

The identification: all her parts use textures named `tmr_*_epi_v00` ("epi" = epilogue): body, boots, gloves, innr, upch, gpch, cant, munt, hood.
The group is the epilogue sequence and no other group has those textures. PROVEN

- SpawnSetup `12a659a4-b799-984c-8665-15fbd77b8db0` (1132/3029). Skeleton `c96eee61-9718-9849-a8e4-fc6a7bd4192c` (28950/0).
- **Hood**: hood down is the default. Part `63374d43-3f95-2f46-b806-398e5073eac8` (hood down, 1132/1512) is shown; part
  `9255213b-8597-ff4f-9d99-9435a5eac96d` (hood up, 1132/1385) has `IsHideAndDisableDefault`. Swap them with EnableModelPart (section 6). PROVEN
- Also hidden by default: canteen, gloves, leg pouches and some mounts. The mod shows the gloves (`bodies-gear.md` section 7).
- Extra actors in the same group follow her skeleton through `CoverModelFromArtPartsToArtPartsComponentResource` (source skeleton c96eee61):
  loose hair `213d4f43-c118-ed46-8f2e-bb755ea75457` (204 joints) and necklace `899c1804-e6d1-ba4f-af28-6d8961bb0b33` (57 joints). The body has its own hair
  part (`tmr_hair_epi`), so the first version does not need them. Cigarette 9d6eef36-..., photo 96ab6d17-... are props.
- Her dress and jacket: 2764/6, 10104/7, 552/18835, 829/31726. 1715/230, 553/509 and 981/4053 are dirty versions.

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

| Skeleton | hips height | thigh + shin | upper arm + forearm | head joint |
|---|---|---|---|---|
| Sam 4706daa3 | 1.000 | 0.837 | 0.526 | 1.600 |
| Tomorrow c96eee61 | 0.996 | 0.802 | 0.554 | 1.573 |
| Fragile a1760f1d | 0.945 | 0.797 | 0.518 | 1.509 |
| Rainy 6bb81f65 | 0.904 | 0.770 | | 1.480 |
| Tarman 68b6b6e4 | 0.945 | 0.790 | | 1.509 |
| Die-Hardman 4e7c3a1c | 1.020 | 0.880 | | 1.676 |
| Deadman df4d56f2 | 1.000 | 0.790 | | 1.584 |
| Heartman 7b7ae097 | 1.070 | 0.890 | | 1.716 |
| Doctor 260a71d6 | 0.980 | 0.848 | | 1.520 |
| Lockne 43725a54 | 0.995 | 0.847 | | 1.578 |
| President 88b318bf | 1.053 | 0.894 | | 1.680 |
| Neil c4e6dbc1 | 0.980 | 0.804 | | 1.624 |
| Lucy c3b86efd | 0.989 | 0.845 | | 1.601 |
| Amelie 5c8a0dc6 | 0.975 | 0.822 | | 1.578 |
| Higgs 909f6dfb | 1.060 | 0.890 | | 1.698 |
| Pizza Chef a0968402 | 0.862 | 0.700 | | 1.462 |
| Ghost mech 60e86396 | 1.134 | 0.977 | | 1.848 |

All others in the list have Sam's own skeleton.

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

**From the root to the EntityResource.** `FindObjectByUUID` 0x1426DB800 `(any, GGUUID*)` finds the EntityResource by its own UUID as soon as the root is loaded. No
walk through the cutscene is needed. LIVE for all characters of section 2.

**A copy without a life of its own.** Some characters exist only as people of the world, with AI, voice and controllers. The mod then makes a description of its
own that names only what draws: SkinnedModelResource, ArtPartsDataResource, ArtPartsVariationResource, StencilBufferComponentResource,
ExternalAnimationComponentResource, FootPlacementComponentResource, LodDistanceOverrideComponentResource and DSPlayerTakeOverStateComponentResource. Its methods
are those of a plain EntityResource. Rainy, Tarman, Heartman, Neil, Charlie, the President, Fragile's suit, the skeleton
soldier and the ghost mech are made this way. LIVE

**Keep the Ref for as long as a body from it exists.** The entity holds its resource, but the group's meshes and textures belong to the group (LIKELY).
Hold one Ref per kind of body, not per player.

**One that takes over a minute to load** counts as failed, so its player is drawn as Sam, until it is there after all; every two minutes it is released and asked for anew (`players::Slow`). Not seen live.

**Giving a character back.** A minute after the last use (`players::Unused`), and only while the world is there and none of the entities made from it is left: every identity that was made is
kept until the engine no longer finds it. A character that is wanted again is loaded again (0.1 to 0.8 s). A description of our own holds pointers into the old group, so each load makes a new
one, with an identity of its own. LIVE, with eight players and 21 characters: 100 to 400 MB more for seven of them, and nothing of it left a minute after they became Sam again.

## 5. Creating the body

`CreateEntity` 0x140169E60 or `EntitySpawnInfoCtor` + `EntitySpawnStart` with our own GUID: see `player-entity.md` section 4. Afterwards:

1. **Refuse** the entity if FindComponent finds a player, AI or controller component. Same guard as in DS1.
2. **Raise the update rate**: `SetUpdateFrequency` 0x140131890 `(Entity*, u8)`. Values: 0 7.5 Hz, 1 15 Hz, 2 30 Hz, 3 60 Hz, 4 120 Hz, 5 144 Hz, 6 240 Hz.
   **Actors start at 1 (15 Hz)**, which would look like a slide show. Use 6: the cost is 80 joints. The value is at entity+0x22C. PROVEN
3. `MaxUpdateDistance` of the actors is FLT_MAX, so distance alone does not stop them. Sleep still does: wake with 0x1401312B0. PROVEN data, LIKELY effect
4. Add the capsule (section 7).
5. **A new body is drawn with its arms spread** before anything can be written into it. So it is made 30 m below its place, gets the friend's pose there and is brought up in the
   same update. Waiting for its first animation down there does not do, out of sight it is never animated. Nor does hiding it: its face and the gear on it are entities of their own and would be
   seen without it. The face is drawn one update before the body even so, and stays hidden until the body was animated twice; the gear is made after six times (or 500 ms). LIVE

**A body let go while it is being made** still comes, also when the world has gone dark and come back meanwhile, and then stands there for good. It is kept on a list and looked for by its identity,
whatever the world's count; the spawn info is only released in the world it was made in. LIVE: 30 times made and let go within 50 ms of the dark, nine came late, all nine were taken out.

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

What to write per joint (`pose::Fit`): the rotation from the wire; translation and scale from the body's **own** bind pose (Skeleton+0x20), except joint 0 (Sam's). Then:

- **Hips**: standing, the height above the sole of the foot times the ratio of the legs, so every body stands on the ground with its own ankles. Sitting and lying,
  the hips are where Sam's are: the seat and the ground are at his height. Between 0.55 and 0.9 of his leg length one goes over into the other.
- **Feet**: thigh and shin are turned so that the foot is where Sam's foot is, seen from the hips' height.
- **Hands**: the same for the arms, but only for hands above the hips: what is held, a handle or a rung is where Sam's hand is. Hanging arms keep their own length.

A body with Sam's proportions takes the plain copy. `tests/pose_tests.cpp` checks feet and hands.

Seen on Tomorrow: standing, walking, crouching, aiming, two cases in her hands, on the bike, in the truck, on a rope, on a ladder (feet on the rungs), wading in a river and in
the sea. LIVE. Swimming: in the lake at (985 to 1108, 655), feet at z 106.8 all the way; Tomorrow as the own body and Fragile as a friend swim at the right height, are seen through the water and mirrored in it. LIVE. The sea's floor
is 0.35 m under the surface, the rivers are 0.5 to 0.8 m deep.

**Parts**: `EnableModelPart` 0x14022D8A0 `(Model*, ModelPartResource*, bool)`, matched by the part's UUID. Hood up = enable 9255213b, disable 63374d43. PROVEN

Joint order: 0 root, 1 hips, 2-5 spine, 6-9 right arm, 10-26 right fingers, 30-31 neck, 32 head, 36-39 left arm, 40-56 left fingers, 63-66 right leg,
68-71 left leg. The other 21 (27-29, 33-35, 57-62, 67, 72-79, `MTP_*`) are attachment points. Those of the hands (27-29, 57-59) are sent when they leave the bind pose, with their place; the others stay at rest.

The face is a second skeleton (299 joints for Tomorrow) on a child entity. It blinks, looks about and speaks: senses.md, section 5.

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
- Never `Entity_RemoveComponent` a capsule that something may have touched: slot 0x1A8 of the mover (0x142482690) takes it out of the world and sets its body +0xD8 to 0 before
  the object is destroyed, and the wheels of a vehicle ask it without looking (`world.md` 5.5). Move it away and keep it.
- DS1 lesson: a 1.65 m capsule offers "climb"; a taller one (4 m) does not.

## 8. With N players

- **Owner**: each player owns their pose, transform, chosen body and part state. Nobody else writes them. The host only forwards.
- **Identity**: body kind = the key from section 2, never a pointer or an index. Body entity GUID = hash(session, slot, spawn counter).
  Pose packets carry slot, spawn counter, sender time and sequence number.
- **Choice**: free, in the launcher. Several players may choose the same body: one
  Ref, several entities.
- **Every sender is a Sam underneath**, so all wire poses are in Sam's skeleton. The receiver retargets to the body it draws, so changing body needs no new format.
- **Bandwidth**: 59 joints x 6 bytes (smallest three) + root and hips = about 400 bytes; 30 Hz = 12 KB/s per player. With 8 players and a host that relays
  everything it uploads 7 x 7 streams = 590 KB/s (4.7 Mbit/s). So lower the rate with distance per receiver, or send poses directly between players.
- **Failure is per body.** A kind that is unknown, cannot be loaded, or could not be made three times is drawn as Sam; the others go on.
- Do not index anything by "the partner". DS1's single partner slot is why only two of eight players were in sync.

## 9. Pitfalls

- Load priority 0 is **unload** here.
- The root is a whole cutscene: placeholders, cubemap, render and fog zones. Loading makes the objects exist; it should not place them in the world
  (LIKELY: that is ObjectActivationManager's job, 0x146266940).
- The game itself loads and unloads group 1132 around the epilogue. The Ref keeps our copy; do not assume we are the only user.
- Never call the spawn or load functions from inside Animate: entity updates may run on worker threads (LIKELY). Queue it for the game thread.
- Remove bodies before a load, fast travel, return to the title.
- Do not write a pose when joint count or layout hash is not 80 / 0x449C2F83.

## 10. The local player as his character

`players_self.cpp`. The game goes on with its Sam; his body is unseen and the chosen one hangs on him. With "sam" picked nothing of this runs.

- **The body is a child of Sam**, attached to his joint 0 like a piece of gear (`Entity_SetParentAndAttachToHelperByUUID`), collision off. Children are updated after
  their parent in the same frame, so it takes the pose Sam got in this update and never lags. PROVEN.
- **Sam's own skeleton gets the character's proportions** after his animation (`OwnAnimated`): gear, cargo and weapon hang on his joints and so sit right on the other
  body. The pose that is sent is read before that. An update that moves nothing leaves our joints in the pose: they are recognised and not taken for his.
- **Hiding him**: `DSPlayerModelControlComponent` (Sam+0x5720) is the game's switchboard for the parts of his body. Per part k < 0x93: i32 +0x58+8k its controller in the
  ArtParts component (-1 none), u64 +0x5A8+8k a set of reasons to hide it (37 in use, bit 63 is ours), u8 +0x2A80+k "hidden by default". A part with that byte shows as
  soon as its set differs from the default at +0x2A78, so no bit may be set there. k = 0 and the set at +0x598 are the whole entity. 0x140EC44D0 applies all of it in every
  update. Only the topmost parts are set: what hangs on them goes with them, and the hoods' own flags stay readable for the other players. PROVEN.
- His exoskeleton stays in sight on every character. For the others a player's exoskeleton is a hidden copy of Sam's suit of which only these parts are shown, moved with the joints of the body it
  hangs on (`Exoskeleton` in `players_gear.cpp`). The group they hang under, part 0x0C496803, has to be shown too (bodies-gear.md 7). LIVE. Boots and gloves are entities of their own (bodies-gear.md 7), and so are the hats and masks that a character does
  not take: these are hidden with `Entity_SetHidden` (flag bit 2), which the game's equipment code does not write. What was hidden here is remembered, and only that is shown again.
- **What a guest finds on his head** comes from the host's save. What Sam wears in the first 5 s of a world is the host's and is
  left off a chosen character until it was off for 5 s; what the guest puts on after that is his own (`players::Brought`). The time is needed: after a journey the game puts the pieces back on some frames late.
- **Close to the camera** Sam fades by `DSMeshAlphaComponent` (alpha +0x78); every piece has one that takes its parent's. The body and its head (a child of its own) get the
  same component from Sam's resource, or a head without a body stands before the camera. PROVEN.
- **Who is seen when**: scenes and private rooms show Sam (LIVE, the room entered through a shelter), and nobody else sees a body of him meanwhile. So does a body that got no pose for ten updates, and
  a character that cannot be loaded. In the Seam it is the character who swims.
- **After a join or a load** the character is loaded from the title menu on, and made as soon as Sam stands in the world, still behind the dark: state 5, no load busy, bits 24, 31 and 67 clear.
- **A guest arrives on the host's feet**, because he loads the host's save. The one with the higher number steps 1.3 to 3.4 m aside (`players_beside.hpp`), once, to a
  level place of the same height with nothing in between, rather one with room for the camera behind his right shoulder: `Script_IntersectLine` on layer 8 (Player). Layer 14 does not see the floors of houses. PROVEN.
