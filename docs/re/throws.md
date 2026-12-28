# Grenades and rockets of the others (native/mod/features/throws.cpp)

DS2.exe build 23923251. Read in the code; what was also seen in the running game is marked **live**.

## Making one

All that is thrown or launched as an object is made by `0x141FF17D0(params*)`; what drives itself by `0x141FF1C50`, the same with 0x414 bytes of parameters (**live** for rockets and what they split into).

| | |
|---|---|
| +0x00, +0x08, +0x10, +0x18 | parameters of weapon, its first ammo set, ammo, projectile (id u16 at +0x20 of each; ammo+0x22 = its projectile) |
| +0x20, +0x28 | thrower, must be there; weapon or 0 |
| +0x30, +0x70 | f64[3] + f32[9] transform, f32[4] velocity |
| +0x84.. f32[3], +0x90 u32, +0x94, +0x98, +0xA0 f32 | factors, level, three values some weapons set |
| +0xA4 u8 | thrown by the player; 0 = the game marks it as one to run from |
| +0x130 i64, +0x150 i32, +0x178 f32 | target -1, target kind -1, factor 1 |

`0x141FF1640(params, thrower, weapon, 0, ammo)` fills it from ids. It crashes with unknown ids, and the making crashes when the projectile's resource (`0x141FC71B0`) is not loaded or not a
`DSThrowableResource`: all is checked first.

The throwable: +0x558 state (0 flying, 1 exploded, 2 taken away), +0x580 place of the bang (what follows it is **not** a rotation, **live**), +0xC0 mover. `DSMissileMover`: +0x480 the
velocity it drives at, vt+0xC8 sets one, vt+0xD0 tells it.

End: `0x141FEE810(throwable)` where it is (so it is put to the place first), `0x141FF1040` without a bang.

Those that lie and wait for a signal (weapons 62, 63, 65, 86, 93 to 95): the game keeps a list of them for each weapon (+0xB18, from ammo set+0x3B or ammo+0x162) and ends the oldest, so a friend's copy
would end the player's own. It gets there by `0x141F9A950(weapon, throwable)` only, which the mod does not let through for a copy. The copy then lies until its owner's game tells the bang, however long
that takes, or until he is gone. Without that function found they are not shared.

**What lies there is a state as well** (object type `kPlaced`): once such a grenade has come to rest, its owner's game keeps an object with the place and the last bit of its way. Who joins later, comes
from far away, or had a dark screen makes it anew from that: it flies those 30 cm again and sticks to the same wall. The object goes with the signal, or with its owner. Nothing is forgotten in a moment of
darkness or while the line is down, only when the host loads another world. LIVE with one game and a phantom: three were laid down, again after 700 m away and back, and gone with the signal (the game takes the own ones away when their thrower goes that far). A cut line was not tried.

Not shared: what carries cargo, calls a BT (219 to 226) or belongs to the story.

## What flies and does not go off (`native/mod/features/props.cpp`)

The Dollman (projectile 331, `DSDollmanMover`), the blood boomerangs (251, 252, `DSBoomerangMover`), the disc (332) and the electric pile (321, made by `0x141FFA2C0`) want the weapon
they come from, so they are not made again. Their owner tells where they are (object type `kProp`), the others lead a passive copy along that way. The same for what the sticky gun shoots
(`DSStickyGunBulletEntity`, made in `0x141FF7E60`) and the bola (`DSBolaGunRopeEntity`, `0x142007520`): both are children of their gun until they are shot, and are told of from 2.2 m on. Never seen, so that part is off unless `shot = true` is set under `[props]`.
LIVE with one game and a phantom, thrown by a command: the Dollman, both boomerangs and the pile fly at the double as well. The disc flies there too, up to 1.1 m off its way. Not told: the catapult's shell (322) and projectile 254.
Thrown by the command without the weapon they come from, 322 ends the game at `0x141FD116A` and 254 in `0x141FF17D0` (what it breaks into is not loaded), so the command refuses them.

Without an entity in flight, and not told: the thrown cover (253, `DSDeployCoverBehavior`), coating spray (228, 229), water gun (311 to 313).

Shared as well: grenades that pull (213, 214: each game pulls who is its own to move), the firework (328), thrown rods (232 to 246, a bandit's electric spear is 241) and the rockets of the bandits' vehicle (264, weapon 165; the thrower is the vehicle).

A thrower that is null crashes the making: a rocket can split when its thrower is gone. And who asks for one does not always take a null back: the rods' own `0x142026050` crashes (**live**), those that
split something do not.

## No harm

- the blast `0x142030850(behaviour)`: +0x50 the throwable; +0xD0 = 1 and return
- clouds `0x141EC0240`, `0x141EC1FD0(context, params)`: params+0x4E = 0. **Never** take away the attack id (+0): the cloud's update then reads through null
- a cloud attacks as a helper entity, made in `0x141FBE310`: remembered while a copy goes off
- what is left: `0x1406FD570(world, victim, params)`, all damage passes here. event = *(*(params+0x20)+0x18), source = *(event+0x50)-0x20

An enemy's copy may hurt the own Sam, and only him.

**Live** in two games: rockets that split, both ways; bandits' grenades and spears; the rockets of their vehicle.

**Live**, with the test body as thrower (`throws make <weapon> <ammo> <m/s>`): 29 kinds of grenades and rockets, blood, electricity, gas and fire around Sam, no damage to him, no crash.
