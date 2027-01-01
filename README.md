<p align="center">
  <img src="launcher/resources/logo.png" alt="Stranded Together 2" width="300">
</p>
<h1 align="center">Stranded Together 2</h1>
<p align="center">
  <b>Online co-op for DEATH STRANDING 2: ON THE BEACH</b><br>
  Windows · Steam · <a href="https://github.com/TrollTaylor/stranded-together-2/releases">Download</a> · <a href="https://github.com/TrollTaylor/stranded-together-2/issues">Known problems</a><br>
  Playing the first game? <a href="https://github.com/TrollTaylor/stranded-together">Stranded Together</a> is the mod for DEATH STRANDING DIRECTOR'S CUT
</p>
<p align="center">
  <a href="https://discord.gg/BSqjfUMKVg"><img src="https://cdn.simpleicons.org/discord" alt="Discord" width="32" height="32"></a>
  <a href="https://discord.gg/BSqjfUMKVg">Join the Discord Server</a>
</p>
<p align="center">
  <img src="docs/images/two-players.jpg" alt="Two players facing each other in the open world, the friend's name above his head" width="800">
</p>

Play the whole campaign together in one shared world. One player **hosts** and plays on their own save. The others **join** with a code and play in the
host's world: the same story, orders, cargo, enemies, roads, structures and vehicles. It is the successor of
[Stranded Together](https://github.com/TrollTaylor/stranded-together) for the first game, written anew and built for more than two players from the start.

> [!WARNING]
> **This is an early version.** All tests so far ran on one PC with several copies of the game; how it goes over Steam between different PCs is what we want to hear from you.
> Please [report problems](#report-a-problem). The launcher [copies your saves](#saves) before you host; a copy of your own in a safe place does not hurt.

## What you need

- DEATH STRANDING 2: ON THE BEACH on **Steam**, on Windows 10 or 11. Each player needs their own copy and their own Steam account.
- The **same version of this mod** and the same game version on every PC. It was made for game build 23923251; with another build the launcher warns you, and parts of the
  mod may stay off.
- No open ports: the connection goes through Steam. There is a LAN mode as well.

## Install

1. Download `StrandedTogether2-<version>.zip` from [Releases](https://github.com/TrollTaylor/stranded-together-2/releases).
2. Extract it **into the game's folder**, so that these three lie beside `DS2.exe`. In Steam: right-click the game, **Manage → Browse local files** opens that folder.

   ```
   StrandedTogether2.exe
   winhttp.dll
   stranded_together_2\
   ```
3. Start `StrandedTogether2.exe` there.

If Windows asks whether to replace a `winhttp.dll` that is not from this mod, skip it: another mod uses that file, and only one can be there. The file does nothing unless the game is started
from the launcher, so a normal start from Steam is always the untouched game.

- **Update:** the launcher looks for a new version when it starts and tells you. It is loaded and installed only when you press **Update**; the look can be turned off in the settings.
  Update together with your friends, because everybody needs the same version. Version 0.2.1 and older cannot do this yet: close the game and the launcher, extract the new zip into the same
  place and let Windows replace the files. That always works, too. If `StrandedTogether2.exe` is ever gone after an update, take it from `stranded_together_2\update\old`.
  Coming from 0.1.0: the launcher takes your settings and session saves over by itself; you can
  delete the folder it was in. Another mod's file that 0.1.0 had put aside is in the game's folder as `winhttp.dll.before-st2`.
- **Remove:** delete the three. The saves of your sessions (`stranded_together_2\saves`) and the copies of your saves (`stranded_together_2\backups`) are in that folder: keep them if you want them.

### Warnings from Windows and virus scanners

The files are new and not signed yet, so Windows may say "Windows protected your PC", and a virus scanner may call them suspicious or take them away. Version 0.1.0 of the launcher was
called `Wacatac.B!ml` by Microsoft Defender's cloud check, which is its name for a guess. You do not have to take our word for it: read the source in this repository, [build the
files yourself](#build-it-yourself), or wait for a signed version. The launcher goes online only to ask github.com for the list of versions and, when you press **Update**, to load one from there; nothing about you is sent. If you think a warning is wrong, you can
[report the file to Microsoft](https://www.microsoft.com/wdsi/filesubmission); that helps everybody after you.

## Play

<p align="center">
  <img src="docs/images/launcher-host.png" alt="The launcher's Host page with the join code, number of players and choice of character" width="640">
</p>

- **Host:** copy the join code, send it to your friends, press **Start and host**, and choose a save in the game's main menu. Give the code only to people you want in your world.
- **Join:** paste the code, press **Join the game**. Your game waits in its main menu for the host and then loads the host's world by itself. You need no save of your own, and your own
  saves are never opened or changed.
- **Character:** Sam and Tomorrow are the recommended ones. All the others can be picked too. Cutscenes always show Sam.
- **Suit:** Tomorrow wears what your Sam wears, in her own cut: suit, colours, cap, mask and glasses. Change it where the game lets you, with **Customize Look** at a delivery terminal. Everybody sees it. She makes none of
  Sam's noises and says none of his lines, except in cutscenes.
- **Two in one truck:** while a friend sits at the wheel and the truck stands still, walk up to it and press the button the game shows. The same button gets you off.
- **Session page:** who is there, their ping, and what to do about problems.

You can join at any time. After a lost connection you get what changed while you were away.

## Saves

- The **host** plays on their own saves, and the game saves as usual. What the others changed in the host's world is in those saves.
- Before every start as host the launcher copies your saves to `stranded_together_2\backups`, if a save changed. The newest five copies stay, the last one of each of the newest seven days you played,
  and the very first.
- To go back to a copy: close the game, **move** the folder with the long number out of `Documents\DEATH STRANDING 2 - ON THE BEACH` (do not copy over it, newer saves would stay in between), and copy the
  one from the backup there. When you host again, take the game's own Continue or Load Game in the main menu, not "Continue the session": that is the mod's own, newer save.
- The mod also saves the host's session by itself, a few minutes after something important changed. When that is newer than the game's own save, the first entry of the main menu is
  **Continue the session**, with the game's own Continue below it. The Host page of the launcher lists the others.
- The files are in `stranded_together_2\saves`, one for each line of play. Copy that folder too when you make a backup. Do not post the files: they hold names and account numbers of the
  people you played with.
- **Guests** do not save. What they build and deliver is in the host's world. What is their own (porter grade, likes, skills, training results, music, vehicle presets) is kept on their PC for each host's
  campaign, in `stranded_together_2\progress`.

## What works

"Real game" means copies of the game running side by side on one PC. Most of it was tested with two of them, some with three.

| | |
|---|---|
| Joining, loading the host's world, reconnecting, the host loading a save | works in the real game |
| Seeing each other: movement, gear, carried cargo, names, vehicles | works in the real game |
| Shots, muzzle flashes, tracers, grenades and rockets, of players and bandits | works in the real game, grenades that wait for a signal since 0.4.0. Nobody is hurt by a friend's shots or grenades. Not shown yet: water, fire, gas and electricity from weapons |
| Every player on the map, with name; everybody's markers and routes on everybody's map | works in the real game |
| Two players in one truck | works in the real game at rest and at normal speed, since 0.4.0. Getting off at speed works since 0.5.0. A truck that sinks was not tested |
| Cargo that a friend throws flies as smoothly as your own | works in the real game, since 0.4.0 |
| Tomorrow's suit follows the look chosen in the game's menus | works in the real game, since 0.4.0. A few suits are only close in colour |
| A friend's steps, dirt, health and what they are doing, likes for each other | new in 0.5.0, seen in one real game with simulated friends |
| A guest keeps their own grade, likes, skills, training results, music and presets | new in 0.5.0, seen with one real guest and a simulated host |
| Animals in the shelter, broken things, signs, hologram and music of structures | new in 0.5.0, host and guest seen one at a time |
| Tar pools, avalanches, friends' routes on the ground, a guest's cargo and gear kept for when they come back | new in 0.6.0, played by the contributors with two real games before the last fixes |
| Talks at a terminal, structures while they are built, slow motion, friends' lamps | new in 0.6.0, hardly played yet |
| Not shared yet: materials in store, the garage, the ship's place, carts, the voice of a friend's Sam | each game has its own, see the [issues](https://github.com/TrollTaylor/stranded-together-2/issues) |
| Cargo, orders, deliveries, facilities, story progress | works in the real game, with [known gaps](https://github.com/TrollTaylor/stranded-together-2/issues) |
| Structures, roads, ropes and ladders, vehicles, weather, voidout craters | works in the real game, with known gaps |
| Bandits, ghost mechs, BTs, boss areas | works in the real game, with known gaps |
| Travelling to the other map, together or apart | works in the real game. A story scene on one map does not hold up a player on the other |
| Three real games | one run of 23 minutes without a failure |
| Four to eight players | tested with two real games and six simulated players |
| Steam connection between two PCs | in, and two players have used it between two PCs; our own tests ran over the local network of one PC. [Tell us how it goes](https://github.com/TrollTaylor/stranded-together-2/issues/new) |

0.6.0 was released without a test of our own in the real game. Most of its new parts come from [two contributors](https://github.com/TrollTaylor/stranded-together-2/pull/41), who played with a host and one guest, also over Steam between two PCs; the newest parts and our fixes after the review only passed the automated tests. The long test with two real games and six simulated players was last done for 0.3.0, in two parts of 14 and 6 minutes, without a failure.

## Report a problem

1. In the launcher: **Settings**, make a problem report. It holds logs, settings and the names of the players. Join codes and saves are left out, and account numbers are cut to their last four digits.
2. Open an [issue](https://github.com/TrollTaylor/stranded-together-2/issues/new): what you did, what happened, how many players, host or guest. Issues are public, so look into the report before you attach it.

## Build it yourself

Windows 10 or 11, Visual Studio 2022 with C++, CMake 3.24, Python 3.10, Git Bash.

```
tools/build.sh              the mod and its tests (build/)
tools/package.sh            launcher + mod, tested, as a zip (dist/)
```

`tools/re/genbindings.py` needs the game's own `DS2.exe`. Its result, `native/mod/bindings.gen.inc`, is part of the repository.

| | |
|---|---|
| `native/core`, `native/net` | shared objects, links, Steam and UDP. Knows nothing of the game |
| `native/mod` | the mod, `winhttp.dll`; one file per feature in `features/` |
| `launcher` | `StrandedTogether2.exe` |
| `testenv` | runs several real games hidden and silent, and puts everything back |
| `docs` | [architecture](docs/architecture.md), [launcher](docs/launcher.md), [test environment](docs/testenv.md), [open work](docs/open-work.md), what was found in the game (`docs/re`) |

## License

[GPL-3.0](LICENSE). Uses [Dear ImGui](https://github.com/ocornut/imgui) (MIT) and [MinHook](https://github.com/TsudaKageyu/minhook) (BSD 2-Clause).

If you use code from this mod, you must credit it: see [NOTICE.md](NOTICE.md).

A fan project, not affiliated with Kojima Productions or Sony Interactive Entertainment. You need your own copy of the game.
