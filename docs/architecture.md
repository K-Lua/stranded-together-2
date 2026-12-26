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
| `native/proxy` | `winhttp.dll`: forwards WinHTTP, loads the mod if asked to | - |
| `native/mod` | `st2.dll`: hooks, bindings, features | core, net |
| `launcher` | `StrandedTogether2.exe`: install, host, join, start | net (join codes) |
| `testenv` | `st2-testenv.exe`: hidden runs of one or more games | - |

## Contract: how a game is started

`winhttp.dll` in the game folder is the only file we put there. **It does nothing** (plain forwarding) unless the process has the environment
variable `ST2_DIR`, or `+st2_join` is on the command line (Steam started the game for an invitation). So a normal start from Steam is the
untouched game.

| Variable | Meaning |
|---|---|
| `ST2_DIR` | the instance folder: this game's settings, logs, status, sandbox. One per running game |
| `ST2_DLL` | full path of `st2.dll`; default `<ST2_DIR>\st2.dll` |
| `SteamAppId`, `SteamGameId` | `3280350`: Steam does not start the game a second time by itself |

Command line: `-nolauncher` always; hidden test runs add `-noStreamline`.

The instance folder of a normal player is `%LOCALAPPDATA%\StrandedTogether2`. In it:

| Path | Written by | What |
|---|---|---|
| `st2.ini` | launcher or test run | settings, below. UTF-8, read once at start |
| `status.json` | mod, once a second, replaced atomically | everything a launcher or another tool shows |
| `st2.log` | mod | the log; the previous one is `st2.prev.log` |
| `crash\` | mod | minidumps with a small text file |
| `saves\session0.st2`, `saves\session1.st2` | mod, host only | the last two sessions (docs/re/save-flow.md, section 8) |
| `sandbox\Documents`, `sandbox\AppData` | game | redirected user folders when `redirect=1` |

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
token=...            ; guest: random 64-bit number (decimal), kept, so a returning player gets the same place
max_players=8
model=sam            ; recommended: sam, tomorrow; other names as the mod lists them
version=0.1.0
[game]
redirect=0           ; 1 = saves and settings go to the sandbox. Always 1 for guests and tests
start=menu           ; menu, continue (the newest save), slot:<type>:<n>, session:<n> (the mod's own save), join (guest: load what the host sends)
offline=1            ; block the game's own servers during a session
[test]
hidden=0             ; 1 = run without focus, never pause
mute=0
low=0                ; 1 = lowest graphics in a private settings key; width/height below
width=1280
height=720
fps=0                ; frame cap, 0 = none
pad=0                ; 1 = scripted pad only, the real one is ignored
pipe=                ; name of a control pipe (\\.\pipe\<name>), empty = none
shots=               ; folder for screenshots asked for through the pipe
```

### status.json

```json
{"v":1,"pid":1234,"build":"0.1.0+abc","game":"23923251","t":1735000000000,"uptime":61,
 "role":"host","state":"up","reason":"","self":0,
 "game_state":{"phase":"world","area":200,"pos":[1.0,2.0,3.0],"bits":["PauseMenu"],"fps":60.1,"tick_ms":0.4,"tick_max_ms":2.1,"frame_max_ms":17.2},
 "session":{"players":2,"max":8,"code_ok":true,"stalls":[3,0,0]},
 "players":[{"id":1,"name":"B","state":"here","phase":"world","ping":43,"loss":0.01,"path":"relay","up":31000,"down":9000,"queued":0,
   "synced":true,"behind":0,"heals":0,"area":200,"pos":[1,2,3],
   "types":{"cargo":{"objects":812,"behind":0,"behind_ms":0,"heals":0}}}],
 "features":{"cargo":{"state":"ok","note":"","counters":{"applied":10}}},
 "errors":[{"t":1735000000000,"text":"..."}]}
```

`state`: `off`, `waiting` (for Steam), `joining`, `up`, `rejected` (`reason` says why), `failed`. `phase`: `boot`, `title`, `loading`, `world`,
`cutscene`, `room`, `dead`. Feature `state`: `ok`, `off`, `waiting`, `degraded`, `failed`. On the host `players` has everybody but itself with
the link's numbers; on a guest it has the host's line and the others' names. Readers must accept missing and unknown keys.
`stalls`: how often the network's thread stood still for 50 to 100 ms, 100 to 250 ms, and longer.
`behind` counts the objects a player has not confirmed yet; a few are normal while things move. `behind_ms`, how long the oldest of them has waited, tells whether it is stuck.

### Control pipe

Text, one command per line (UTF-8, `\n`), answered by exactly one line of JSON: `{"ok":true,...}` or `{"ok":false,"error":"..."}`. Local clients only.
Basic commands: `ping`, `status`, `pad a+b <ms>` or `pad <buttons|-> <lx> <ly> <rx> <ry> <lt> <rt> <ms>`, `shot <name>`, `start continue`, `start slot <type> <n>`, `quit`, `log <text>`;
features add their own as `<feature> <command> ...`; `help` lists them.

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
- Pointers into the game are looked up again every frame or checked by handle. A fault is caught, counted and switches off this feature only; that is a net, not a method.
- All game calls on the game's thread, in `Before`/`After` or inside a hook that runs there. A hook that may run elsewhere only queues.
- Echo: what we apply must not be published as if it had happened here. Compare with the table or set a flag around the call.
- Counters and `Note` say what it is doing: a test run reads them from `status.json`.
- `Command` gives test runs a way in: `<feature> state` at least, plus what is needed to cause and check its behaviour without playing.
