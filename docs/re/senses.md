# What a friend's body does to the world, and the world to it

DS2.exe build 23923251, image base 0x140000000. Read statically; what was seen in the running game says LIVE.
PROVEN = read in code or data. LIKELY = conclusion from what was read. Untagged rows in a table are PROVEN.
Built as `native/mod/features/players_senses.cpp` (the rules without a game: `players_senses_rules.hpp`). Bindings: `tools/re/bindings/senses.json`.
A GUID here is the text of the archive tools. In memory its first three groups are little-endian numbers, the last eight bytes lie as written.

## 1. Answer

| What | How | Sent |
|---|---|---|
| Steps, landing, sliding | our bodies have no footstep component. When a foot comes down is read from the pose that arrives anyway, then the game's player of impacts is called with the shoe and the ground | nothing |
| Dirt, blood, tar, snow, wetness | the game knows how much of Sam each kind covers. The numbers are told and painted on the body with Sam's own paint component | table `kDirt`, 11 bytes |
| Hits, guard sparks, splashes, dragging | on Sam they are effect components that come and go. Their resource is told and made on the body | event `kEvEffect` |
| Face | every head has the game's face rig, which blinks and looks about by itself when two flags are set. The mouth is moved between the rig's animation and its joints | nothing |
| Plants | Sam's component for them, on the body | nothing |

## 2. Steps

**Playing one.** `Impact_Play` 0x1403BEA60 `(system, desc)` with the system at 0x14623DFC0 makes print, dust, splash and sound of one material on another. For one that is over by
itself the game then writes `u16 +2 = 0x101` and `u8 +0x241 = 1` into what it returns. One that lasts (a slide) is moved with `Impact_Update` 0x1403CFE10 every frame and let go with
`Impact_End` 0x1403CF940 `(it, 0)` and `u8 +0x241 = 1`. `Impact_Place` 0x14025C4E0 fills the place of a desc.

| Desc | What |
|---|---|
| +0x00 / +0x08 | the shoe's material / the ground's |
| +0x18 | 2 for one that lasts |
| +0x60 | the place, written by `Impact_Place` |
| +0x84 / +0x88 | speed of a landing / of a slide |
| +0xA5 | which sole: 0x40 is the left one |
| +0xA8 | no print |
| +0xC0, +0xC8 | parameters for the sound: `{String name, value}`, the value boxed by `Value_Box` 0x142076B30 |

