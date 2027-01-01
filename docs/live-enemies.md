# enemies: what was written and what to prove live

Bandits work live between a host and a guest: the same ids, places, movements, weapons in hand, wounds, deaths, knock-outs, alarms, revivals, vehicles and handovers, and a player who
leaves or dies. A boss area with its catcher works too: one catcher at one place, tar, rain, damage from both sides, death and end. So do ghost mechs, animals, and the BTs of the open world. How it works in the game is in docs/re/enemies.md. Below is what it covers and what is still open.

What it covers:
- Sneaking kinds (bandits, armed survivalists, ghost mechs, drones, mech dogs/bikes/soldiers, Neil soldiers) have one simulating owner. Everybody else holds a copy whose brain and mover are off. It stands where the owner's does, with the same joints and the same weapon in hand. Hits on a copy go to the owner.
- The bosses with that kind of brain (catchers seen live; Higgs, MechOctopus and RedSamurai have it by the code) and animals as well. A boss goes to the next player who fights it after 15 s, so that nobody is safe beside it; after 3 s when the one it has is more than 50 m away and does nothing to it.
- BTs, hunters and EwMine think in every game. Life is lowered to the owner's value and death is shared. A BT of the open world is drawn where its owner has it.
- Camp alarms, resets and revivals, and the start of BT boss areas, are shared.
- The host hands an enemy to the player who is nearest, hit it, or stands in its view. From then on it is a real enemy in that player's game, so it can notice and attack him there.
  Until then he does not attack that player. Two who fight the same one: it goes to the other when he is clearly nearer, after 8 s. A bullet for one player hurts whoever stands in its way.

Switched off in 0.5.0, complete in the code, because no two real games have run them (constants at the top of enemies.cpp, the same in every game):
- `kTurnsAtOnce`: an enemy goes at once to the player he would turn to if he saw everybody, and is as alarmed there. Off: as in 0.4.0, to who fights him after 3 s, to who is clearly nearer after 8 s, to who is 15 m nearer after 10 s.
  One real game and a player without one: a drone turned and hit at once; a bandit turned, and had not hit within 45 s, one of the game's own knocked the player out after 37 s. One try each: `build/round5/enemies/one_bandit.py` was to measure it.
- `kShareMade`: enemies made in the middle of play (MADE IN PLAY below) and support hunters are one for all. Off: as in 0.4.0, each game has its own. One real game: a copy of another player's mech dog and a support hunter, both good.
  The danger with two: a mission that makes its own in each game more than 20 s apart would have both in both. Bringing a setup that is not in memory (`RootOf`) has never run.
- With them on, run tests/live/enemies_alone, then the two-game tests below. enemies_alone and enemies_made need them on.

Not covered:
- Reinforcements, drones, mech dogs and bikes made by a mission, and support hunters: each game has its own (see above).
- Chiral creatures: the one met has neither the brain that could be switched off nor the part that takes damage; each game has its own at the same place.
- Rescued NPCs and the Magellan belong to missions and scenes, and those are shared by the campaign. The game has a content type for rescued people (56) and nothing else of their own: no class, no setup in the archive.
- Shots, muzzle flashes, grenades and rockets are shared since 0.3.0 ([shots](re/shots.md), [throws](re/throws.md)). Seen in two real games, both ways: bandits' pistols, machine guns, shotguns, grenades and spears, and the rockets of their vehicle. Not yet seen: ghost mechs' weapons.

## Design

OBJECTS
- kEnemyView=33, made(player,0), 2 Hz (4 Hz with kTurnsAtOnce): ids awake in that game plus bits sits at the wheel / engaged / noticed / down / thinks for itself, and the distance.
- kEnemy, id = hash(type, spawn GUID, NameHash); unique bosses by kind, a lone catcher by territory. Created by the host from views. The owner writes f0 static, f1 pose, for a driver that of the vehicle and its common name (10 Hz with others within 500 m, else every 1.5 s, only when moved), f2 gauges as fractions of max and how alarmed he is (0 calm .. 4), f3 life (serial, defeat, place, killing hit), f4 joints (every 100 ms for players within 60 m of it, 250 ms within 150 m, only when they moved), f5 where its weapons hang, f6.. more joints. A body with more than 80 joints is told in parts of 80 (f4, then f6 and on), each with its own time, once every game has said that it knows of them (event 236); until then whole, and not at all when it does not fit: a boss with 187 joints lost the end of the list, and his tentacles stood out straight.
- kCamp and kBoss, host-owned: phase, alarm/revive/reset serials, who asked for the reset; active area, start serial.
- kMade=70, host-owned, id = the enemy's: one that a game made in the middle of play, without a spawn point's name. f0 kind, SpawnSetup, the entity's GUID, whose game made it, where; f1 which entity it is in the games that made it as well.

