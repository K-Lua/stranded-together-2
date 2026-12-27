# The launcher

`StrandedTogether2.exe` checks the files, makes and checks join codes, copies the host's saves, writes the settings and starts the game. Win32,
Direct3D 11, Dear ImGui. It never writes a save of the player, and the only program files it ever replaces are the mod's own, in an update that the player asked for. The contract with the mod is in
[architecture.md](architecture.md).

## For players

The zip's root is the game's folder: extract it there, so that `StrandedTogether2.exe`, `winhttp.dll` and `stranded_together_2` lie beside `DS2.exe`, and start
`StrandedTogether2.exe`. Started from anywhere else it shows one page: put these files into the game's folder, with a button that opens it. Without
`winhttp.dll` beside it, as when it is opened inside the zip, the page says to extract the whole zip.

- **Host**: copy the join code, send it to your friends, press *Start and host*, choose a save in the game's main menu. The code stays the same until you press *New code*. It appears only once Steam
  is logged in, because it holds the account; in LAN mode only while this PC has the chosen address.
- **Join**: paste the code (a code that is already in the clipboard is filled in when you switch to the launcher), press *Join the game*. The game waits in its
  main menu until the host's world is there and loads it by itself; your own saves are never opened or changed. Your key bindings and options come along.
- **Session**: while the game runs: who is there, ping, who still lacks something of the world, and what to do about problems.
- **Settings**: your name, LAN mode, looking for new versions, a problem report, the switch for debug mode.
- **Debug** (only while the switch is on): the test with two windows, a start without friends, the logs, the folders.

When there is a new version, a card on the Host and Join page says so. *Update* loads it, puts it in place and starts the launcher again.

A normal start from Steam is always the untouched game. To take the mod out, delete the three.

## What it does

| Step | How |
|---|---|
| Knows the game | `DS2.exe` beside the launcher. The build is `buildid` in Steam's `appmanifest_3280350.acf`, two folders up. Another one than 23923251, an unreadable one or a waiting update is a warning, not a stop |
| Not in the game's folder | writes nothing. Shows where the game is: Steam's folder from the registry, every library in `libraryfolders.vdf`, the manifest in each |
| Checks `winhttp.dll` | reads its version information: ours with the same version, ours with another one, somebody else's, missing, not readable. 0.1.0 had none and is known by the name `ST2_DIR` in it. Everything but the first is said on the page with what to do, and Start is off. A foreign file is the player's to move |
| Is in the way too | the folder cannot be written, Steam not running or not logged in, the game already running |
| Copies the saves | before every start as host, below. The page counts the files and offers to start without the copy, or not at all. It goes on while the window is minimized |
| Starts | `DS2.exe -nolauncher` with `ST2_DIR`, `SteamAppId`, `SteamGameId` |

**What the game starts with**: its main menu, for host and guest. On the Host page the newest save can be chosen for one start, whichever of the game's own and the mod's it is, or
another one from a list. Each is shown with its play time, where that is known, and its date. The page says when another save of the same campaign was played clearly longer than the
newest, and when a file of a session is damaged, of another version or held by another program. After the start it is the menu again.

**Characters** come from `native/mod/characters.hpp`. Until somebody picks, a host is Sam and a guest is Tomorrow. While Tomorrow is picked, the Host and Join
pages and the test with two windows offer the colour of her suit; it is `[session] suit=` in `st2.ini`, empty for "like your own suit". The choice is
hidden while the launcher has no colours to offer (`ui::App::suits`).

## Files

`<game>\stranded_together_2` is the instance folder. Beside the files of the contract the launcher keeps there:

- `launcher.ini`: its own choices, with the host's secret (`st2.ini` holds the friend's secret after joining, so it cannot live there).
- `backups\<date time>\`: copies of the host's saves.
- `local\host`, `local\guest`: the instance folders of the test with two windows.
- `reports\`: problem reports.
- `update\`: only during an update. `update.log`: what the updates did, at most 64 KB, without paths.

0.1.0 kept its files in `%LOCALAPPDATA%\StrandedTogether2`. When there is no `launcher.ini` yet, `launcher.ini`, `st2.ini` and `saves\` are copied from there once; the old ones stay. `launcher.ini` is copied last: when a file cannot be copied,
none of ours is written, the page says why, Start is off, and it is tried again every few seconds.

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
processes that were started, by their handles, and so does closing the launcher. Only when the launcher is ended by force do they stay open.

**Problem report**: `about.txt`, `st2.ini`, `status.json`, `update.log`, `st2.log`, `st2.prev.log` (the last 4 MB of each) and the text files of `crash\`; with debug mode on also those of the two test
games. Removed: secret, token, join codes, account numbers but for four digits, the Windows user name in paths. Never in it: saves and their copies, `launcher.ini`, and the crash dumps
(`.dmp`), because the secret can be in the memory they show.

## Updates

**Looking.** Once per start, when the setting is on (`update_check` in `launcher.ini`, on by default), or by *Look now*: one GET of
`https://api.github.com/repos/TrollTaylor/stranded-together-2/releases?per_page=20`. The user agent is `StrandedTogether2`; no version, no cookie and nothing about the player is sent.
GitHub sees the address of the PC, as with any page. A look that fails says so only in the settings.

A release counts only when it is no draft and no pre-release (both have to be said), its tag is exactly `v<x.y.z>`, it has exactly one `StrandedTogether2-<version>.zip`, completely
uploaded, at the address we expect, and GitHub gives its SHA-256. When none counts, or the newest does not, the page is offered instead of saying "you have the latest version".
The checksum protects against a damaged download, not against somebody who can publish in the account.