Names: `SdParamFootMaterial` (the ground's u16 +0x20), `SdParamPlayerFootImpact_PartsType` (1 left, 2 right), `SlideType`.

**The shoe.** `DSPlayerFootstepImpactComponentResource` 7a5b2dad-2cd9-c649-bfbf-7a4c459351b8 has a material for each way to step:
+0x28 walk down, +0x30 walk up, +0x38 / +0x40 slow, +0x48 / +0x50 sprint, +0x58 / +0x60 crouched, +0x68 jump, +0x70 land, +0x168 silent up, +0x170 silent down.
The game takes them by speed: 2.0 and 3.4 m/s (0x140E8B940).

**The ground.** The ray gives entity, part and material. `Impact_Ground` 0x141CBDAD0 then puts in what lies there at that moment: water ([0x14623E3E0]), tar ([0x14623E3B0]), snow.
Height of a liquid: 0x142717BB0 `([0x1462669B0], const f64 pos[3], float* out, 1)`.
`Impact_Play` gives nothing back when the game has no entry for that shoe on that ground. LIVE: a foot that comes down always had one, a foot that is lifted hardly ever (earth, water).

**When.** A foot that carries stands still while the body moves on; a foot in the air is faster than the body. Down below 0.3 m/s + 0.35 of his speed, up above 0.5 + 0.75, measured over
30 ms. It is the same for every character, because all have Sam's joints 65/70 (ankles). One ray for each step and none between them, only for bodies within 40 m. A landing: over 0.2 s
without a foot on the ground, and faster than 2.2 m/s downward. Sliding: both feet go where the body goes for 0.2 s; then there is a ray every frame.

## 3. Dirt

`Player_DirtRate` 0x140EB2FB0 `(u8 kind)` is 0 to 1 for the local Sam, -1 without one.
Kinds: 0 water, 1 sand, 2 soot, 3 mud, 4 bruise, 5 blood, 6 tar, 7 snow, 8 hand marks, 9 fire, 10 burnt.

Paint lies in three textures of four channels: kind k is layer k / 4, channel k % 4. A brush is `float layer[3][4]; u32 op; float`, op 0 adds, 1 subtracts, 2 multiplies (`EPAINT_Operation`).
`MeshPaint_Fill` 0x1401224F0 `(component, brush)` does the whole model, `MeshPaint_Ready` 0x140123960 says whether it can. 0x140121700 `(component, 0, f64 at[3], float4 dir, float radius, brush, 0)`
paints a ball at one place; it is not used: how much is told, not where.
The component is made from Sam's own resource 0728f9d0-c267-d24c-b246-6df8e158c63d.
LIVE, each kind at its fullest: mud, blood, tar and snow show on Sam, Tomorrow and the ghost mech, and are gone when washed. Fragile and Deadman take none, their materials have no layer for it.
**Water shows on nobody**, and Sam's own number for it stays 0 while he stands in a river up to his chest: that he looks wet is not made with this paint. How it is made is not found.

## 4. Effects

An `EffectComponent` (rtti 0x144201860) has its resource at +0x30 and is ending when u8 +0x50 is set. They hang in the entity's list like all components (count +0xA0, array +0xA8).
The one-shot effects of the player are `EffectComponentResource`s in group 31126, listed in 31126/5551 (0c73a708-0b7b-ae4c-94cb-84387e7b322b) by an enum: 0 damage blood, 1 damage physical,
2 electric rod, 3 bullet blood, 4 bullet rubber, 5 stop at a rock, 7 drag, 9 shield, 14 kick, 17 strong splash, 24 guard, 25 guard broken, 26 guard with a weapon, 27 that broken, 28 whip,
29 and 30 slash, 34 vehicle grabbed by a hunter, 36 deadly rod.
The sender compares Sam's list from frame to frame, so nothing has to be hooked and an effect of a kind not listed here comes along too. The receiver makes it with `Entity_CreateComponent`
at the moment the body's pose shows it, and ends it with `Effect_End` 0x140304280 when it is over there.
**Where it is** does not lie in the resource: the game sets it on the component, `Effect_Place` 0x140304360 `(effect, float4x4* seen from the entity, 0)`, kept at +0x70 (columns, the place last).
Without it the blood is at the root, between the feet. So those twelve numbers are told too.

## 5. The face

The head's child entity has a `FacialRigModelComponent` (rtti 0x14420A1F0). u8 +0x25C: the eyes wander. u8 +0x265: it blinks by itself (every 4 s, 0.2 s long). An animation played on the
face writes both anew (0x14033B630).
Its update 0x140366E50 runs in jobs: 0x1403672D0 fills the channels from the animation, `Face_Blink` 0x14036AD60 `(rep, face, dt)` adds the blink to channels 10 and 11, then the joints are
made. Channels: `float* [rep +0x30] +0x118`, end +0x120. What `Face_Blink`'s hook writes after it is what is seen.
Every face has the same 173 channels, named in `Skeleton` 76655/0 (`AnimationChannels`): 10 and 11 `CTRL_L/R_eye_blink.ty`, **142 `CTRL_C_jaw.ty`** (the mouth opens), 153 `CTRL_C_jaw_openExtreme.ty`.
Those that speech moves are in `LipSyncCommonSettingResource` 74402/2: 49 to 52, 55, 56, 59, 60, 67 to 82, 93, 94, 142, 144, 149, 150; the plainest face has 142 alone (31235/9).

## 6. Plants

`VegetationCollisionComponentResource` c06feff5-1c5c-4943-a722-b848843453d4 (radius 1.5 m, no joint) works on any entity: made on the body, nothing else to do.