EVENTS (kEvEnemy)
Hit to the owner (the host forwards it if ownership moved). To the host: defeat, camp phase, revive/reset ask, area start/end, "this is another one" for a BT or boss that stands where the table has a dead one, "made here" and "taken away" for one made in play. A revival or reset asked by a guest carries a number and is said again after a reconnect within a minute; the host serves each number once.

OWNERSHIP
The host decides twice a second among players whose view holds the enemy. An enemy attacks only the player whose game thinks for him. With kTurnsAtOnce he is handed to the one he would turn to if he saw everybody (`TurnsTo`): the nearest, counted nearer when he hit him, stands before his eyes, or is the one already noticed. Somebody else must be a clearly better aim (0.7 of the distance), and he stays at least 1.5 s where he is, 5 s once he has noticed somebody, so he does not go back and forth. How alarmed he is goes with him: he does not have to notice anybody first. Without anybody to turn to, the nearest wins if 15 m nearer and the owner has held him 10 s. Quiet camps are measured from their middle. BTs move only when the owner no longer has them, or to the player they are at. A boss goes round among those who fight it or stand within 50 m, 15 s each, the one who waited longest first; a dead player gives it up at once. Passengers go to who has the driver; a driver goes only to a player in whose game he sits at the wheel, unless his owner is gone. A player whose line is down owns nothing.

MADE IN PLAY (with kShareMade)
A hook where the game finishes an entity (EntitySpawnBody) keeps from which SpawnSetup it came. One without a spawn point's name whose brain can be switched off is told to the host. What two games made from the same setup within 20 s and 80 m (an alarm rings in every game) is one enemy with a body in each. Every other player within 250 m gets one made from the same setup under the same GUID, 3 s later, unless his own game makes it by then. A setup that is not in memory there is brought by its kind (`RootOf`). From there on it is an enemy like any other. The row goes when nobody has it any more for 10 s, 60 s after its death, or when the game that leads it takes it away.

EVERY FRAME
Before() compares each local enemy with the table and corrects the difference; nothing is replayed. Down in the table but standing here: a last hit is queued in its damage component, three tries, then counted. Down here, or further down than the table has it (knocked out, then tied up or killed): the owner publishes, others ask the host. The rules are in enemies_rules.hpp and tested by tests/enemies_tests.cpp.

HOOKS
Damage queue, defeat, camp revive, revive all, camp reset, and the function that switches a brain on again. They copy under a small mutex; the work is done in Before.

LATE JOIN
The table arrives in full. Dead enemies are felled once they are awake locally. Revive and reset serials are adopted because the host's world already contains them; a running alarm or boss area is applied.

CONFLICT
Death wins, except after a revival with a higher life serial. The host takes ownership before writing, so the epoch voids late updates. Camp phase is the maximum over players simulating a member; an alarm is applied once per serial. A mission step asks for a revival or reset once from each game: the first is served, and the first ask of every other player for that camp within ten minutes is taken for the same step, the host's own included, unless an order was started more than 5 s after the first ask: then it is a new one. In the 4 s after a revival a stale "dead" from another game is not believed, a kill in that time is. A guest's "all camps" is refused.

LOST LINE
What each enemy was when the line broke is kept while the world stays the same, and defeats are recorded on. Who fell meanwhile is told after the reconnect, unless the table has begun another life for him; also when his body is gone by then. A death the owner told while the host was handing him over is refused by the host (old epoch) and told again. The game waits with everything until the host's whole table is here (about 1.5 s). A camp with bodies that are alive in the table is stood up once, and again after five minutes; those that stay different are counted in 'zombies'.

BOSSES
The row of a boss area's boss goes when the area starts again; that of Higgs, MechOctopus and RedSamurai when nobody has seen them for 5 s (dead: 60 s). A new one in a game that saw the last one die asks for a new row.

RELOAD
All game pointers are dropped when g_world.serial changes and re-found by the world's slot tables, which are also checked before every use. A save loaded on the host clears the table; an area change does not. Leaving the session switches frozen brains back on. A departed or loading owner's enemies go to a viewer, else the host.

