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

Not shown: empty shells, the turning drum of revolvers, beams, water, fire, gas, the swing of rods and swords.
