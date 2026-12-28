# Shots of the others: bullets, flash, sound (native/mod/features/shots.cpp)

DS2.exe build 23923251. Read in the code; what was also seen in the running game is marked **live**.

## A bullet

Every bullet of players and enemies passes one queue, `0x141FB5C70(_, request*)`, 32 a frame, one request for each pellet. The request (0x120 bytes):

| | |
|---|---|
| +0x00 i32 | kind, 0 a bullet; others are water, gas, fire |
| +0x04, +0x05, +0x06 u8 | kind of tracer, second tracer (0x45 none), kind of impact. They index tables without a check: < 0x46, < 0x29 |
| +0x08, +0x28 | shooter + 0x20, weapon + 0x20 (weak) |
| +0x70, +0x72, +0x74, +0x76 u16 | ids: weapon, ammo, projectile, attack. An unknown attack crashes |
| +0x78 f64[3], +0x90 f32[3] | muzzle, velocity with the spread |
| +0xAC, +0xB0, +0xB4, +0xB8 f32 | life in s, metres it flies straight, drop |
| +0x114 u32 | serial. The game sets it when it is 0, so a bullet of ours keeps its mark 0x5354xxxx |

`CreateBullet 0x141FB4140` makes one from ids for a neutral shooter (`*(0x14623FA50)+0x100`). Its "weapon id" is meant to show a flash too, but looks for an effect named `muzzle1`, which no weapon
has: always pass 0.

What a bullet does, and what is held back for ours:
- damage `0x141FB8B40(bullet, hit, info, float)`, only called from `0x141FB93F0`
- a second way for one that goes through a BT: `0x140AC2330(hit, attacker, weapon, serial, attack 0x239)`
- the noise of the hit that enemies hear: made in `0x141FBAA70` when bullet+0x4A0 is set

The update runs as a job of the engine: the detours only copy numbers.

## Flash and sound

Both belong to the **ammo** (`0x141FBEA60(_, id)`): +0x298 / +0x29C / +0x2A0 hash of the effect (standard, silencer, attachment), +0x2AC discharge, +0x2B0/+0x2B8 a list for launchers with several
muzzles, +0x2F8 / +0x300 sound (standard, silencer). The behaviour of the weapon chooses: vt+0x258(behaviour, u32* hash) only reads, so we ask it.

`0x141DE69E0(entity, &hash, 0)` plays such an effect from the entity's `ArtPartsEffectContainerResource`, 1 = started (**live**). So a friend's hung weapon keeps that resource (players_gear.cpp).
A weapon made a moment ago has no list yet (component = entity+0xD8, component+0xB0 is 0): the game reads through null, ask first.
Sam can carry two weapons of the same kind: the flash went to the one on his back (**live**). The shooter tells the number of the piece.

Sound: `s = 0x140AC6F80(sound, f64 place[3])`, `s->vt[0x90/8](s)`, `0x142697600(*0x14A1AE7A0, &s)`. After 114 shots no sound, bullet or entity was left over (**live**).

`0x1420292C0(behaviour)` runs once a shot, before the bullets, for launchers too. It also runs for all that builds, waters, burns or shines, all the time: only where vt+0x260 is not empty and
vt+0x168 is `0x142029300` something is shot. That is how a launcher's shot, which has no bullet, is told.

## Enemies

Bandits' shots go the same way, told by the game that thinks for them, 250 ms behind like everything else of them (**live**, two games, both directions: pistols, machine guns, shotgun with 10 pellets).
A copy that was stopped in the middle of an attack shoots on (**live**: 71 bullets in a minute). `0x141FA9850(weapon, ...)` works off the mark behaviour(weapon+0x21C0)+0x4D1 "fired in this frame"
for every kind of weapon, bullets, sound and flash alike: enemies.cpp takes the mark away when another game thinks for who holds it (weapon+0x338, weak). The gun on a bandits' vehicle hangs on the vehicle,
not on who fires it: his parent (+0x80) is asked as well.

## What lasts: beams, water, fire, gas, sparks

**Off by default** (`[shots] effects=1` turns it on, in the games of both; `shots glow 1` in a test). LIVE in one game, at the test body (`players echo`): the tip of the high-voltage rod (weapon 128) glows in the
picture, the charge of the maser pistol (59) and the jet of the water gun (204) are told and begun and end again, but the hands were outside the picture. Not tried: a second real game, a shooter who leaves
while an effect plays (`tests/live/shooters.py`), fire, gas and what ghost mechs and other enemies show (`tests/live/mech_weapons.py`). These two tests have not passed yet; both before it goes on by default.

They are effects of the weapon that begin and end, so they are not told shot by shot: each game looks every frame at what plays on its player's weapons and on those of the enemies it thinks for, and
tells the list when it changed (`kEvGlow`), again every so often while something plays. The others begin and end the same on their copy of the weapon. Nothing of it does damage: the attack is
made by the behaviour of the weapon, which a copy does not have.

A weapon has two tables of effects, both reached through the component c = *(entity+0xD8):
- the first at c+0xA8: names `*(*(+8)+0x18)` {i32 count, ptr entries}, what plays `*(+0x18)` 16 bytes each {i32 on, ptr one}, `*one` is null when it is over. `0x141DE69E0` begins, `0x141DE6A60(entity, &hash)` ends.
- the second, a list {i32 count, ptr entries} at c+0xE8, for beams, water and spray. `0x141DE6940(entity, &hash)` adds one as a component of the entity (+0xA0 count, +0xA8 list) with the entry's resource
  (vt+0x20 of the entry, component+0x30); component+0x50 is set when it is over, `0x140304280(component)` ends it.

Name of an entry: char* at +0x20, its hash (31 bits) 12 bytes before the text. What starts with every shot (`muzzle`, `discharge`) is left to the shots.

An enemy's weapon is looked at from the first sign of an effect on (0x141DE69E0, or 0x1420292C0 of something that does not shoot), and no longer than it shows something.

Not shown: the drops of the water gun (an object of its behaviour, +0x798). The mark a beam leaves where it ends (0x142006130) seems not needed: tools/re/ds2_archive.py finds no weapon with the beam behaviour in the game's files
(no resource of DSBeamWeaponBehaviorComponent or DSSingleShotBeamWeaponBehaviorComponent; two of the water gun, two flamethrowers, one sprayer, one maser gun).

## Empty shells

`0x142029DF0(behaviour, i32 which, u8 spread, float speed[3])` throws one out: the place is vt+0x180(behaviour, transform*, hole), hole = *(*(behaviour+0x30)+0x44). It puts a record of 0x80 bytes into the list
of `*(0x14623FA58)`: records at +0x80, count i32 +0x880, 16 at most, spin lock i16 +0x890. Record: u64 kind (ammo+0x28), f32 scale (ammo+0xE4), 4, 4.8, transform +0x18, velocity +0x60, turning +0x70.
The list is worked off without asking whether an entity was made, so the mod adds only while there is plenty of room for entities, and 8 records at most.
Told are place and velocity as seen from the weapon, up to 25 m, shown up to 15 m. The water gun, the maser pistol and the bola gun go through the same function, with a kind the list has no shell for: not told.
Seen on 2026-12-27 with a pistol, a machine gun and a grenade launcher: as many at the friend as told; revolvers throw none out, as in the shooter's game.

## Drums, magazines, rods and swords

These need nothing here. The rounds to be seen in a drum or a magazine are parts of the weapon (0x141FAB400 hides and shows them), the drum itself is a joint of it, and both come with the weapon (players_gear.cpp).
A swing is the pose of the body.