8 PLAYERS
No code knows a player count. Relevance stretches updates by distance (full under 150 m, about 2.7 s beyond 400 m or in the other area).

UNNAMED
Two that share one name, and those without a name whose brain cannot be switched off, stay each game's own and are counted.

## Probes

Seen live with a host and one guest on 2026-12-24, all of them with equal hashes in both games at the end:

- **Knocked out by one, killed by the other**, both ways round, and all by one: dead in both within 1.7 s, still dead 40 s later (13 at once; bodies in the pictures of both games).
- **Killed while the host hands him over** (20 to 160 ms after the kill): 2 of 8 were refused and told again, all 8 dead in both within 1 s.
- **Line down in a fight** (host's process stopped for 17 s): three killed before the guest noticed and three after: dead in both 0.8 s after the reconnect. Twice, at the same camp.
- **Killed right after a revival** by somebody who does not own them: 8 of 8 dead in both, and 40 s later.
- **The same step from two games**, and a guest's reset: the second ask is not served, who was killed in between stays dead.
- **Truck**: the same 'ride' in both, the driver changes hands only when he sits at the wheel in the other game too.
- **Late join**: killed after the world was sent and before the guest was in it, one of them knocked out before: dead in both.
- **The host loads an older world** (`save`, four more killed, `save load`): the guest fetches it again; who was dead in it is dead in both, the four stand in both.
- **Alarm of a camp left behind**: with nobody near the phase falls from 4 to 2 and stays there, to 1 when they are back, equal in both. A second alarm reaches the other game again.
- **Boss area** 'enemies boss near' (places: docs/re/enemies.md, 9), started once by the host and once by the guest: tar, rain and catcher in both, hits from both sides add up (80000, 71000, 64000),
  killed by either side he is dead in both and the area ends in both 10 s later. Started again, he has his full life. A player he kills is out; when he comes back while the other still fights,
  the area starts for him again.

- **Ghost mechs**, woken by the fact of their camp (docs/re/enemies.md, 9): the same ones, 0 to 0.5 m apart standing and up to 1.6 m walking, killed by either player and down in both 0.05 to 0.11 s later.
  One shot the host down.
- **BTs of the open world**, 31 in the rain around station 12311: the same ones at the same places, killed by either player and gone in both within 0.2 s, the other 29 untouched. A player who was caught beside his friend
  came back through the Seam, and both had one crater.

Seen live with a host and one guest on 2026-12-27, copies measured against the original in the owner's game at the same moment of the session:

- **Walking, aiming, striking, weapons**: a bandit runs and swings his electric pole in both games at the same time (pictures). Place: calm median 0.01 m, 95 of 100 within 0.05 m; in a fight 0.02 to 0.11 m and 0.17 to 0.37 m; heading within 5 degrees, 7 in the worst
  run. Hands and feet 5 to 14 mm off standing; about 0.2 m for those who run 60 to 150 m away, whose joints come four times a second.
- **Catcher**: one place in both (median 0.02 m in the fight, 0.11 m walking), led by the one and then by the other, 5000 from each player taken off in both, dead in both, area ended in both.
- **An animal** (koala): one place in both, killed by the player who does not lead it, dead in both.
- **Deng**, the big ghost mech, with four soldiers: median 0.07 m apart, same stance (pictures). Killed by the host: dead in the table, and none stood in the guest's game 4 s later. In the host's he is put away by the game itself 5.4 s after his death, and only his weapon lies there.
- **Knocked out, then hurt by both players**: the life falls by both, dead in both.
- **A crewman who has no seat in the other game** goes along with the vehicle there (measured only, no picture).
- **Cost** with 25 bandits: this feature 0.07 to 0.25 ms of a frame and up to 0.06 ms for the joints on the threads that animate, the same with eight players (six of them without a game); the whole mod 1.8 to 2.7 ms at 30 frames a second. The joints of all enemies a game leads
  come to 2 to 3 KB/s calm, and 12 KB/s in a fight close by, for each player near them. Once, on arriving at the camp while the PC was compiling, both games stood still for a second or two and a frame of this feature took 2.2 s. The likely cause is gone since: the game's thread waited for locks that threads of the animation held; now it goes on and tries again with the next frame. A part of the
  frame that takes more than 100 ms is named in the log; the longest since was 59 ms.

Seen live on 2026-12-28 in one game, with players without a game who lead enemies:

- **An enemy of another player's turns to the one who comes**: a drone led by a player 90 m away is this game's when the player stands before it, and has hit him by then; one that was this game's all the time took 5.9 s.
  A red samurai turns the same way.
- **The kinds the finished save does not have**, made by hand: mech dog, drone, mech bike, Neil, Higgs, red samurai, mech octopus: seen by the mod and led. All but the bike, which had left, and Neil, who loses 5000 of 32000 life at most with one blow, were killed.
- **Made in another player's game**: a mech dog stands here 3.3 s later, held still where the other has it, goes on here when he leaves, and falls when killed.
- **Support hunter**: this game's own, a copy while the other player leads him (picture), and gone after his time.
- **Tied up**: a bandit tied up stays so for all of 12 s, and the camp stays calm.

Not seen yet:

- **An enemy goes over to the other player who fights it**, when that one is clearly nearer
  - do: Both hurt one bandit; the owner walks 20 m away, the other stays beside it.
  - expect: The owner changes once within 10 s; it attacks the nearer player and does not go back and forth.
- **A bullet for one player hurts another who stands in its way**
  - do: One player between a shooting bandit and the player he shoots at.
  - expect: His life falls in his own game, once for each bullet.
- **Everything of 2026-12-28 between two real games**
  - do: tests/live/enemies_camp, _kinds, _made, _mechs, _quiet, _area, _join and _crew, through the queue.
  - expect: They pass. 'defeat_failed' stays 0; the log says nothing about '<kind> does not fall'.
- **Who starts his game in the middle of a BT area** (code of 0.4.0, nothing new in 0.5.0)
  - do: tests/live/enemies_join.
  - expect: The same fight with the same boss, and he can end it for both.
- **A dead player comes back into a running boss area** (before the last change his game showed no catcher; cause: docs/re/enemies.md, BTs)
  - do: 'enemies boss near' on the host at (-690, 960, 143). The guest lets the catcher kill him and comes back; the host stays. Then 'enemies territories' in both, and a picture from the same place.
    Ask the guest's game for 'craters state' at once when his status says phase world, and again every few seconds.
  - expect: Active in both, the bosses of the two games within 150 m of each other, a catcher in the guest's picture. 'bosses_fetched' at most a few. 'craters state' in the guest's game: the crater is there
    with open false from the first answer on until the fight is over, and his counter 'held_on_return' (craters) is 1 or more. If it is 0 and the crater is open, the game opened it past our hold.
    After the kill it opens in both once everybody is out of it. No structure goes before that.
- **Caught again at the same place, in the same fight**
  - do: As above, and let the catcher kill the guest a second time there. Take the time from phase dead until he stands in the Seam (state bit 10) both times. Cargo lies around the place.
  - expect: 'again' (craters) is 1 in his game, still one crater under 'here'. The second way into the Seam is not about 10 s longer than the first, and the cargo is damaged as the first time.
- **A real shot by the host at a bandit the guest owns**
  - do: As the guest's shot, which works (aim with LT held, then RT). So far the host's side was only tried with 'enemies hit' and 'kill'.
  - expect: Life falls in both, once.
- **More than two games**
  - do: Three games or more at one camp; compare 'enemies hash' and places in all of them.
  - expect: Equal, one owner per enemy.

## Still open

- Once, for a moment, one enemy of 24 was 17 m off in the other game; it was right at the next look, 12 s later. The cause was not found; a vehicle put in place by teleport is likely.
- The one-time camp revival also raises members that are dead in the table. They are felled again, which may count as extra kills in that game's mission.
- Shared alarm: the camp's members may already have copied the local player's place before the mod overwrites it (vt+0x130 was not read; 0x141be27a0 only copies the camp's own place).
- Felling a copy may be refused by special kinds (undying bosses, BTs, restrained or captured enemies). After three tries it stays standing and active in that game; see the counter defeat_failed.
- An attack already under way when a brain is switched off may still finish.
- A BT goes after the player who owns it; what it does to the other one is his own game's. An enemy cannot target a player who is not its owner; it has to be handed over first.
- An enemy in a vehicle that a player built is not followed by the enemies feature: its number means something in one game only. It needs the key of the row that world_vehicles.cpp has for it.
- The mission may count an enemy twice who is knocked out and then killed, as in the game itself.
- Two enemies with one name stay each game's own. None was met.
- Neil's soldiers (type 49) are not tied to a camp, so a camp revival does not clear their death in the table. The camp field in their info record is not confirmed.
- Which threads the hooked functions run on is only known for the brain's (AI workers). The hooks only lock, look up, copy and queue.