**Signatures.** When the running launcher has a signature that Windows accepts, both new programs have to be signed by the same subject, else nothing
is installed. An unsigned launcher, as all released ones are, checks no signature. Windows is asked without going online. After one signed release,
every later one has to be signed by the same subject, or players have to put it in place by hand.

`tools/package.sh` signs both programs when `ST2_SIGN_CERT` names a certificate (thumbprint in the Windows store, or a `.pfx` file with
`ST2_SIGN_PASSWORD`), and stops when Windows does not accept the result. Without it the script says `not signed`.

**Everybody needs the same version** (the mod compares it exactly), so the offer says: update together. A code from a newer host offers exactly the host's version; so does the Session page after
a host refused, with `host_version` from `status.json`. A code from an older version is only a warning, because its secret stays good when the host updates. There is no way back to an
older version but the page.
The game has to be the same version too: after the reason `game_version` the Session page says that Steam should update it, with the host's version of the game from
`host_game` when known. A full session is not an end: the page says that the game goes on asking.

**Installing**, only after a press:

1. The zip is loaded into memory. Size, checksum and contents are checked: the two programs and `stranded_together_2/<name>.txt`, nothing else.
2. The files are written to `update\new`, read again, and both programs have to be x64, carry our names and the right version, and be signed as above. What an earlier update left has to be gone first.
3. The window lets it go on when no dialog is open and no game runs. From then on it cannot be closed; that takes seconds.
4. `update\journal.ini` is written. Then file by file the present one moves to `update\old` and the new one into place: texts, `winhttp.dll`, the launcher last. Before each program it looks for
   the game again, because Steam can start it for an invitation.
5. The new launcher is started with `--updated <16 hex digits>`. When it has checked its `winhttp.dll` and has a window and Direct3D, it sets the event `Local\st2-launcher-updated-<hex>`. The old one
   saves its settings and ends; the new one takes over and deletes `old`.

If a step fails, or there is no sign within 60 seconds, everything goes back in the opposite order. If the PC stops in the middle, the next start decides by the journal: when it is the new launcher
all is in place, when it is the old one everything goes back. If a file cannot go back because something holds it, the launcher says so and goes on trying as long as it is open; the game cannot be started until then. Journal and `old` stay,
so after it was closed the next start tries again. When the old launcher can be read but not moved, a copy of it goes back, so that there is always one. In between the last two
moves there is no `StrandedTogether2.exe` for a moment; after a power cut just then it is in `update\old`.

**Fixed from the first release with it**, because launchers that are out there rely on it: the repository, the form of the tag, the name of the zip, what is in it, the version information of both
programs, `--updated`, the name of the event, and the journal. `tools/package.sh` lets the launcher's own check look at every finished zip.

## Code

`logic/` has everything but the window and is tested on made-up folders: `ini`, `json`, `steam` (Valve's files, starting the game), `modfile` (whose `winhttp.dll`), `backup`, `session`
(settings, codes, st2.ini), `localtest`, `status` (status.json to plain words), `report`, `zip`, `http` (one GET over WinHTTP), `update_rules` (which release counts), `update` (the files, the change to the new
program, the work beside the window), `system` (Windows calls), `launcher` (puts it together). `ui/`: `theme` (look and widgets), `app`
(the pages), `graphics` (Direct3D), `main` (the window).

A `winhttp.dll` lies beside the launcher and must never be loaded into it: static imports come from System32 only (`/DEPENDENTLOADFLAG:0x800`), and so does everything later
(`SetDefaultDllDirectories`). The updater needs Windows' own `winhttp.dll`: `http` loads it by hand from System32 and checks where it came from.

The player's program has nothing in it that he does not use. What tests need is in `launcher_tool.exe` (`tests/tool.cpp`):

```
launcher_tool.exe --write-ini <dir> --role host|guest [--code <join code>] [--udp [port]] [--loopback]
                  [--name <name>] [--model <character>] [--suit <key>] [--players <2..16>] [--start menu|continue|slot:<type>:<n>|session:<n>]
launcher_tool.exe --screenshot page.png --page host|join|session|settings|debug [--mock <state>] [--scale 1.5] [--size 960x700]
launcher_tool.exe --screenshot <folder> [--scale 1.5]
launcher_tool.exe --check-update <zip> <version>
launcher_tool.exe --live-feed <version> [<saved answer>]
```
The first writes `<dir>\st2.ini` as a player would get it, and for a host prints the join code; the same folder keeps its code. Exit code 0, 1 (cannot write), 2 (wrong arguments,
nothing written). **A host's ini has `redirect=0`, like a player's: a test run has to set `redirect=1` itself before it starts a game.** The others draw pages offscreen with made-up data; a
wrong `--mock` prints the names. With a folder all states are drawn, and it fails when a text did not fit or the layout is wrong.
`--check-update` looks at a finished zip as the updater does; `--live-feed` asks GitHub once, or reads a saved answer, and says what a launcher of that version would offer.

```
cmake -S launcher -B build-launcher -G "Visual Studio 17 2022" -A x64
cmake --build build-launcher --config Release
ctest --test-dir build-launcher -C Release -j 12
```
The tests of the updater use a server on 127.0.0.1 and made-up folders, never the network. `launcher_update_files` stops the program after every single step, there and back, and starts again.
`launcher_update_end_to_end` lets two real launchers (`launcher_feedtest`, `launcher_feedtest_next`: the same program with another feed) replace each other on a desktop that nobody sees.

`tools/launcherrun.sh` is the hidden run with two real games: both with the ini the launcher writes, the guest's started by the launcher's own code.
