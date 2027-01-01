# What a remote player wears and carries (DS2.exe build 23923251, image base 0x140000000)

Backpack, Odradek, BB pod, exoskeleton, hats, weapon and cargo on the bodies of the other players. Labels: PROVEN (read in the code or parsed from
the data), LIKELY, GUESS, LIVE (seen in a run). Built as `native/mod/features/players_gear.cpp` (feature `gear`). The bodies themselves are in `bodies-anim.md`, entity basics in
`player-entity.md` section 4, cargo records in `cargo.md`. Addresses for code: `tools/re/bindings/bodies-gear.json`.

## 1. The short version

- **One rule covers everything.** A worn or carried thing is an own entity, child of Sam (or of his backpack), and its mover holds one small link:
  a helper UUID plus a matrix. Weapons, cargo, hats and the backpack all use the same link. PROVEN
- **Copy the list of Sam's children, not the game's systems.** The sender walks the children of Sam and sends per piece: EntityResource UUID, link,
  visible parts. The receiver makes a piece of the same resource and links it to the body in the same way. No player component is involved.
- **Any loaded EntityResource or ArtPartsVariation is found by UUID with one call** (0x1426DB800). They need not be roots. PROVEN
- **Everything is already in memory while a world is loaded**: the player's pieces come with his own SpawnSetup root, weapons and cargo models with the
  world group (section 2). PROVEN from the graph, moment of loading LIKELY.
- **Never spawn the original EntityResource of a piece.** It brings the player components (second backpack carrier, Odradek, BB). Spawn a private
  "passive copy": our own EntityResource that lists only the drawing components (section 5). Steps PROVEN by reading, the whole LIKELY: **probe 1**.
- **Exoskeleton and hood are not entities**, but hidden parts of Sam's body model. The boots and gloves he wears are entities without a mover (section 7).
- Attach with "remove with parent": when the body goes, its pieces go too. PROVEN

## 2. Where the pieces come from

`DSPlayerEquipmentManageComponentResource` `d2b2a4ca-5c6b-8748-a893-75937d1804e3` (group 31126, object 249) holds hard references to all pieces.
Live: DSPlayerEntity+0x5718 = component; component+0x30 = this resource. PROVEN

