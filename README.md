<p align="center">
  <img src="launcher/resources/logo.png" alt="Stranded Together 2" width="300">
</p>
<h1 align="center">Stranded Together 2</h1>
<p align="center">
  <b>Online co-op for DEATH STRANDING 2: ON THE BEACH</b><br>
  Windows · Steam · <a href="https://github.com/TrollTaylor/stranded-together-2/releases">Download</a> · <a href="https://github.com/TrollTaylor/stranded-together-2/issues">Known problems</a>
</p>
<p align="center">
  <img src="docs/images/two-players.jpg" alt="Two players facing each other in the open world, the friend's name above his head" width="800">
</p>

Play the whole campaign together in one shared world. One player **hosts** and plays on their own save. The others **join** with a code and play in the
host's world: the same story, orders, cargo, enemies, roads, structures and vehicles. It is the successor of
[Stranded Together](https://github.com/TrollTaylor/stranded-together) for the first game, written anew and built for more than two players from the start.

> [!WARNING]
> **0.1.0 is an early test version. Back up your saves before you host** ([how](#back-up-your-saves)). The mod does not make a backup for you.
> It has been tested on one PC with several copies of the game, and **not yet over Steam between two PCs**. Expect problems, and please
> [report them](#report-a-problem).

## What you need

- DEATH STRANDING 2: ON THE BEACH on **Steam**, on Windows 10 or 11. Each player needs their own copy and their own Steam account.
- The **same version of this mod** and the same game version on every PC. It was made for game build 23923251; with another build the launcher warns you, and parts of the
  mod may stay off.
- No open ports: the connection goes through Steam. There is a LAN mode as well.

## Install

1. Download `StrandedTogether2-<version>.zip` from [Releases](https://github.com/TrollTaylor/stranded-together-2/releases).
2. Extract it into a folder of its own, **not** into the game's folder. Keep the files together.
3. Start `StrandedTogether2.exe`. Windows may say "Windows protected your PC", because the program is not signed: **More info → Run anyway**.

The launcher finds the game and puts one small file, `winhttp.dll`, into its folder. That file does nothing unless the game is started from the launcher, so a normal
start from Steam is always the untouched game. **Settings → Remove from the game** takes it out again.

## Play

<p align="center">
  <img src="docs/images/launcher-host.png" alt="The launcher's Host page with the join code, number of players and choice of character" width="640">
</p>

- **Host:** copy the join code, send it to your friends, press **Start and host**. Give the code only to people you want in your world.
- **Join:** paste the code, press **Join the game**. The host has to be playing already. Your game loads the host's world by itself. You need no save of your own, and your own saves are
  never opened or changed.
- **Character:** Sam, or Tomorrow in the porter suit. Cutscenes always show Sam.
- **Session page:** who is there, their ping, and what to do about problems.

You can join at any time. After a lost connection you get what changed while you were away.

## Saves

- The **host** plays on their own saves. The game saves as usual, and that save holds everybody's progress.
- The mod also saves the host's session by itself, a few minutes after something important changed. These saves are two files of the mod's own, outside the game's save list. If you
  have some, the Host page lets you choose what to continue from. The game's own menu does not show them.
- **Guests** do not save. Their progress is in the host's world.

### Back up your saves

Copy this folder to a safe place before you host: `Documents\DEATH STRANDING 2 - ON THE BEACH`. If Windows keeps your documents in OneDrive, look in `OneDrive\Documents`.

## What works

"Real game" means copies of the game running side by side on one PC. Most of it was tested with two of them, some with three.

| | |
|---|---|
| Joining, loading the host's world, reconnecting, the host loading a save | works in the real game |
| Seeing each other: movement, gear, carried cargo, names, vehicles | works in the real game |
| Cargo, orders, deliveries, facilities, story progress | works in the real game, with [known gaps](https://github.com/TrollTaylor/stranded-together-2/issues) |
| Structures, roads, ropes and ladders, vehicles, weather, voidout craters | works in the real game, with known gaps |
| Bandits, ghost mechs, BTs, boss areas | works in the real game, with known gaps |
| Travelling to the other map, together or apart | works, but a story scene while you are apart may leave a [black screen](https://github.com/TrollTaylor/stranded-together-2/issues/1) |
| Three real games | one run of 23 minutes without a failure |
| Four to eight players | tested with two real games and six simulated players |
| Steam connection between two PCs | written, [**not tested yet**](https://github.com/TrollTaylor/stranded-together-2/issues/2) |

The last long test with two real games ran for 18 minutes without a failure.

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
| `native/mod` | the mod inside the game; one file per feature in `features/` |
| `native/proxy` | the small `winhttp.dll` that loads the mod, or does nothing |
| `launcher` | `StrandedTogether2.exe` |
| `testenv` | runs several real games hidden and silent, and puts everything back |
| `docs` | [architecture](docs/architecture.md), [launcher](docs/launcher.md), [test environment](docs/testenv.md), [open work](docs/open-work.md), what was found in the game (`docs/re`) |

## License

[GPL-3.0](LICENSE). Uses [Dear ImGui](https://github.com/ocornut/imgui) (MIT) and [MinHook](https://github.com/TsudaKageyu/minhook) (BSD 2-Clause).

A fan project, not affiliated with Kojima Productions or Sony Interactive Entertainment. You need your own copy of the game.
