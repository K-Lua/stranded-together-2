# The launcher

`StrandedTogether2.exe` checks the files, makes and checks join codes, copies the host's saves, writes the settings and starts the game. Win32,
Direct3D 11, Dear ImGui. It never writes a save of the player and never writes, moves or deletes a program file. The contract with the mod is in
[architecture.md](architecture.md).

## For players

The zip's root is the game's folder: extract it there, so that `StrandedTogether2.exe`, `winhttp.dll` and `stranded_together_2` lie beside `DS2.exe`, and start
`StrandedTogether2.exe`. Started from anywhere else it shows one page: put these files into the game's folder, with a button that opens it.

- **Host**: copy the join code, send it to your friends, press *Start and host*, choose a save in the game's main menu. The code stays the same until you press *New code*.
- **Join**: paste the code (a code that is already in the clipboard is filled in when you switch to the launcher), press *Join the game*. The game waits in its
  main menu until the host's world is there and loads it by itself; your own saves are never opened or changed. Your key bindings and options come along.
- **Session**: while the game runs: who is there, ping, who still lacks something of the world, and what to do about problems.
- **Settings**: your name, LAN mode, a problem report, the switch for debug mode.
- **Debug** (only while the switch is on): the test with two windows, a start without friends, the logs, the folders.

A normal start from Steam is always the untouched game. To take the mod out, delete the three.

## What it does

| Step | How |
|---|---|
| Knows the game | `DS2.exe` beside the launcher. The build is `buildid` in Steam's `appmanifest_3280350.acf`, two folders up. Another one than 23923251, an unreadable one or a waiting update is a warning, not a stop |
| Not in the game's folder | writes nothing. Shows where the game is: Steam's folder from the registry, every library in `libraryfolders.vdf`, the manifest in each |
| Checks `winhttp.dll` | reads its version information: ours with the same version, ours with another one, somebody else's, missing, not readable. 0.1.0 had none and is known by the name `ST2_DIR` in it. Everything but the first is said on the page with what to do, and Start is off. A foreign file is the player's to move |
| Is in the way too | the folder cannot be written, Steam not running or not logged in, the game already running |
| Copies the saves | before every start as host, below |
| Starts | `DS2.exe -nolauncher` with `ST2_DIR`, `SteamAppId`, `SteamGameId` |

**What the game starts with**: its main menu, for host and guest. On the Host page the newest save can be chosen for one start, whichever of the game's own and the mod's it is, or
another one from a list. Each is shown with its play time, where that is known, and its date. The page says when another save of the same campaign was played clearly longer than the
newest, and when a file of a session is damaged, of another version or held by another program. After the start it is the menu again.

**Characters** come from `native/mod/characters.hpp`. Until somebody picks, a host is Sam and a guest is Tomorrow.

## Files

`<game>\stranded_together_2` is the instance folder. Beside the files of the contract the launcher keeps there:

- `launcher.ini`: its own choices, with the host's secret (`st2.ini` holds the friend's secret after joining, so it cannot live there).
- `backups\<date time>\`: copies of the host's saves.
- `local\host`, `local\guest`: the instance folders of the test with two windows.
- `reports\`: problem reports.

0.1.0 kept its files in `%LOCALAPPDATA%\StrandedTogether2`. When there is no `launcher.ini` yet, `launcher.ini`, `st2.ini` and `saves\` are copied from there once; the old ones stay.

**Very long paths**: the game cannot use paths of more than 260 letters. When a sandbox below the instance folder would get too long, it is in `%LOCALAPPDATA%\StrandedTogether2`
instead and `[game] sandbox=` in `st2.ini` says so.

**Copies of the saves**: the account folders (17 digits) below `Documents\DEATH STRANDING 2 - ON THE BEACH`, only when the size or time of a file is different from the last copy (`profile.dat` and `*.cfg` do not count: the game writes them in every run). A copy is
made as `<date time>.unfinished` and gets its name when it is complete. The newest five stay, the last one of each of the newest seven days that have one, and the oldest of all; only folders with such a name and our `backup.txt` in them are ever deleted. If
it fails, the player is told why and decides whether to start without one.

**st2.ini**: the launcher sets all keys of `[session]` and `[game]`; anything else in the file stays. Host: `redirect=0`, `start=menu`, `continue`, `session:<n>` or `session:old<n>` (a file of 0.1.0).
Guest: `redirect=1`, `start=join`, always; `transport`, `host` and `port` come from the code. `token` is made at the first join and kept.

**A guest's options**: `game_settings.cfg` and `bindings.cfg` are copied from the real Documents folder into the sandbox when the real ones are newer. What a
guest changes while playing stays until he changes the real ones.

**The test with two windows**: host left, guest right, over loopback, with a secret of its own, both with `redirect=1`. The host gets a copy of the player's newest save, or of all saves
in a folder he picked; it goes on from test to test until *Reset the copies*. The guest's game starts 8 seconds after the host's. *Close both games* ends the two
processes that were started, by their handles. After the launcher itself was closed it no longer has them: then the games have to be closed by hand.

**Problem report**: `about.txt`, `st2.ini`, `status.json`, `st2.log`, `st2.prev.log` (the last 4 MB of each) and the text files of `crash\`; with debug mode on also those of the two test
games. Removed: secret, token, join codes, account numbers but for four digits, the Windows user name in paths. Never in it: saves and their copies, `launcher.ini`, and the crash dumps
(`.dmp`), because the secret can be in the memory they show.

## Code

`logic/` has everything but the window and is tested on made-up folders: `ini`, `json`, `steam` (Valve's files, starting the game), `modfile` (whose `winhttp.dll`), `backup`, `session`
(settings, codes, st2.ini), `localtest`, `status` (status.json to plain words), `report`, `system` (Windows calls), `launcher` (puts it together). `ui/`: `theme` (look and widgets), `app`
(the pages), `graphics` (Direct3D), `main` (the window).

A `winhttp.dll` lies beside the launcher and must never be loaded into it: static imports come from System32 only (`/DEPENDENTLOADFLAG:0x800`), and so does everything later
(`SetDefaultDllDirectories`).

The player's program has nothing in it that he does not use. What tests need is in `launcher_tool.exe` (`tests/tool.cpp`):

```
launcher_tool.exe --write-ini <dir> --role host|guest [--code <join code>] [--udp [port]] [--loopback]
                  [--name <name>] [--model <character>] [--players <2..16>] [--start menu|continue|slot:<type>:<n>|session:<n>]
launcher_tool.exe --screenshot page.png --page host|join|session|settings|debug [--mock <state>] [--scale 1.5] [--size 960x700]
launcher_tool.exe --screenshot <folder> [--scale 1.5]
```
The first writes `<dir>\st2.ini` as a player would get it, and for a host prints the join code; the same folder keeps its code. Exit code 0, 1 (cannot write), 2 (wrong arguments,
nothing written). **A host's ini has `redirect=0`, like a player's: a test run has to set `redirect=1` itself before it starts a game.** The others draw pages offscreen with made-up data; a
wrong `--mock` prints the names. The last draws all states and fails when a text did not fit or the layout is wrong.

```
cmake -S launcher -B build-launcher -G "Visual Studio 17 2022" -A x64
cmake --build build-launcher --config Release
ctest --test-dir build-launcher -C Release -j 12
```
`tools/launcherrun.sh` is the hidden run with two real games: both with the ini the launcher writes, the guest's started by the launcher's own code.