**Pin** (possible, the mod does not do it: it looks the UUID up before every spawn and Sam keeps the group loaded): hold our own Ref on root `bfb81022-038e-b342-85ef-e3b8bdb17e43` (the player's SpawnSetup, group 31125) as `bodies-anim.md` section 4 does for
the bodies. It is loaded with the player, so the Ref costs nothing. The player group 31126 itself has no root. PROVEN

Resource field, EntityResource UUID, mount helper (H names are in section 6):

| Res | Piece | EntityResource UUID | Mount |
|---|---|---|---|
| +0x20 | Backpack | `bd0f4072-feff-ea4a-a861-c1ec5603fff0` | Backpack |
| +0x28 | Odradek arm (1) | `dee65608-0e8e-3a4c-a2b5-91b962a4c564` | Odradek |
| +0x30 | BB pod | `0df05671-5c65-f240-a186-0c87c352d922` | Bbp |
| +0x38 | BB / Lou | `0c786b57-f2f4-e94d-9f25-13a4dd75a570` | child of the pod, pod joint `91bf1601-d556-8d41-9d19-649bc8be1da2` |
| +0x40 | Canteen | `9d979548-223d-0143-858e-9334a0951fe9` | Cant |
| +0x48 | Boots | `7fcf063b-c3d5-3344-a175-b6864e9d8b0f` | none (section 7) |
| +0x50 | Spare boots | `0f2d5c7f-48e9-6341-ae03-418332be864d` | Boot |
| +0x58 | Ring terminal | `9d1ee5a2-befa-7848-9151-2e6dd25a9e2e` | Rngt |
| +0x60 | Cap | `2eb05fde-5ea1-574a-87b1-5b1bca26596e` | Head, backwards CapBack |
| +0x68 | Santa hat | `2cf9740b-a032-5b4b-a837-62a55a9709a4` | Head |
| +0x70 | Araneae | `d2431db0-9b85-7145-8390-7520c2caf6a0` | read the live link |
| +0x78 | Rat | `685ca542-011e-9946-8709-70f72413c38c` | Head |
| +0x80 | Knitted hat | `50667191-18f3-e142-9d8f-afa5d0d4295c` | Head |
| +0x88 | Rabbit | `4a6e73fb-3bf0-fe43-bc0a-49764096b0d5` | Head |
| +0x90 | Ludens mask | `71aa4000-4dad-d04a-8c28-1288695b2580` | Head, pushed up GlssHead (all below) |
| +0x98 | Sunglasses | `4aad93a9-d101-b740-956c-afd877e71a7f` | Head |
| +0xA0 | Goggles | `bea1f52a-3549-b645-9b86-75889046ef58` | Head |
| +0xA8 | Amelie mask | `efdd877d-6d57-5746-9a72-a61427ad8115` | Head |
| +0xB0 | Gold mask | `2be3ade4-ddea-6a4c-a97b-d93279b93df3` | Head |
| +0xB8 | Yotei mask | `354624d9-bbdb-4b45-865e-ad62f689b962` | Head |
| +0xC0 | Heartman | `cc823f3b-ab18-d947-8644-b79589c1237f` | Head |
| +0xC8 | Heart | `40e791bf-abdf-c741-b44e-2a158f1cc05d` | Head |
| +0xD0 | Star | `ed0c564c-bbf4-354e-b630-c4d5b33e34c2` | Head |
| +0xD8 | Blind | `e9c1a087-17c8-dd4f-989d-cab6760d53ed` | Head |
| +0xE0 | Deadman | `8d9e0d69-cb94-be45-be04-27e786e1ad56` | Head |
| +0xE8 | Collabo A | `85429c0c-d360-2540-9ce8-1050e11570cc` | Head |
| +0xF0 | Collabo B | `bb0bb862-b067-f94b-a357-3581073e0be4` | Head |
| +0xF8 | Combat gloves | `b80f176c-0903-8d44-928e-c6b9dda54b3d` | none (section 7) |
| +0x100 | Climbing gloves | `5b8433ec-aa66-a64f-b341-9cfaadd31ecf` | none (section 7) |
| +0x110 | Dollman | `550b5a94-46fd-d74e-812c-92c133c0eec9` | Dmdgame |
| +0x118 | Ammo loader | `1c3034d8-da7e-d848-a835-09810dca43ad` | Ammo |
| +0x120 | Boomerang holder | `72f7908f-3d60-b643-a4d0-4acfe2966f96` | Bloodboomerang |
| +0x128 | Handgun holster | `c3ead12a-c7ec-1f44-8b18-cfbee3a01f59` | `f55aa26e-7217-9745-a50e-1c2d114da790` |
| +0x130 | Harmonica | `f1c8cb57-29fe-2344-b912-408555ee43b7` | `79a2979b-357a-554d-845a-363ddbca75bd` |
| +0x138 | Weapon prohibited ring | `171882f0-6b35-534f-88db-f04060c78f69` | `d50a17a4-6ff5-464d-97c8-29cb6bcfef75` |
| +0x140 | Hood balloon | `3187d5df-38ef-a541-af25-fc912e0f5293` | read the live link |
| +0x158 | Pod cord | `60ee2653-b2ab-5d47-953f-58376d2690c0` | Bbcord |
| +0x160 | 11 month BB | `c9e25c8f-aaf6-df48-96bf-5501e1fd5bb7` | Loubody |
| +0x168 | Tako BB | `41427add-0767-a540-846b-a04b96584175` | read the live link |

(1) The visible Odradek head is a second entity that the arm's component spawns: body `60e8dcf6-4446-6747-a03d-badf361de250`, shadow
`6054357f-87d3-3347-8c7b-df1ca16d1168`. A passive arm does not spawn it, so send it as its own piece.

**Backpack variants** are ArtPartsVariationResources of DSBackpackComponentResource `7eb9781e-88bc-ff45-8445-4340ddfa3356`: 0 `61d29e92-3372-e842-bda2-74b44792ff38`
(default), 1 `5495926c-4a32-984d-bf82-9adf0030df85` (other parts and textures), 2 `b1133335-1efe-e345-8339-9d3a7be4dedb`, 3
`543539c1-d117-e24c-9501-c46cfeb8621d` (2 and 3 textures only). PROVEN

**Weapons**: each `DSWeaponParameter` (207 in the data, rtti 0x1444C6540) has its EntityResource UUID at **+0x264** and the UUID of its case at +0x274. 133 of the
163 DSWeaponEntityResources are in the world group 499, the rest in small groups; the same UUID lookup serves all. PROVEN

**Cargo**: the manager (`*0x14623EA48`) has an array of DSBaggageResource pointers: count i32 +0x20, data +0x28. Each has the model type (u8 +0x20), the EntityResource
(+0x28) and the variation (+0x30). `0x1411DCB00(mgr, list item) -> EntityResource*` picks the model from a kind, and `0x1411DCDC0(rcx unused, rdx bag) ->
ArtPartsVariationResource*` the colour. 119 of 124 are in group 499. A record on another machine is not needed: send the resource UUIDs. PROVEN

### Find a resource by UUID

`0x1426DB800(rcx unused, rdx GGUUID*) -> rax object* or 0`. PROVEN (32 callers; 0x141FC863E sets only rdx = weapon parameter+0x264).
It searches a hash set in the StreamingManager (`*0x146266938` +0x5A8, own lock +0x5B8). Loading a group adds every object of 22 base types, among them
**EntityResource, EntityComponentResource (so also ArtPartsVariationResource and SkinnedModelResource)** and SpawnSetupConcrete; unloading removes them. JointID and the
cargo list items are not in it. The result has **no reference added** and any type can come back: check the vtable or RTTI.

- 0 means "not loaded here". Skip the piece, try again when the state changes or every few seconds. Never crash or block on it.
- Do not load group 499 yourself. In a normal world it is there.

## 3. Reading the local player

Per frame on the game thread, about 5 times a second is enough.

1. **Children**: entity+0x88 first child, child+0x90 next sibling, +0x80 parent. Start at Sam, go one or two levels down (cargo hangs on the backpack, the BB on
   the pod). Take the shared lock **0x14626E098** or stay on the game thread between updates. PROVEN offsets.
2. **Resource UUID**: `ref = *(entity+0x68)`; valid when `ref[0] != 0 && (ref[1]>>52 & 0x80)`; object = `*(ref[0]+0x20)`; UUID at +0x10. PROVEN
3. **Visible**: flags entity+0x98 bit 1 visible, bit 2 hidden through the parent, bit 8 dead, bit 9 asleep. Drop dead and invisible ones.
4. **Mount**: mover = entity+0xC0. No mover: boots, gloves and the cover models of ArtParts. Cover models are drawn by their owner, skip them.
   Boots and gloves: section 7.

| Mover | Type | What |
|---|---|---|
| +0x60 | Mat44 | **Local** matrix. Cargo stores its place in the stack here. +0xA0 u8 = Local is identity |
| +0xD0 | OrientationHelperLink, 0x50 bytes | **Link**: UUID (helper or joint of the parent) + Mat44 Offset at +0x10 |
| +0x280 | OrientationHelperLink | **Own**: helper of the piece itself that must meet the Link (weapons). Only for CustomizedAttachToHelperMover, rtti 0x1444826A0: check the type first |

The game computes (PROVEN, 0x141C8F570; matrices are column vectors, columns Col0..Col3):

```
World = joint * helper * Link.Offset * inverse(Own) * Local          (Own missing or zero = identity)
```

**Send one matrix**: `M = Link.Offset * inverse(Own) * Local`. Own comes from the resolver in section 4 used on the piece's own model; for a joint other than
the root multiply with that joint's model matrix first. Check on the sender: `inverse(joint * helper) * World` must be about M (probe 2).

5. **Fixed slots**, useful to give the pieces names: weak pointers at component `+0x58 + 0x20*i` (value = entity+0x20): 0 backpack, 1 Odradek arm, 2 pod, 3 BB,
   4 canteen, 5 boots, 6 spare boots, 7 ring terminal, 8 hologram, 9 Dollman, 10 ammo loader, 11 cap, 12 glasses, 13 gloves, 14 boomerang holder, 15 holster,
   16 harmonica, 17 prohibited ring, 18 hood balloon. 6, 8, 11, 12 and 13 appear only when used. PROVEN
6. **Current weapon**: `0x140DC9DC0() -> Entity* or 0` (no arguments; only the local player). PROVEN. Not used: the link says where the weapon is, in the hand or not.
7. **Visible parts of a piece**: ArtPartsDataComponent = entity+0xD8 (can be 0); its resource +0x30: count i32 +0x88, name hashes u32* +0x90; controllers =
   `*(component+0x58)` (their count: component+0x50), stride 0x30, same order: **+0x2C own visible flag**, +0x2D result. Both games have the same build and the piece the same
   resource, so the mod sends one bit per part by number, no hashes. Hashes are needed only for the parts of the body, because bodies differ (section 7).
8. **Variations**: the entity's components (count i32 +0xA0, array +0xA8) with rtti 0x144207190 (ArtPartsVariationComponent); their resource (+0x30) UUID.
9. **Not every child is gear**: the face, hair and other models of Sam hang on him too. The mod sends only the UUIDs of section 2, resources derived from
   `DSAbstractEquipmentEntityResource` (0x1444A4180: weapons, equipment) or `ThrowableResource` (0x1442DD2E0), and entities with a `DSRealizedBaggageComponent`
   (0x14436C5D0: cargo). `gear list` shows the rest as "unknown".

The link names Sam uses can be missing on another body. For pieces that hang on the body itself resolve the link on Sam (section 4) and also send
`joint index u8` and `F = helper * M`. That is a fallback which always works, because the first 80 joints are the same on all bodies. PROVEN for the joints.

## 4. Attaching

| Call | Arguments | Notes |
|---|---|---|
| **AttachToHelper** 0x14013CB00 | rcx child Entity*, rdx parent Entity*, r8 GGUUID* helper or joint, r9b remove with parent | the game's script function: removes the old mover, SetParent, sets the "with parent" bit, creates the mover with an identity Offset, sends MsgEntityTeleported. Nothing happens for a null parent or zero UUID |
| SetParent 0x140130900 | rcx child, rdx parent or 0, r8d mode 0 | all three set at 0x14013CB5E. The NPC backpack (0x140F35220) and cover models (0x14033D210) use mode 1: flag bit 16, updated together with the parent. If pieces lag (probe 3), try that |
| **AttachWithLink** 0x1402867C0 | rcx child Entity*, rdx OrientationHelperLink* -> rax mover | makes a default AttachToHelperMover (0x14013CBA5). The link is copied |
| SetHelperLink 0x140285CF0 | rcx mover, rdx OrientationHelperLink* | move to another mount, 60+ callers |
| SetOwnLink 0x140F01D30 | rcx CustomizedAttachToHelperMover, rdx link | not needed when M is baked in |
| ResolveLink 0x140283B10 | rcx SkinnedModelResource* (model+0x30), rdx link, r8 skeleton, r9 i32* joint, [rsp+0x20] Mat44* out -> al | only for a model without ArtParts. al = 0: unknown name. Out = helper * Offset, relative to the joint |
| ResolveLink of a model with ArtParts 0x1403475C0 | rcx MainModelResource*, **rdx skeleton, r8 link**, r9 i32* joint, [rsp+0x20] Mat44* out -> al | `parts = *(model resource + 0x60)`, MainModelResource = `*(parts + 0x20)`, its helpers at +0x30 |

**Which of the two** (PROVEN, 0x1410730A3..E7 and 0x141F6C239..279): when `*(model resource + 0x60)` is not 0 the game asks only the second one. Sam, the bodies, the backpack and the weapons are
all built from ArtParts, and the `Helpers` of their SkinnedModelResource are empty: the first function then finds joints but no helper. Asking only that one was the reason why
nobody else had a backpack, canteen, pod or cargo (LIVE: "the parent has no such mount" for all of them, only the weapon and one hat, which hang on joints, were sent).
The skeleton is the whole one that 0x14027C910(model) returns and keeps at model+0x2F8, else vt+0x38 of the model resource.

The link struct is 0x50 bytes, 16 aligned: UUID, then Col0, Col1, Col2, Col3 as 4 floats each. PROVEN

- **Nothing here is about the player.** The parent only needs a SkinnedModel (entity+0xC8). Weapons, NPC gear and script objects use the same calls. PROVEN
- The mover asks the parent's model for the joint each time the piece updates, after the parent. So the pose we write in the Animate detour is seen by the gear in
  the same frame (LIKELY, probe 3).
- A piece that sleeps or updates slowly lags behind. Give each piece the body's rate: `SetUpdateFrequency 0x140131890(rcx entity, dl 6)`. The game does the same with a
  weapon and its owner (0x141DE4D20). PROVEN
- An unknown UUID does not fail loudly: the piece stays where it was. **Test with ResolveLink before attaching**, else use the fallback joint and F.
- **Mounts that move with the pose** (hips, shoulders, holster, weapon ring, Dollman: 22 on Sam) are not in the model. The parent's ProceduralHelpersComponent (RTTI 0x1442057E0, resource +0x30, its
  table at +0x20: count +0x30, entries +0x38 stride 0x28 {UUID, joint UUID +0x10}) answers before the model: `Evaluate 0x140332FC0(component, Mat44* out, link, i32 joint, i32 entry, u32 which = 0)`.
  Without it the hip cases had no mount and six pieces failed on a friend. The mod gives a body that has none a component from the local Sam's resource, and asks it first. PROVEN live
  The component counts its resource (+8), but that does not keep it: at a change of scene four pieces in a row faulted on a resource that was gone (seen once in a real game; that it was unloaded with the local
  Sam is LIKELY). The game reads it too, for MsgEntityInit, MsgEntityUpdate and MsgGetEntityMatrixProvider. So the mod looks it up in every frame, and gives the body a new component when it is gone.
