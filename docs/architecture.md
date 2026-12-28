# Architecture

An online co-op mod for DEATH STRANDING 2 (PC) in which **every** player gets everything. The first mod was made for two players and
stretched; with eight, players three to eight only got part of the world (`lessons-from-ds1.md`). Here two players are just N = 2.

## Rules

1. **No partner.** No code asks for "the other player". A player is a `PlayerId`; a feature loops over players or objects.
2. **One wire.** A shared thing is an *object* in the replica (`native/core/replica.hpp`): key, owner, fields. A feature never sees packets,
   peers, retries, joins or reconnects. If it is in the table, every player gets it, at any time of joining.
3. **State, not messages.** What must be true is an object. Only what is over once it happened (a sound, a hit) is an event.
4. **The host has the truth**; an object may be simulated by one other player (its owner). Everybody else holds a copy and drives the game to it.
5. **The network never waits for the game**, nor the game for the network. Loading, menus and cutscenes do not drop anybody.
6. **The game's own functions do the work.** We observe at the game's choke points and apply through its own requests.
7. **Refuse, do not guess.** Unknown game build, a binding that does not match, a different mod version: say so and stay out.

## Parts

| Folder | What | Depends on |
|---|---|---|
| `native/core` | crypto, link, replica, node: portable, no game, no Windows | - |
| `native/net` | UDP and Steam transports, join codes | core |
| `native/mod` | `winhttp.dll`: forwards WinHTTP (`native/proxy/forwards.inc`), and is the mod if asked to: hooks, bindings, features | core, net |
| `launcher` | `StrandedTogether2.exe`: check the files, host, join, copy the saves, start | net (join codes) |
| `testenv` | `st2-testenv.exe`: hidden runs of one or more games | - |

## Contract: how a game is started

The player puts `StrandedTogether2.exe`, `winhttp.dll` and the folder `stranded_together_2` beside `DS2.exe`. `winhttp.dll` is the only file the game loads. **It does nothing** (plain forwarding) unless the process has the environment
variable `ST2_DIR`, or `+st2_join` is on the command line (Steam started the game for an invitation). So a normal start from Steam is the
untouched game.

| Variable | Meaning |
|---|---|
| `ST2_DIR` | the instance folder: this game's settings, logs, status, sandbox. One per running game |
| `SteamAppId`, `SteamGameId` | `3280350`: Steam does not start the game a second time by itself |

Command line: `-nolauncher` always; hidden test runs add `-noStreamline`.

The instance folder of a normal player is `<game folder>\stranded_together_2`. In it:

| Path | Written by | What |
|---|---|---|
| `st2.ini` | launcher or test run | settings, below. UTF-8, read once at start |
| `status.json` | mod, once a second, replaced atomically | everything a launcher or another tool shows |
| `st2.log` | mod | the log; the previous one is `st2.prev.log` |
| `crash\` | mod | minidumps with a small text file |
| `saves\<account>\session<n>.st2`, `game.txt` | mod, host only | the sessions, one file for each line of play, and which of the game's saves belong to which (docs/re/save-flow.md, section 8). `<account>` is a hash |
| `saves\session0.st2`, `session1.st2` | 0.1.0 | its last two sessions: read, never written |
| `progress\<account>-<campaign>-<0 or 1>.st2` | mod, guest only | what this player earned in that host's campaign (docs/re/progress.md) |
| `cache\world<n>.st2` | mod | the last four worlds sent to guests or got from a host, so that the next copy only needs what is new (below). Can be deleted at any time |
| `sandbox\Documents`, `sandbox\AppData` | game | redirected user folders when `redirect=1` (or in the folder that `[game] sandbox` names) |

### st2.ini

```ini
[session]
role=host            ; host, guest, off (the mod loads but no session: single player with fixes only)
transport=steam      ; steam, udp
secret=...           ; 20 characters
host=7656...         ; guest: the host's SteamID64, or ip:port with udp
port=27020           ; udp: the host's port
loopback=0           ; udp: 1 = this PC only
name=                ; empty: the Steam name
token=...            ; udp only, guest: random 64-bit number (decimal), kept, so a returning player gets the same place. Over Steam the account is that number
max_players=8
model=sam            ; a key of native/mod/characters.hpp
version=0.1.0
[game]
redirect=0           ; 1 = saves and settings go to the sandbox. Always 1 for guests and tests
sandbox=             ; another folder for the sandbox: the game knows no paths over 260 letters. Empty: <ST2_DIR>\sandbox
start=menu           ; menu, continue (the newest save), slot:<type>:<n>, session:<n> (the mod's own save; old<n>: one of 0.1.0), join (guest: load what the host sends)
offline=1            ; block the game's own servers during a session
[test]
hidden=0             ; 1 = run without focus, never pause
mute=0
low=0                ; 1 = lowest graphics in a private settings key; width/height below
width=1280
height=720
fps=0                ; frame cap, 0 = none
clock=0              ; so many hours this game's clock is ahead: two PCs were not started at the same moment
game=                ; says it is this version of the game, to be turned away
pad=0                ; 1 = scripted pad only, the real one is ignored
pipe=                ; name of a control pipe (\\.\pipe\<name>), empty = none
shots=               ; folder for screenshots asked for through the pipe
[local]              ; two visible games on one PC. Left out: a normal game
window=              ; left, right: this game's half of the main monitor. Empty = no local test
input=host           ; host: keyboard and mouse, no controller. guest: controller, and keyboard and mouse too while its window is in front
```

### Where a session starts: the main menu

Everybody's game starts in its main menu, and the session is open from there on (`native/mod/title.cpp`, `transfer.cpp`; the menu itself: `re/title.md`).

- **The host** has the game's menu as ever: Continue, Load Game, New Game. When a session of his is ahead of the game's newest save, "Continue the session" stands above them. Whatever he chooses is the shared world; the guests who are there already get it as soon as he stands in it.
- **A guest's** first line says what is going on; Options and Quit are the only other entries. Everything his game says comes from this one line: no window, no message of the mod's.
- **The host goes back to his menu:** the guests go back to theirs, wait, and come along with the next save. So does a guest whom the host does not take any more (after 5 s), whose host
  said goodbye (10 s) or cannot be reached (60 s without a line).
- **A guest goes back himself:** he is not fetched into the world again until he chooses the line, which then says "Join <name> again".
- **The host starts a new game:** as long as he answers its questions the guests' line says so.
- **An invitation is accepted in Steam while the game runs** (`SteamTransport::Listen`, `session::Accept`): Steam calls back with number 337, 264 bytes, the friend's id and then the text. The mod listens in a session over the LAN too. In test runs `presence steam +st2_join <code>` makes that call by hand, and `presence accept +st2_join <code>` begins where the text is known. A guest who is in no session joins that host at once, also when his settings lead to nobody. Who is in a
  session, or is a host, has to quit first: his game's log says so, and the guest's line once he is in his menu.
- **What the mod says is in the game's language** (`title_text.hpp`), English where the game has a language we have no words for.

### Who is who, and for how long

- **A player is his token**: over Steam the account, over UDP the number in `st2.ini`. He gets his number and his things back when he returns.
- **His place is taken over only when his line is really gone**: the same address asks again, or nothing came from it for 3 s. A second game with the same token beside a living one gets a number of its
  own, or no place. So nobody can throw another one out with a copy of his file.
- **An empty place is kept for two minutes**; only then a full session gives it to somebody new, the one that has been empty longest first.
- **Both must run the same mod and the same game.** HELLO has both versions; the host turns away who has another one, and says his own. The guest goes on asking.
- **The session's clock is the host's.** A guest keeps the last difference when his line is down and takes the new one from WELCOME, so `session::Ms()` never jumps to his own PC's clock.

### The world's way to a guest

A copy of the host's world has 13 MB, 2.8 packed. Two of the same campaign are alike in nine parts of ten, also after hours of play. So a guest says with his request which worlds he
still has, by their MD5 (`cache`), and gets only what is new when the host has one of them too: 0.2 to 0.5 MB (`core/delta.hpp`). The MD5 of the outcome decides; if it is another, he asks for
all of it at once. A world that is damaged even so is asked for again after 10 s, 20 s, and so on up to two minutes: each one costs everybody's line.

`start=` other than `menu` skips the menu; that is for tests. A guest always has `join`.

### Two windows on one PC

`[local] window=` makes a game one of two that stand side by side: a window without a frame on the left or right half of the main monitor's work area. Both go on running, drawing
and reading their input when they are not in front. Windows gives keys and mouse to the window in front only; the mouse is locked by that one alone and let go when it
loses the front; only that one is heard. What whoever starts the two has to know:

- `redirect=1` for both, and an instance folder (`ST2_DIR`) of its own for each: two games never share one save folder. Otherwise the game ends before it opens a file, with exit code 3;
  `status.json` then has `"state":"failed"` and says why in `reason` and `errors`. A second game in a folder that is in use ends with 3 as well, and leaves the first one's files alone.
- The mod copies the user's options into each sandbox, not the saves. A save for the host to load goes into
  `<ST2_DIR>\sandbox\Documents\DEATH STRANDING 2 - ON THE BEACH\<SteamID64>\` before the start.
- Both use one Steam account, so the session goes over UDP: `transport=udp`, `loopback=1`, one `secret` and `port` for both, a `name` each; `host=127.0.0.1:<port>` in the guest's file.
- `SteamAppId` and `SteamGameId` in the environment of both. DS2 has no lock against a second copy; without these Steam starts the first one again instead.
- The graphics settings are a private copy, made anew at every start: the user's own with the window changed, or the lowest with `[test] low=1`. `width` and `height` are not used. `[test] fps=60` caps a game's frame rate;
  without a cap two games take each other's graphics card.
- A half is higher than it is wide on most monitors, and the game keeps its picture at 16:9: with 2560x1440 each half shows 1280x720 with black above and below. Fullscreen or another size, chosen in the options, changes nothing.

### status.json

```json
{"v":1,"pid":1234,"build":"0.1.0+abc","game":"1.10.89.0","t":1735000000000,"uptime":61,
 "role":"host","state":"up","reason":"","self":0,
 "game_state":{"phase":"world","area":200,"pos":[1.0,2.0,3.0],"bits":["PauseMenu"],"fps":60.1,"tick_ms":0.4,"tick_max_ms":2.1,"frame_max_ms":17.2},
 "session":{"players":2,"max":8,"code_ok":true,"stalls":[3,0,0]},
 "players":[{"id":1,"name":"B","state":"here","phase":"world","ping":43,"loss":0.01,"path":"relay","up":31000,"down":9000,"queued":0,
   "synced":true,"behind":0,"heals":0,"area":200,"pos":[1,2,3],
   "types":{"cargo":{"objects":812,"behind":0,"behind_ms":0,"heals":0}}}],
 "title":{"ready":true,"line":"Waiting for B to choose a save","again":false,"hidden":7,"offer":0,"step":4,"cursor":1,"new":false},
 "features":{"cargo":{"state":"ok","note":"","counters":{"applied":10}}},
 "errors":[{"t":1735000000000,"text":"..."}]}
```

`state`: `off`, `waiting` (for Steam), `joining`, `up`, `rejected` (`reason` says why), `failed`. `phase`: `boot`, `title`, `loading`, `world`,
`cutscene`, `room`, `dead`. Feature `state`: `ok`, `off`, `waiting`, `degraded`, `failed`. On the host `players` has everybody but itself with
the link's numbers; on a guest it has the host's line and the others' names. Readers must accept missing and unknown keys.
`title`: `ready` = the menu is on the screen; `line` = what a guest's says, in his game's language; `again` = pressing it joins again; `hidden` = entries taken out of it (-1 no menu yet, -2 not the menu we know);
`offer` = the host's menu begins with the session (1), and there is no save of the game's (2); `step`, `cursor` = where the host's menu is (`re/title.md`; 0 elsewhere, 1 the main list, 2 the difficulties); `new` = he answers the questions of a new game.
`host_version`, `host_game`: only on a guest that was turned away: the version of the host's mod and of his game, when they are known. `reason` is `game_version` in the second case.
`stalls`: how often the network's thread stood still for 50 to 100 ms, 100 to 250 ms, and longer.
`behind` counts the objects a player has not confirmed yet; a few are normal while things move. `behind_ms`, how long the oldest of them has waited, tells whether it is stuck.

### Control pipe

Text, one command per line (UTF-8, `\n`), answered by exactly one line of JSON: `{"ok":true,...}` or `{"ok":false,"error":"..."}`. Local clients only.
Basic commands: `ping`, `status`, `pad a+b <ms>` or `pad <buttons|-> <lx> <ly> <rx> <ry> <lt> <rt> <ms>`, `shot <name>`, `start continue`, `start slot <type> <n>`, `start title` (from the world back to the menu), `save` (a snapshot, the host's last save too), `save load` (the last save again), `save keep <path>`, `save from <path>` (below), `cut <seconds>` (over UDP: nothing comes in or goes out meanwhile, as with a broken line), `quit`, `log <text>`;
features add their own as `<feature> <command> ...`; `help` lists them.

`save spoil <n>`, for tests: at a guest the next n worlds that arrive are damaged, at the host the next n snapshots fail; 0 ends it.

**Spots**, for tests: a named world state in a file, `BlobHead` and the packed world, as in `cache`. Host only; the path is absolute, takes the rest of the line and may have blanks.

- `save keep <path>` writes the newest snapshot, whole or not at all, over nothing but another spot. Before it: `save`, then wait until `transfer.serial` went up and `transfer.make` is `idle`.
- `save from <path>` checks the file and loads it, out of the world or the title's menu. The guests fetch the host's world after it by the normal way. `transfer.spot` is `coming` until the
  load begins, then `played`; done is when `game_state.serial` went up and `game_state.in` is true. Refused with a reason while a snapshot is made or the game saves, loads or is about to save: ask again.
- What is played from a spot stays in memory: no `session<n>.st2`, and the game's own saves go to its memory slot. `spot` is empty again after any other save, or a new game, is loaded.

## Contract: a test run

`testenv-runs/<id>/` (git-ignored): `run.json` (what was asked for), `result.json` (what came out), `<game>/` = the instance folder of each game (`host`,
`g1`, `g2`...), `shots/`, `steps.jsonl` (one line per step as it happens: `{"t":..,"step":"..","game":"host","ok":true,"note":".."}`).
Only one run at a time on a PC: the named mutex `Local\st2-testenv-run`. Details in `testenv.md`.

## Contract: the game's functions

`tools/re/bindings/*.json` name the functions and globals of the build that was analysed. A feature declares the ones it uses where it uses them:

```cpp
bind::Fn<bool(void* game, u8 group)> Pause{"boot", "GameModule_Pause"};   // {"<feature>", "<name in the JSON>"}
bind::Var<u8*> GameModule{"platform", "g_GameModule"};
```

`tools/re/genbindings.py` (run by `tools/build.sh`) finds these lines and writes a signature for each into `native/mod/bindings.gen.inc`. At start the known build is
recognised by its time stamp and nothing is searched; after a small game update the signatures find the new addresses. A feature whose bindings are not all found
once is `failed` and stays out; the others work on.

## Contract: a feature

One file in `native/mod/features/`, one static object of a class derived from `Feature` (`native/mod/feature.hpp`). It defines its object types (`types.hpp` has the numbers),
publishes in `After`, applies in `Before`, and never sees packets, peers or joins.

- **Everything is a table.** An update may come for something that is not loaded here. Keep what arrived (the replica does: `session::All`, `session::Get`) and apply it when
  the thing appears. `Before` must bring the game to the table's state, not replay changes.
- **Act only while `Feature::Acting()`** (a world is loaded, it is the session's, and the game's own state allows it). `g_world.serial` changes with every load: throw away every
  pointer into the game then.
- **A world has a number** (`transfer::World()`), a new one with every load of the host. It is shared in the session object and is part of every snapshot. A guest whose loaded
  world has another number fetches the host's again: this one rule covers a host who loads a save, who dies and restarts, and a change of host.
- **A removed object has no owner any more.** Whose it was is in its key: `MadeBy(key)`.
- After a reconnect only what differs is reported. A feature that forgets the others in `SessionStart` must read them again with `session::All`.
- **The host decides** where two players want the same thing. A guest asks with an event, the host answers with state.
- Pointers into the game are looked up again every frame or checked by handle. A fault is caught, counted and switches off this feature only (`Stopped()`: its hooks must then leave the game its own way); that is a net, not a method.
  The game's locks are held by `HoldSrw` and `HoldSection` (common.hpp) only: they are given back after such a fault too (tests/fault_tests.cpp).
- All game calls on the game's thread, in `Before`/`After` or inside a hook that runs there. A hook that may run elsewhere only queues.
- Echo: what we apply must not be published as if it had happened here. Compare with the table or set a flag around the call.
- Counters and `Note` say what it is doing: a test run reads them from `status.json`.
- `Command` gives test runs a way in: `<feature> state` at least, plus what is needed to cause and check its behaviour without playing.
