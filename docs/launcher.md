# The launcher

`StrandedTogether2.exe` puts the mod into the game, makes and checks join codes, writes the settings and starts the game. Win32, Direct3D 11,
Dear ImGui. It never writes a save. The contract with the mod is in [architecture.md](architecture.md).

## For players

Extract the zip into a folder of its own (`StrandedTogether2.exe`, `st2.dll`, `winhttp.dll` stay together) and start `StrandedTogether2.exe`.

- **Host**: copy the join code, send it to your friends, press *Start and host*. The code stays the same until you press *New code*. You play on your own saves.
- **Join**: paste the code (a code that is already in the clipboard is filled in when you switch to the launcher), press *Join the game*. You play in the
  host's world; your own saves are never opened or changed. Your key bindings and options come along.
- **Session**: while the game runs: who is there, ping, who still lacks something of the world, and what to do about problems.
- **Settings**: your name, LAN mode, the game's folder, a problem report, *Remove from the game*.

A normal start from Steam is always the untouched game.

## What it does

| Step | How |
|---|---|
| Finds the game | Steam's folder from the registry, every library in `libraryfolders.vdf`, `appmanifest_3280350.acf` in each. The app list inside `libraryfolders.vdf` is not used, it can be out of date. Or a folder the player picks |
| Knows the build | `buildid` of the manifest. Another one than 23923251, an unreadable one or a waiting update is a warning, not a stop |
| Is in the way | files missing, game not found, Steam not running or not logged in, the game already running: said on the page, and Start is off |
| Installs | copies `winhttp.dll` into the game's folder when it is missing or different. Ours is known by the name `ST2_DIR` in it. A foreign one is only replaced after a question and kept as `winhttp.dll.before-st2` (`-2`, `-3`... when there is one already) |
| `st2.dll` | is copied into the instance folder and `ST2_DLL` points there: an accepted Steam invitation looks for it in that place |
| Starts | `DS2.exe -nolauncher` with `ST2_DIR`, `ST2_DLL`, `SteamAppId`, `SteamGameId` |
| Removes | deletes our `winhttp.dll`, puts the kept one back. A foreign file is left alone |

`%LOCALAPPDATA%\StrandedTogether2` is the instance folder. Beside the files of the contract the launcher keeps there:

- `launcher.ini`: its own choices, with the host's secret (`st2.ini` holds the friend's secret after joining, so it cannot live there).
- `reports\`: problem reports.

**st2.ini**: the launcher sets all keys of `[session]` and `[game]`; anything else in the file stays. Host: `redirect=0`, `start=continue`, `menu` or `session:<n>` (one of the mod's own saves).
Guest: `redirect=1`, `start=join`, always; `transport`, `host` and `port` come from the code. `token` is made at the first join and kept.

**A guest's options**: `game_settings.cfg` and `bindings.cfg` are copied from the real Documents folder into the sandbox when the real ones are newer. What a
guest changes while playing stays until he changes the real ones.

**Problem report**: `about.txt`, `st2.ini`, `status.json`, `st2.log`, `st2.prev.log` (the last 4 MB of each) and the text files of `crash\`. Removed: secret, token, join
codes, account numbers but for four digits, the Windows user name in paths. Never in it: saves, `launcher.ini`, and the crash dumps (`.dmp`), because
the secret can be in the memory they show.

## Command line

```
StrandedTogether2.exe --write-ini <dir> --role host|guest [--code <join code>] [--udp [port]] [--loopback]
                      [--name <name>] [--model <name>] [--players <2..16>] [--start continue|menu|slot:<type>:<n>|session:<n>]
```
Writes `<dir>\st2.ini` as a player would get it. For a host it prints the join code; the same folder keeps its code. Exit code 0, 1 (cannot write), 2 (wrong
arguments, nothing written). **A host's ini has `redirect=0`, like a player's: a test run has to set `redirect=1` itself before it starts a game.**

```
host=$(StrandedTogether2.exe --write-ini run/host --role host --loopback --udp 27031 | cat)
StrandedTogether2.exe --write-ini run/g1 --role guest --loopback --code "$host"
```
It is a program with a window: a shell only waits for it when the output is read (`| cat`, `$(...)`) or with `Start-Process -Wait`.

```
StrandedTogether2.exe --screenshot page.png --page host|join|session|settings [--mock <state>] [--scale 1.5] [--size 960x700]
StrandedTogether2.exe --screenshot <folder> [--scale 1.5]
```
Draws pages offscreen with made-up data; a wrong `--mock` prints the names. The second form draws all states and fails when a text did not fit or the layout is wrong.

## Code

`logic/` has everything but the window and is tested on made-up folders: `ini`, `json`, `steam` (Valve's files), `install`, `session` (settings, codes, st2.ini), `status`
(status.json to plain words), `report`, `system` (Windows calls), `launcher` (puts it together). `ui/`: `theme` (look and widgets), `app` (the pages), `mock` (made-up states),
`main` (window and command line).

A `winhttp.dll` lies beside the launcher and must never be loaded into it: static imports come from System32 only (`/DEPENDENTLOADFLAG:0x800`), and so does everything later
(`SetDefaultDllDirectories`).

```
cmake -S launcher -B build-launcher -G "Visual Studio 17 2022" -A x64
cmake --build build-launcher --config Release
ctest --test-dir build-launcher -C Release -j 12
```