- UUID of a joint index: the skeleton's hash table at +0x40: capacity u32 +0x4C, entries `*(skeleton+0x40)` stride 0x18 {UUID, i32 index +0x10, u32 used +0x14}. PROVEN
- **What the mod does**, also for a matrix: `0x14013CB00(child, parent, uuid, 1)`, which sets the parent, bit 10 and the mover and sends the teleport message, then SetHelperLink on
  entity+0xC0 with the full link. The same again moves a piece to another parent. Only the link changes: SetHelperLink alone, as the game does for weapons (0x141DE4D20). PROVEN calls

## 5. Making a piece

### 5.1 The passive copy (one per EntityResource UUID, shared by all bodies)

```
src  = FindByUUID(0, &uuid)                      0x1426DB800; check that it is an EntityResource
p    = EngineAlloc(0xB8), zeroed                 0x1400A19D0 (rcx size)
p+0x00 = vtable of a loaded plain EntityResource (0x14311B4F0; a DSWeaponEntityResource has another one: then take the backpack's)
p+0x08 i32 = 0x100000     refcount, never freed by the engine. Only the low 22 bits count (DecRef 0x140109D80; bit 22 = another way to free): 0x40000000 reads as 0
p+0x0C i32 = 0            not a streamed object
p+0x10 GUID = ours, new for every copy ever made (include a load counter)
p+0x20 u8  = 6            update rate;  p+0x24 float = FLT_MAX
p+0x39 = p+0x3B = 1       as the constructor sets them; the other flags +0x30..+0x3C stay 0
p+0x48 {i32 count, i32 capacity}, p+0x50 EntityComponentResource**  = filtered list, original pointers
       EntityResourceInit(p)                     0x140169930 (rcx p): builds the message tables +0x58 and +0x88
```

The constructor 0x140181A00 does nothing but these stores (and rate 1, +0x37 = 1, +0x3A = 1). It has no signature of its own, so the mod does not call it.
**Do not copy the flags +0x30..+0x3C from src.** By the field names of the data: +0x30 SkipUpdateWhenRepNotVisible, +0x31 ForceStaticBounds, +0x32 AdjustUpdateFrequency, +0x33 / +0x34
CanPlaceNoTilePosition / LargeScene, +0x35 ConstantUpdate, +0x36 WaitPreparing (sets flag bit 38 "not prepared"), +0x37 ShrinkComponents (components are left out while asleep; on for several of
Sam's pieces), +0x38 SpawnWithSleeping, +0x39 ..Visible, +0x3A AcceptParentSleep, +0x3B IsCollisionGroupValid, +0x3C DisableCollisionWithParent. PROVEN names and defaults, order of offsets LIKELY.

src has its list at the same place (+0x48 / +0x50). **Do not copy the tables**: they are keyed by the resource pointers. PROVEN
The StreamingManager accepts objects that did not come from a file (branch for object+0xC == 0). PROVEN

**Keep only these component resources**, by RTTI name: `SkinnedModelResource`, `ArtPartsDataResource`, `ArtPartsVariationResource`, `StencilBufferComponentResource`,
`ExternalAnimationComponentResource`. They are what passive cutscene actors have too. Everything else stays out, also movers, sound, physics and every `DS*` resource but one:
**cargo keeps its `DSSimpleAnimationComponentResource`**. A ladder is a chain of 147 joints that lies at full length at rest, and this component folds it; without it the friend had metres of ladder on his back. LIVE
`DSMeshAlphaComponentResource` may be tried if a piece needs it. A list without a SkinnedModelResource is refused.

What the filter removes from cargo: DSRealizedBaggageComponent, DSBaggageComponent, Odradek detection, outline, node graph. From weapons: the behaviour, attachment, aim and
graph components. So a copy can not be picked up, scanned, fired or damaged. PROVEN from the component lists.

### 5.2 One piece on one body (game thread, never inside Animate)

| # | Call | Registers |
|---|---|---|
| 1 | CreateEntity 0x140169CB0 | rcx EntityResource* p, rdx WorldTransform* (the body's), r8 GGUID* our own entity id -> rax Entity* |
| 2 | Initialize 0x14012DE50 | rcx entity, rdx 0, r8d 0, r9b 2, byte [rsp+0x20] = 0xFF |
| 3 | AddToManager 0x1401754B0 | rcx unused, rdx entity, r8d 0. The same id twice is fatal |
| 4 | collision off: vt+0x80, then SetVisible 0x14013A5C0 | rcx entity, dl 0, r8b 0; then rcx entity, dl 1 |
| 5 | SetUpdateFrequency 0x140131890 | rcx entity, dl 6 |
| 6 | AttachToHelper 0x14013CB00, then SetHelperLink (section 4) | |
| 7 | variation: 0x140B468E0 | rcx entity, rdx ArtPartsVariationResource* -> component |
| 8 | parts: 0x1403478E0 | rcx controller = `*(ArtPartsDataComponent+0x58) + 0x30*index`, dl visible |

The order 1, 2, 3 is the one of the player's own pieces (0x140F69BC2..0x140F69C26, all registers set there); the NPC backpack (0x140F35220) goes on with SetParent. Cover models
(0x14033D210) set the parent before step 2. PROVEN
Entity id: hash(session, player, slot, counter). 0x142070190(rcx out) makes a random one, but own ids let the mod find its pieces again.

**Mixed cases**
- The BB is a child of the pod piece, cargo a child of the backpack piece. Create parents first. Give every piece the "with parent" bit.
- Order for body variations: they also reach the children of the entity (0x14034B460), so apply them before gear is attached.
- To undo a variation: `0x140136E90(rcx entity, rdx component, r8b 1)`.

### 5.3 Fallback: ready-made passive actors

If probe 1 fails, these cutscene actors have the same parts and no player component. They must be loaded by root first. PROVEN from data

| Piece | EntityResource | Root | Closure |
|---|---|---|---|
| Backpack (and Odradek) | `32671e8f-041a-1f49-a004-f3d8ec8d99fa` | `bf21d8d7-27fa-744f-868e-b75059e6675e` | 9.6 MB |
| BB pod | `ac42ff7e-50ff-cf4b-8a80-f56294ef89f5` | `0a3cfb57-a3ee-4e41-a645-5b8db854d3dc` | 13.8 MB |
| BB | `6907c11e-fc03-b746-bdd2-d536d78e56f3` | `c4e65eaf-37f6-3344-baa2-e98953c1d7b3` | 8.7 MB |
| Odradek | `383990e9-07e1-174a-a606-7f6d79616c69` | `fa24f251-524e-bf43-bf0d-bebe8245f3b9` (the porter body) | loaded |
| Canteen | `a6912414-f03e-6c43-a983-31cba58848f3` | `5ffd7150-593d-da40-9c44-21ba4808ffa2` | 1.1 MB |
| Cap | `47987c73-535f-0242-8e75-f0d0f2d69cfd` | `59fb4618-4685-e342-a4ff-a47d0b6c5f65` | 4.1 MB |
| Sunglasses | `8385957d-c7e0-9a41-82ce-ef3149c0010d` | same root | |
| Ring terminal | `1e3022bd-4255-d840-b2a1-0efa6c2bb143` | `e8876694-3442-f64b-bdf0-4ac97c82a4b6` | 4.8 MB |
| Pod cord | `ed6aa373-ff37-8c4d-a004-3aa0823de3c0` | `06dec9c0-eba2-5141-9293-9eacad0f65d8` | 7.3 MB |

## 6. Mount names on the bodies

| Name | UUID | Bodies that have it |
|---|---|---|
| Backpack | `719c3ca8-138d-ff49-8715-4d05abf4f224` | Sam both, Tomorrow, porter |
| Odradek | `f62b5568-7d92-5446-84fa-2bc9e9254073` | Sam both, Tomorrow, porter |
| Bbp | `4a66acdc-e6ad-2e4c-a031-b58e78615726` | Sam both, Tomorrow, porter |
| Cant | `d1891b77-0b7a-844b-9c19-a039313748cc` | Sam both, Tomorrow, porter |
| Boot | `9cd2e904-af4a-d745-9ca6-59aadc6a54bc` | not Tomorrow |
| Rngt | `9beb594a-d07d-884f-b1f1-8bf8827c4f3f` | not the porter |
| Head | `f743d8d2-b0f1-af41-af2a-f6aa188f48fd` | Sam both |
| GlssHead | `286285a3-f2f4-f94f-b949-67120bdaf214` | Sam |
| CapBack | `9454ee78-fa32-4b4c-bf24-201b3615f531` | Sam |
| Ammo | `fdcd066b-c7a5-fd4f-9fd5-a0465e1a53aa` | Sam both |
| Bloodboomerang | `a3cea949-5624-3942-9063-9e410eb18b60` | Sam both |
| Bbcord | `0f1dfd6e-4431-1744-b69e-188d49932f69` | Sam both |
| Loubody | `d8f36475-db93-6c42-87ff-bec795ab28b9` | Sam both |
| Dmdgame | `6f775c03-a7f3-114a-b54c-fbad1818ac60` | none of the actors |

Fragile: no mounts found. So the fallback (joint index + F from the sender) is needed for all bodies but Sam's. Offsets differ a little by body: the backpack on
joint C_B_004_Spine is at (0, .022, -.141) on Sam and (0, -.004, -.125) on Tomorrow. Prefer the body's own name when it exists.
**Hats on other heads**: Head is the joint C_B_008_Head with a half turn (-1 0 0)(0 0 1)(0 1 0) and no offset; the hat was made for Sam's head. It fits
the others well enough, Tomorrow excepted: her hair came through the caps and the glasses sat below her eyes. On her everything for head and face is moved 12 mm forward and 25 mm up (`kHerHead` in
`players_bodies.cpp`), on her own body, on hers in the other games and in the menu; the cap and the knitted hat 30 mm more, or her hair comes through them, and the rat 25 mm less, or it sits
high above her brows (`HatLift`, tried in steps beside Sam with the same hat). Characters who wear something on the head themselves (`covers` in `kSources`) do not get Sam's hats, and with a mask of their own not his masks and glasses either. Looked at on all
characters of the list, from the front and from behind, with the araneae and the mask. LIVE

## 6b. Lights

Every light worn is an `AttachedLightsComponent` (rtti 0x144297B80) on the piece: the lamp of the Odradek, the glow of the pod, the lamp under a weapon. +0x30 resource,
+0x50 i32 1 = enabled, **+0x54 u8 the switch**, +0x55 u8 it has a colour of its own, +0x60 f32[4] that colour with the brightness in it. Its rep (+0x40) reads them in every update (0x1407D9CC0) and
shows or hides the lights (0x1407DACC0). READ IN CODE
The lamp is a state of the Odradek's body (`OdradekBodyStateManualLight`): 0x140DE56F0 makes the component (`5e76b158-...`, two spots) and the state's end takes it away, so it is there only while it shines. On the pad it has no button: hold left, right stick down left ("Odradek Light"), A. The entry seen LIVE
Sam's own body has four of them for scenes and effects (`9e5fed4e-`, `660cf22c-`, `6749c595-`, `1da5f0f5-`): their switch always reads 1 and nothing is lit by them. They are not told.
A passive copy comes without them. The owner tells which ones are lit (object type `kLights`: piece, resource, colour), the others make the same component on their copy with `Entity_CreateComponent` and
switch it. A light whose joint the body does not have stays where the entity is. On unless `lights=0` is set under `[gear]`.

## 6c. The scan

`SurveySystemPtr` (0x14623E9F0) is the system of the own scan: +0x28 one goes on, +0x38 f64[3] and f32[9] where it started, +0x80 its direction, **+0xA4 i32 how many there were**. The start is 0x140DE5B40. READ IN CODE
The colours and marks on the ground are drawn by one component of the own Sam (`DSOdradekSurveyEffectComponent`) and are the scanning player's own aid. The mod tells each new scan (`kEvScan`, its place), and the
others are to hear the pulse there: `sd_hud_sonar_ping`, `ca113782-fd13-c74c-9624-7ec1e046f9f6`, which the game plays from `DSOdradekSensorComponentResource`. In the one live try no sound could be made of it (`no_sound`), so nothing is heard yet.

**The hologram around Sam** (slot 8, `ead50368-050b-1541-9e02-2997f2c93bb7`) is told like any piece, but none of the game's 100 items (`DSItemParameter`) puts it on. READ IN DATA

## 6d. What glows without being a light

The lines of the suit and the exoskeleton, the Odradek's blades, loads and the Dollman glow by values the game gives single parts of an entity's shaders. They are kept per entity: +0xD8
(ArtPartsDataComponent, a pointer) → +0xA0 → i32 count +0x50, array +0x58 of 0x28 bytes: u32 part (0 = all), u32 name, u32 name again, f32[4], u8 count +0x1C. The game's setter 0x14033BD40 (parts, &name, f32*, count, &part)
does nothing for a part the entity does not have. Values LIVE, the setter READ IN CODE

| Name | What |
|---|---|
| 0x2B11751D | brightness, 0 to 100: suit lines 50, exoskeleton 100, Odradek 100 |
| 0x58E13A70 | its colour, f32[3]: 0.1, 0.25, 1 blue; 0.025, 0.7, 0.5 green |
| 0x3A3714ED | brightness of the Dollman (7 and 30), 1 on backpack and loads |
| 0x32D5AE44 | `CorrosionRate`, rust, 0.31 on a used outfit. Not told |
| 0x54FDDAD8, 0x215521CC, 0x0C9BBD67 | pattern of the suit, see `players_suit.cpp` |

The own Sam has some 300 of them, a copy only the few its resource brings, so nothing glows on the others. The first three are told with the lights (object type `kLights`, field 1: each look once with the parts that have it) and set on
the copies. What the own body has goes to Sam's suit, or on another character to the exoskeleton that hangs on him. Off with the lights of 6b, never seen live.

## 7. Parts of the body: exoskeleton, hood, boots, gloves

**Exoskeleton**: hidden parts in the model of Sam's porter suit (`da8898ed-...`). No entity to attach. Show with the part call of 5.2 step 8 on the body's own
ArtPartsDataComponent; the name list includes the parts of its cover models. PROVEN from data and from the game's own pairs at 0x140EBBBBA:

| Type | Part | Decal part |
|---|---|---|
| battle | 0x7B7E6305 | 0x11783C3E |
| porter | 0x3B9973B8 | 0x4225024C |
| boost | 0x32BAF632 | 0x68D93105 |

Colour and level: one of 12 variations, `SkeletonApv` of DSPlayerModelControlComponentResource `5f042f8f-8c16-2442-908a-d775e9c330fd` (+0xC8 array). In order: `6e097dd8-4b88-8d4d-9644-9cb59fb981c5`,
`5884a398-d87c-3646-86a3-76e8bac8fbf4`, `6c272d3d-2d93-b841-b819-8fe540794f79`, `0af84b34-cd8c-0348-ac53-ae44b66c96b3`, `80c2b670-63b2-3045-9cca-a194da184f2e`, `c9d6ed90-c89d-9d49-917a-2cc49e337ebc`,
`2ee8bc0e-0dd5-a34b-bb29-71c9a2237682`, `a1983bea-c03e-a641-a69c-d7aad56bf880`, `853bbd90-e1b8-af44-91d6-8b19868a29c5`, `4718ea30-42b9-e04e-8771-f6ab70b5209e`, `a4d26851-e8e4-db43-b1ef-b10b0df5ad9f`,
`fda2ac8c-84ba-ab47-a3ed-21b82f55017c`. Send the visible hashes and the variation UUID read from Sam. **No other body has exoskeleton parts**: on those the mod hangs a
second copy of Sam's suit with nothing but the exoskeleton to be seen, moved with the joints of the body (`Exoskeleton` in `players_gear.cpp`, `bodies-anim.md`). They hang under the part 0x0C496803 with the rest of the suit: with that one off nothing is seen, whatever
their own flags say. LIVE on Tomorrow and Fragile. What glows on it is a shader value, no light: 6d.

**Hoods on Sam's body**: oxygen hood on 0x57D3A347, off 0x4F151DC6; plain hood down 0x506236FC (default), and 0x6ACECBDF, down as well, with the Nousagi hat (LIVE); hood on 0x0FE66545, 0x353A946A; otter 0x77BF415E,
0x27596D87, 0x4B51236D, 0x1A7A61E0; camel 0x6EBDA870, 0x2B855E97, 0x3CC45148. Other bodies: ignore unknown hashes.
**Tomorrow has one hood**: down 0x506236FC (default), up 0x353A946A. When Sam has any of his hoods up, hers is up, else down (`ShowBody`). Seen with the plain one, in the rain, and with the hat. LIVE

**Tomorrow's gloves** are the part 0x37D113D0, hidden by default; her bare hands are 0x01DD9D3E. The mod swaps the two when her body is made, whatever Sam wears. LIVE
Her other parts: hair 0x14E3A140, body and face 0x6D95B8DD, chest straps 0x1C7790F8, belt pouch 0x5F9B021C, boots 0x4ECB5641 and 0x72ED2E09, canteen 0x618906A6 (stays hidden: Sam's
own one hangs there as a piece), leg pouches 0x464ED570 and 0x34255673 (hidden by default).
The suit of hers takes the colours and patterns of Sam's: `suit.md`.
**Her loose hair and necklace are for scenes only.** Both are entities of their own (`213d4f43-c118-ed46-8f2e-bb755ea75457`, `899c1804-e6d1-ba4f-af28-6d8961bb0b33`). Hung on her with her joints, the hair is
the same bob as part 0x14E3A140, a little flatter, and the necklace entity shows a pair of hands lying at her feet. The mod leaves both out. LIVE

**Boots and gloves**: the bodies already wear some: Sam's porter actor boots 0x4ECB5641, 0x72ED2E09 and gloves 0x5F5CE2D4, 0x637A9A9C. **First version: leave it at that.** To show the real ones:
spawn passive copies of the Boots / glove entity, parent to the body without a mover, hide the built-in parts, and in the Animate detour of the *piece* write each joint's
model matrix from the body's joint with the same JointID. That is what the player's component does (0x140F438E0 boots, 0x140F46180 gloves, source = entity+0x80 -> +0xC8). PROVEN
Which boots: DSPlayerBootsComponentResource (31126, object 7692) MeshInfos per item id; the visible part hashes of the live entity say the same with less work.

**Headpieces on the root.** The araneae (and any cap whose DSPlayerAraenaeCapComponentResource has UseParentsJointsForAttach) hangs on joint 0, not on the head. Its skeleton is root, hips, spine, neck and
head only, and the game copies those nine joints from the player into it (PROVEN from the data: ParentsJointsForAttach lists all nine). A passive copy keeps its rest pose, in which the head is at 1.60 m:
it stood in the air above everybody who stooped or crouched. The mod hangs such a piece on the body's head joint with the inverse of its own head in the rest pose. It is known by its
skeleton: the head is the last joint. The knitted hat has all 72 joints of a body and hangs on the root as well; it stood beside the friend's head. Its rest pose is there only after the model's first update, so the
mod asks again every 50 ms until it is. LIVE

## 8. Cargo on back, hips and in the hands

**Yes: the visible piece can simply be parented with the same transform.** The game does exactly that with its own pieces. PROVEN (0x1411B9220, run per piece update):

1. The piece entity is a child of the entity that carries it: Sam for arms, hips and hands, the **backpack entity** for the back stacks. The helper is resolved on
   carrier+0x58 (PROVEN); that this is also the parent of the piece is LIKELY (probe 2 shows it: entity+0x80).
2. `0x1411953F0(rcx slot, rdx bag) -> OrientationHelperLink*` gives the link: own link of the stack (stack+0xD8), else slot+0xC0 when set, else slot+0x60. It goes to SetHelperLink.
3. `0x1411860B0(rcx stack, rdx WorldTransform* out, r8 bag) -> rax out` gives the place inside the stack, relative to that helper. It is written to mover+0x60.

So the mover of each carried entity holds the whole answer, and section 3 reads it with no cargo code at all. Rows, heights and cases are the sender's business; the receiver has no layout code.

| Slot type | Mount | On |
|---|---|---|
| 1 back | HLP_Cc01 `4b8492a5-9b8e-1443-a66a-30488a629035` (28 places; for other shapes HLP_Baggage4L, HLP_DeadBody and more: `4bb83b0e-7cdd-174a-ae57-b7e76abedf52`, `a859bdb6-a662-7b4b-b675-64796883fa76`, `dc43f033-428c-be42-aedf-94314d96dc9a`, `d9971b19-82f3-cb4c-aadc-b8751e7d7886`, `c39c8fe6-18f8-4943-9f8c-e03929b5cc5c`) | backpack model |
| 4 / 5 arms right / left | `2b8ff5b1-4742-dd4f-ba61-13a545700867` / `58560f51-28bc-da41-a1b4-c8ebf50e9446` | Sam casual only |
| 6 / 7 waist right / left | `b47820fc-6002-4146-8d51-af90d32517b0` / `26bb20f5-cdaf-ac46-b6fc-ca01a57986f2` | any body with the procedural helpers of section 4 |
| 8 right hand | joint MTP_R_Hand_b `5b85b9af-85de-1c46-8c49-5fa088c63dfe` | every body |
| 9 left hand | joint MTP_L_Hand_b `bb80799d-53d6-f34b-ac7e-41845063d224` | every body |
| 21 | HLP_Cbrd `72e0c328-6210-ac45-88d2-c1730f111c4f` | Sam both |

"On" = where the name was found in the data (Fragile's table was not readable). Hands work everywhere. PROVEN from data. Arms and waist work through section 4 on Sam and on Tomorrow. PROVEN live

- **Who has a piece says only the shared cargo table** (`cargo::CarriedBy`). A field of the gear object says how it hangs and carries the piece's name in that table: component DSRealizedBaggageComponent,
  +0x58 DSBaggage*, id at +0x18, `cargo::NetOf`. A field whose piece the table gives to somebody else is not drawn, so a piece is never seen twice and is gone from the back as soon as it is put down,
  given away, delivered or lost.
- **The colour of a case** (0x1411DCDC0) needs the record: it depends on flags of it (+0xe8 bit 18), not only on the kind. A piece in somebody else's hands often has no record here, so whoever has one puts the
  colour's UUID into the table's row (`Kind::look`).
- **Pieces of the table without a field** (more than 22, or a player without a game) are drawn after 1.5 s from the table alone: the kind gives the model (0x1411DCB00), the slot
  gives the mount. On the back the table's offset from an upright Sam is used, set off against the rest pose of body and backpack. Without an offset they are stacked by volume, 6 cm per unit (GUESS).
  The arms, hips and hands use the bare mount.
- **On a vehicle** the game takes the visible flag from the cases on the hips with what is in them, the holster and the Dollman, and moves the backpack to the vehicle (LIVE); the cases on the arms stay. The table still has all of
  it, so nothing is drawn from the table alone for a player who rides.
- HLP_Cc01 sits at (0, -0.118, -0.162) m from the backpack's hips joint, with the axes of the body: y forward, z up. PROVEN from data
- **The backpack must be a piece of the same resource**, then its helper names exist and the stacks fit. If the remote backpack is missing, do not show back cargo.
- **The stack sways.** 0x141196670 smooths every stack towards its target each frame: stack+0x10 is the target, stack+0x50 the current place, so mover+0x60 changes a little while
  walking. Send M only when it has been still for 0.5 s or has moved more than 3 cm. Sway on the remote side: not needed.
- Pieces whose carrier is virtual have no entity, so they are not in the child list. Good.
- Cargo on a vehicle hangs on the vehicle, not on Sam: it belongs to the vehicle topic.
- **Do not use the cargo clones** (`cargo.md` section 8) for this: the pool is shared, and a clone needs a record that the receiver may not have. Passive copies need neither.
- The real records of a remote player's load stay parked as `cargo.md` section 9 says. Drawing and ownership are separate.

## 9. Weapon in the hand

`0x141DE4D20(rcx weapon, rdx GGUUID* link, r8 parent Entity*, r9 Mat44* Local, i32 [rsp+0x20] parent mode 0)` is the game's own attach (script AttachTo 0x141DE9770 -> 0x141DE3D40 calls it). PROVEN
It does SetUpdateFrequency, SetParent, SetHelperLink and writes mover+0x60. **Do not call it on a copy**: it reads fields of the weapon class at +0x338. Use sections 3 to 5.

`DSWeaponParameter` holds the mounts as UUIDs, in pairs "parent helper" and "own helper": in the case +0x76/+0x86, tool hanger 0 +0x96/+0xA6, hanger 1 +0xB6/+0xC6, on the body +0xF6/+0x106, on the
exoskeleton +0x116/+0x126, **right hand +0x136/+0x146**, right hand while aiming +0x156/+0x166, left hand +0x176/+0x186 and +0x196/+0x1A6, reloading +0x1B6. PROVEN names from RTTI
The hand joint alone is not enough: the game moves the attachment points of the hands (27-29 right, 57-59 left) about, a big weapon lies 0.29 m and 62 degrees away from their rest. The body's pose
carries rotation and place of those that are not at rest (`players_pose.hpp`, kHands). PROVEN live: launcher held, swung to the back for a punch and held again, the same in both games.
The own helper is why M needs inverse(Own). The link of a held weapon changes when aiming and reloading, so send it at once, not at the slow rate.
The weapon's moving parts (bolt, folding stock) stay in the rest pose. Muzzle flash and shots belong to the combat topic.

## 10. State, apply, removal

One object `kGear` per player, id made(player, 0), 64 fields. A field is sent when it changes and an empty one means "no piece", so a late joiner gets everything
and one changed piece sends only itself.

```
field 0        parts of the body: known u32, shown u32 (bits by the hash list of section 7), look u8 (0..11 SkeletonApv, 255 none)
field 1..32    gear and weapons          field 33..54   cargo          field 55..63   the joints of the pieces
  parent u8 (field of the piece it hangs on, 0 = body), resource UUID, mount UUID, name in the cargo table u64 (0 = none), M (3 * i16 quarter millimetres, rotation 48 bit),
  only for parent 0: joint u8 + F,  variation count u8 + UUIDs (at most 4),  part count u16 + one bit per part            about 73 to 88 bytes
  55..63: the poses of all pieces one after the other, a new field when one is full (900 bytes): piece u8, its joint count u8, rotations u8, places u8,
  then {joint u8, rotation 48 bit} and {joint u8, 3 * i16 quarter millimetres}. Two fields for Sam as he stands.
```
**The joints of a piece** (backpack 112 of 187, Odradek 17 of 44 and its arm 7 of 14, Dollman 53 of 80, araneae 8 of 9) are not at rest on the one who wears it. In the rest pose the copy had two antennas
of a metre and a rod across the back. Only what is not at rest is sent: at once from 28 degrees on, every 2 s from 11, else when it has been still for half a second. The Animate detour writes them. PROVEN live
A piece keeps its field while its entity exists; after a load the same kind of piece takes its old field again.

- **When it is sent**: each frame a cheap checksum over the child tree (entity, parent, visible bit, mount) finds a piece that came, went or moved to another mount; that goes at once. Everything
  else is read 5 times a second; M only after 3 cm or 0.1 rad, or when it has been still for 0.5 s.
- **Observe**: section 3 for the local Sam only, never for remote bodies. Skip in cutscenes, in the room, while Sam is hidden and for 2 s after a load: what was sent last still holds.
- **Apply**: compare by field. Same resource and variations: SetHelperLink (or attach again for another parent) and parts. Otherwise remove and make a new one. At most 2 new pieces per frame for all
  bodies. A piece that cannot be made is counted and tried again after 1, 2, 4 .. 60 s (a new place alone does not shorten that); one that faulted not again in this world, and after three faults the feature stops. Once a second each piece is looked up again, woken and its parts compared.
- **N players**: everything hangs on the body, there is nothing global. One private resource per UUID, shared. No "first guest" state.
- **Limits** (GUESS, probe 9): 32 pieces of gear per body; of cargo 40 up to 25 m, 22 up to 60 m, none further away. Beyond 120 m only the backpack. The lowest rows and the nearest players come first.
- **A parent that came over the line is checked** before every attach: SetParent ends the game when an entity is hung on itself, and with a ring of parents the loops over them never end (0x1401303E0). PROVEN
- **Whose object it is says its key**: an update about a removed object has no owner. After a reconnect the replica reports only what differs, so the outfits are read from the table (`session::All`) at every session start.
- **Echo**: none. Pieces are children of our bodies, and the observer starts at Sam.

**Removal**: `0x140134D60(rcx Entity*)`, takes effect later in the frame. When an entity really goes, children **with bit 10** go with it; children without it are unparented and
stay in the world (0x140176F30). PROVEN. So removing the body removes all. Keep weak pointers (entity+0x20 target) or look up by GUID, never raw entity pointers over a frame.

**Loading, quitting to the title, fast travel with a new world**
1. When the load starts: remove all bodies (gear follows), forget all pieces.
2. Forget the passive copies: their component pointers belong to groups that may be unloaded. Leave the 0xB8 bytes allocated (nothing may free them), never reuse their GUID.
3. After the world is up and Sam exists: get the Ref on the root again, look the UUIDs up again, build again.
4. Before every spawn compare `FindByUUID(uuid)` with the pointer the copy was made from. Different or 0: throw the copy away.

Saves: entities made this way have no save component, so they are not written (LIKELY, same as the bodies).

**Threads**: create, attach, parts, removal and lookup on the game thread. SetParent takes the tree lock 0x14626E098 itself: do not hold it while calling. Inside Animate only write poses.

## 11. Never use these for another player

| What | Why |
|---|---|
| Original EntityResource of a player piece | DSBackpack + DSBaggageCarrier register a second backpack carrier and overwrite manager+0x24290; the arm, pod and BB components follow the local player |
| A second DSPlayerEquipmentManageComponent | works on the player state |
| `EquipItem`, `SetVisible`, `ToggleBBPodCover` and all DSPlayerSystem exports, setters 0x140D94DC0 (model type), 0x140D94ED0 (pattern of the suit) | act on player 0 |
| `Carrier::Add`, `Slot::MoveHere` to show cargo | changes real records, saves and missions |
| CreateEntity on a DSBaggageResource's EntityResource as it is | a realized piece without a record |
| `DSPlayerTakeOverState` | copies the look of the local Sam |
| The local component's slots (+0x58..) for writing | they belong to Sam |

## 12. Pitfalls

- entity vt+0x80 is the **collision** switch (flag bit 14, sends MsgCreate/DestroyCollisionVolume), not visibility. Visibility is 0x14013A5C0(rcx entity, dl on). PROVEN
- A piece without an answer for its pose stays in the model's rest pose, which for the backpack and the Odradek is not how they are worn (section 10, joints of a piece).
- Our Animate detour also runs for the pieces. Look the entity up in the mod's table before touching a pose.
- Which pieces Sam shows depends on his model type (private room, body bag, jacket). The visible flag covers that; do not copy the tables.
- A passive backpack does not know about its cargo straps or covers: those are parts, so they come with the visible-part list.

## 13. Live probes, most important first

Pipe commands, all without a session: `gear list` (own pieces: resource, mount, place, `off_mm` / `off_deg` = error of probe 2), `players echo tomorrow` and then `gear bodies` (state and
error of every piece on the bodies), `gear components 254 <field>` (254 = the test body), `gear only backpack` (hangs only that name; `gear only all` ends it). Setting `[gear] on=0` switches it off.

Seen on 2026-12-25 with Sam and Tomorrow, pictures of both games at the same moment: 1, 5 (16 pieces on the back; put down, picked up, handed over and delivered shown within 0.3 s), 6, 7 (held, a punch, on the back, aimed, reloaded), 9 (below),
10 (left three times, once killed, and a load of both; no fast travel and no quit to the title). On 2026-12-26: 8 and 11 with ten outfits on Sam and ten on Tomorrow (caps 57 to 59, 77 to 81, 95, 96;
glasses 60 to 64, 84 to 88; the exoskeleton on and off, look 7): `gear bodies` told the same as the owner's game in all twenty, pictures show the ten on Tomorrow and two on Sam. The same for who joined after
a change. The same gear on all 43 characters: `bodies-anim.md`. Open: the other looks of the exoskeleton.
Cost with seven bodies, 150 pieces of gear and 78 of cargo, two games on one PC at 58 frames per second: the mod takes 1.7 ms of a frame (1.3 with one friend), the longest frame while 78 pieces came at once was
25.5 ms, while six players joined 28.5 ms, against 19 to 21 ms before.

1. **Passive copy**: with one Tomorrow body, make the copy of the backpack (5.1), spawn, attach to Backpack. Expected: visible on her back, follows for 5 minutes, `mgr+0x24290` unchanged, Sam's own backpack and
   cargo menu normal. Log the component list of the new entity. If it crashes: try with SkinnedModelResource only, then ArtParts, then section 5.3.
2. **Mount math**: log for all children of Sam: resource UUID, mover type, Link, Own, Local, flags. Compare `inverse(joint * helper) * World` with M. Error under 5 mm standing still.
3. **Lag**: run with the body; the piece must not trail the joint by a frame at update rate 6. If it does, update the pieces from the body's step.
4. **Lookup**: FindByUUID for the backpack, a weapon, an S/M/L/XL case and two variations on a guest without a save: right after joining, after a load, in the private room. Note which are 0.
5. **Cargo**: Sam with 15 pieces on the back, one on each arm and one in each hand. Send, rebuild on a body, compare pictures. Then walk and see how often M changes. `gear bodies` shows `net` per field and,
   under `from_table`, what was drawn without one, with its place seen from its parent. A player without a game that takes a piece shows the second way.
6. Rest poses: Odradek arm + head, pod with BB, boots. Which need a pose stream?
7. **Weapon**: equip, aim, reload, put away; log Link and Own each time. Shown on Tomorrow by the fallback joint: right place in the hand?
8. Settled: section 6, hats on other heads.
9. **Cost**: 7 bodies with 40 pieces. Frame time and entity count; then set the limits of section 10.
10. Remove the body: all pieces gone in the next frames, none left at the last place. Then save, load, fast travel and quit to title ten times with bodies loaded.
11. Exoskeleton: show the three types on Sam's body, apply variations 0..11, remove them again.
