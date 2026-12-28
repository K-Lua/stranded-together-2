# The test environment

`st2-testenv.exe` runs one or more real games on a hidden desktop: no window, no sound, lowest graphics, own saves, offline. It drives them by a
scenario file, gives a verdict with logs, pictures and numbers, and leaves the PC as it was. The files and names shared with the mod are in
`architecture.md`; this page is about using it.

```powershell
pwsh testenv\check.ps1                       # build and test, with fake games only (about 15 s)
pwsh testenv\st2test.ps1 check boot          # is the scenario right, could it run now? changes nothing
pwsh testenv\st2test.ps1 run host-guest      # run it
pwsh testenv\st2test.ps1 run menu            # everybody back to the main menu and into another save
pwsh testenv\st2test.ps1 run local           # the same as two halves of one screen (hidden too): the local test of the launcher
pwsh testenv\st2test.ps1 show last           # what came out
```

`st2test.ps1` builds `build-testenv\Release\st2-testenv.exe` when its sources changed and passes everything on to it.

| Command | What |
|---|---|
| `run <scenario>` | a file, or a name in `testenv/scenarios` |
| `check <scenario>` | reads the scenario and tests everything a run needs, without starting anything |
| `list`, `show <id>`, `show last` | the runs in `testenv-runs` |
| `stop [<id>]` | ends the run that is going on, cleanly. On a PC where several people or programs run tests, give the id |
| `restore` | puts the game folder back after a crash or a power cut. The next `run` does it by itself too |
| `prune --keep <n>` | deletes all but the newest n runs. Runs are never deleted without being asked |

| Option | What |
|---|---|
| `--bin <folder>` | where `winhttp.dll` is; default: the newest below `build/` |
| `--ini <game>=<file>` | this game gets a ready `st2.ini`, as the launcher wrote it |
| `--any-build` | also with a game version the mod was not made for (known ones: `kBuilds` in `places.cpp`) |

Exit codes: 0 pass, 1 fail, 2 could not start, 3 stopped, **4 something was not put back, or the user's own saves or settings changed**.

## What a run does

1. Takes the mutex: one run at a time on a PC. Puts back what an earlier, killed run left.
2. Refuses if a `DS2.exe` runs (it is never ended), Steam is not running or nobody is signed in, the game is another version, a save is missing, or
   memory or disk is short.
3. Hashes the user's saves, the local copy of their Steam Cloud files and the game's registry key (reading only). Copies the saves to
   `testenv-local/saves-backup/<hash>`, one copy per state, the newest 5; `registry.reg` in it puts the game's settings back with a double click.
4. Makes `testenv-runs/<id>/` with one instance folder per game, `st2.ini`, the seeded save, and a copy of `winhttp.dll` (so that the mod can be built
   during a run).
5. Copies the `winhttp.dll` that is in the game folder, writes `testenv-local/journal.json`, and only then puts ours there.
6. Starts the games suspended on a desktop of their own, each in a job that ends with the supervisor, one after the other.
7. Does the steps. Meanwhile, all the time: has a game ended or stopped writing `status.json`? Every second: is a window of ours on the user's desktop,
   did a file in the user's save folder change, is there a `DS2.exe` that is not ours? Any of these ends all games at once,
   also while they are quitting.
8. After a failure takes a last picture (`end-<game>`), asks the games to quit, ends those that do not, restores `winhttp.dll`, compares the hashes.

If the supervisor is killed, Windows ends the games with it. Our `winhttp.dll` then stays until `restore` or the next run; it does nothing in a
normally started game. If somebody else changed `winhttp.dll` meanwhile, theirs is left alone.

Muting, low graphics, redirected folders and "never pause" are the mod's work (`[test]` and `redirect` in `st2.ini`). A run where the mod does not load
is therefore audible and would use the user's folders; step 7 notices the first file it writes there and ends it.

The games run below normal priority. `leave_cpus` keeps logical processors free for the user.

## Scenario files

```json
{
 "text": "A host and one guest meet",
 "save": "complete-100",
 "set": {"test": {"fps": 30}},
 "games": [
  {"name": "host", "set": {"game": {"start": "continue"}}},
  {"name": "g1", "save": "", "set": {"game": {"start": "join"}}}
 ],
 "steps": [
  {"wait": ["state == up", "game_state.phase == world"], "timeout": 720, "text": "both in the world"},
  {"send": "cargo count", "game": "g1", "expect": "count > 0"},
  {"same": ["host:game_state.pos", "g1:players.0.pos"], "tolerance": 2, "timeout": 20},
  {"shot": "together"}
 ]
}
```

Unknown keys are errors. Times are in seconds.

| Key | Default | What |
|---|---|---|
| `text` | | one line about it |
| `games` | | the first is the host, the others are guests; a single one plays alone (`role=off`) |
| `set` | | values for `st2.ini` of all games: `{"section": {"key": value}}` |
| `save` | none | folder in `testenv-saves` whose files go into every game's save folder |
| `user_settings` | false | copy the user's `game_settings.cfg` and `bindings.cfg`. The options that would pause or phone home are always switched off |
| `timeout` | 1800 | for all steps together |
| `stagger` | 15 | between two starts |
| `start_timeout` | 180 | until a game's first `status.json` |
| `hang` | 30 | so long without a new `status.json` counts as hung |
| `quit_timeout` | 30 | how long a game may take to quit |
| `ram_gb`, `disk_gb` | 7.5, 5 | must be free: memory per game (and 1.95 times that with the page file, which the game reserves), disk for the run |
| `leave_cpus` | 0 | logical processors the games may not use |

A game has `name`, and may have `set` and `save` of its own (they go before the common ones), `args` (added to the command line), `autostart: false`
(started later by a step), `launcher: true` (below) and `ini`: a ready `st2.ini`, next to the scenario file. That is used as it is, so that a run tests what the launcher
really writes: only `[test]` and `redirect` are changed, other values in `set` are not used (the run says so).

`launcher: true` (a guest with an `ini`): `st2-launch.exe` starts the game with the launcher's own code, as its Join button does, and writes to `launch.txt`
in the game's folder what the launcher's page would say. The host's button is left out: it plays with the user's own saves. `sh tools/launcherrun.sh` lets the
launcher write both files and does the run `launcher` with them.

The user's mouse: Windows has one cursor and one cursor lock for all desktops. A hidden game believes it is in front, so the mod turns its ClipCursor, SetCursorPos,
SendInput and SetForegroundWindow into nothing (platform.cpp, `LeaveTheMouse`).

Without `ini`, the games are connected over UDP on this PC with a secret of their own per run. Always set, whatever the scenario says: `redirect`, `hidden`, `mute`,
`pad`, `pipe`, `shots`.

### Steps

Every step may have a `text` (what is shown) and, except `sleep`, a `timeout`. `game` is a name, a list, or left out: all that are running. The first step that fails ends the run.

| Step | What |
|---|---|
| `wait` | until all conditions are true at the same moment, in every game named (60 s) |
| `check` | the same, but the next `status.json` decides |
| `same` | a path that has the same value in all games, or a list of `game:path`; `tolerance` for numbers and positions (10 s) |
| `send` | a command for the control pipe; `expect`: conditions on the answer (default `ok == true`) |
| `shot` | pictures `shots/<name>-<game>` |
| `sleep` | seconds. Meanwhile the run does what `next-step.json` in its folder asks for: one step as above, `{"kill": "g1"}`. The file is gone when it is done; a step that fails is noted and does not end the run. `tools/ask.py` does it with `run {"kill": "g1"}` |
| `kill` | ends a game like a crash or power cut would |
| `quit` | lets it quit, and waits for that |
| `start` | starts it, or starts it again with the same folder |

A condition is `<path> <op> <value>`. The path goes through `status.json`: `game_state.phase`, `players.0.ping`; `*` means every element, and there must be at least one
(`players.*.synced == true`); `#` is how many (`errors.# == 0`). Ops: `== != < <= > >=`, `has` (list has the element, text contains), `exists`, `missing`. Something
that is not there makes nothing true but `missing`. After `send`, `kill`, `quit` and `start` only a newer `status.json` counts.

## What comes out

`run.json` (what was asked for), `steps.jsonl` (a line per step as it ends), `result.json`, `supervisor.log`, `shots/`, and each game's folder.

`result.json`: `verdict` (`pass`, `fail`, `stopped`, `refused`), `reason`, `duration_s`, `steps`, `safety` (`put_back`, `saves_changed`) and per game `state`
(`quit`, `killed`, `crashed`, `hung`, `waiting`: never started), `exit_code`, `starts`, `peak_ram_mb`, `peak_commit_mb`, `fps` (only while in the world), `crash_dumps`, `errors` (from
`status.json`), `log_errors` (of all its starts), and `last_log` unless the run passed. A hung game gets a dump of its threads in `crash/hung.dmp`. A game started again keeps the
earlier log as `st2.start<n>.log`.

## The long test

```powershell
python tools\testq.py submit long --label <you>  # tests/live/long.py, almost half an hour: two real games and six players without one
python -u tools\longtest.py 2 --phantoms 6      # the same by hand, with games of its own
```

It plays, checks and writes `longtest.json` into the run's folder. Exit code 0: nothing failed. The queue does nothing else meanwhile, so it belongs at the end of a round. One session holds
everything players do: walking, cargo from hand to hand and grabbed by all at once, orders accepted, carried by all and handed in at a real terminal, buildings,
driving, a fight at a camp, deaths, the host's save and load, a guest who leaves and one whose game is killed, both of whom come back while the others go on. After every step
the tables of all games are compared (hashes, nothing open, every type confirmed by every player, everybody drawn). All the time it reads frame time, memory,
errors and the state of every feature. It stops when less than 6 GB of memory are free.

By hand it starts the games itself (`tools/live2.sh`) and stops them at the end, so it needs the turn: `build/turn.sh take <label>` first where agents share the PC, and `ST2_TURN=<label>` for the command in any case.

`--only cargo,orders` does some steps, `--attach` uses the run that is going on, `longtest.py 3` takes three real games.
`--slow 2,80,1` puts a slow line between the host and everybody else: 2 Mbit/s each way, 80 ms there and back, 1 % of the packets lost (`tools/slowline.py`; what went through
and what was thrown away is in `build/slowline.txt`, every ten seconds).
The game does not bring a camp's dead back while one plays on, so a second fight begins by reviving the camp as a mission does.
`python -u tools\scenes.py 3` plays what needs a look from outside with three real games (about 15 minutes): death, a full load, weapon in hand, postbox, bike and truck,
both guests at one terminal. Each scene is photographed in all games at once; look at `shots/sheet_<scene>.png` in the run's folder. `--attach death ride` plays some in the run that is going on.
`tools/play.py` has the single moves (walk, press, teleport, ride, a step of the run) for scripts of one's own.

`st2_phantoms.exe` (`tests/phantoms.cpp`) joins the host over UDP like any guest: with a token, a player number, the whole table and its checksums. It shows the double of a real player and
sends what a guest's game would send: cargo, orders, payments, a driven vehicle. `twin <n> <token>` lets one come again as somebody else, also as one who plays already. `tow <n> <id>` and `untow` pull a floating carrier round and round, `unfold`, `fold` and `tie` do that to it, and `row <n> <id>` says what he heard of a piece. `ask <n> <hex>` sends any question of the
campaign (its kind and what follows, `AskKind` in campaign.hpp), `object <n> <key>` says what he has of an object of the table. `act <n> <phase> <state bit> 0` says that he is busy or away (`act <n> ff -1 0`: no longer), `vitals <n> <health> <stamina> <lies>` how he is (full: `20 32`), `like <n> <player> <count> <sign>` gives a player likes; of these the first number after `<n>` is hex. `word <n> <event hex> <first open number> <number> <payload hex>` says a numbered word of the shared world (world_things.hpp). What it cannot show is how a third real game carries out the table.

`st2_phantoms.exe host <port> <secret> <game version> <spot file>` (the version as in the log's `ours is 1.10.89.0-6a3dae46`) is the other way round: a host without a game, who gives a real guest's game the world of a spot. With it one real game (`role=guest` in the scenario's `set`) is enough for
what a guest's own game does: joining, loading, his saves, coming back. It has no shared tables of its own; `put <key> <field>` and `drop <key>` write a row, `heard` lists the words of the shared world that guests said (events 225 to 228), `tell <player> <event> <data>` answers. `load`: the host has loaded, the same save as another world, so the guest has to load too.

## The queue

`tools/testq.py` runs live tests one after another in game sessions that stay running (`testenv/scenarios/queue1` to `queue3`), so that a test costs
its own minutes and not the start of the games. Use it for every test in the real game. Unit tests need no queue. Do not start the game yourself.

```powershell
python tools\testq.py submit smoke --label anna              # a name in tests/live, or a file; waits for the result
python tools\testq.py status                                 # what waits, what runs
```

| Command | What |
|---|---|
| `submit <file or name> --label <who>` | queues a test. `--build shared` (or a build folder of one's own): whose `winhttp.dll`; `--urgent`: the batch starts at once; `--max-wait <min>`; `--no-wait`: only queue it |
| `expect <label> [minutes]` | announces that a test is coming: the next batch waits for it |
| `hands <minutes> --label <who> [--spot <name>]` | a running session to explore by hand (`tools/ask.py`), at a spot |
| `done <label>` | that label has finished |
| `status`, `result <id>` | what waits and runs; what one test gave |
| `cancel <id>`, `stop` | takes a test out of the queue; ends the queue's session |

`submit` exits 0 when the test passed, 1 when it failed and 2 when it could not be run. Run it as a background command and go on with other work. When it
is done, read the result and look at the pictures: a pass says only what the script checked.

A batch starts 45 s after the last submission, or as soon as everybody announced with `expect` has submitted, and at the latest after 10 minutes. It starts
at once with `--urgent`, or when a session that fits is still up. So say `expect` as soon as you know that you will test: tests that share a session share its start.

The queue takes its turn like any other user of `build/turn.sh` and gives it back when its session is stopped. Who uses `build/turn.sh` by hand waits for it as
for anybody else, and must not send commands to the queue's games (`tools/turn.py`): use `hands` for that.

### A test

A file `tests/live/<name>.py`; helpers that several tests need are in `tests/live/common.py`.

```python
"""One line: what it proves."""
NEEDS = dict(games=2, phantoms=0, spot="start", touches=True, minutes=3)     # all optional, these are the defaults

def test(t):
    t.expect(t.settled(30), "all games equal")
```

| `NEEDS` | What |
|---|---|
| `games` | the least number of real games. A test for 1 may run in a session of 2, so it uses only `t.games[0]` |
| `phantoms` | players without a game (`tests/phantoms.cpp`), who join the host over UDP |
| `spot` | where the world is when the test begins (below) |
| `touches` | `False`: the test leaves the world as it was, and the next one can go on in it |
| `minutes` | how long it takes |

| `t` | What |
|---|---|
| `t.games` | the games' names, the host first |
| `t.ask(g, line)` | a command of the control pipe; the answer as a dict |
| `t.play` | `tools/play.py`: walk, press, teleport, get on a vehicle |
| `t.together(f)` | `f(game)` in all games at once |
| `t.until(f, seconds)` | what `f` gives as soon as that is true, else None |
| `t.expect(ok, what)` | records a failure and goes on; returns `ok` |
| `t.need(ok, what)` | records a failure and ends the test |
| `t.settled(seconds)` | all tables equal in all games and nothing open |
| `t.say(text)`, `t.shot(name, games)` | a line in the result; pictures |
| `t.phantoms` | like `Phantoms` in `tools/longtest.py` (`ask`, `all`, `stand`, `wrong`); None if none were asked |

Keep a test short and on its own: it puts the players where it needs them, and does not count on what an earlier test made.

One game plus phantoms when what is to be seen happens at the host: the shared tables, who holds what, players who leave or lose the line. It starts sooner and
needs the memory of one game. Two games when a real guest's game has to carry something out: what is drawn and seen there, its pad, its terminal, its
load of the host's world. Phantoms do not show that.

### Spots

`tests/live/spots/<name>.py` has a docstring that says what stands where, and `def make(t)`. It is played once, from `start` (the finished save, at the terminal of
The Metagenomicist) or from the spot its `FROM` names. Then the world is stored, and it is loaded for every test that asks for it.

| Spot | What is there |
|---|---|
| `start` | the finished save as it was loaded |
| `yard` | everybody side by side on the open ground in front of the terminal |
| `truck` | a truck a few metres north of the host, nobody in it; the guests to the west |
| `terminal` | the host in front of the desk, the terminal not opened; the guests in the yard |
| `camp` | about 90 m from the middle of the bandit camp, where the bandits notice nobody |

A **reset** is loading a stored world again: after a test that touched it, the host loads the spot of the next one and everybody stands in that world. It brings back
the host's world, not the players without a game, and not necessarily every guest's place.

## Memory

One hidden game at the yard of the finished save, measured with `tools/memwatch.py` (MB, second value: the most in the long test):

| What | MB |
|---|---|
| asked from Windows, with the part in the page file | 13000, 14550 |
| of it in memory (alone, not shared) | 6700, 8400; after `EmptyWorkingSet` about 1000, still at 30 frames per second |
| video memory | 4300, 5000 |
| eight players as eight Sams, asked from Windows / in memory | 13620 / 7050; with 21 other characters shown one after another at the most 14340 / 7540, a minute later 13580 / 7030 (`tests/live/eight_characters.py`) |
| the mod's own allocations | 4 alone, 17 to 22 in a session (13 of it the last world that was sent) |

So the page file is the limit, not the memory: three games need 39 GB of commit at the start, 44 GB after a while of play, and 13 to 15 GB of video memory. `-reduce_world_textures_on`, a window of
640x360 and the game's other render budget changed nothing; the test's graphics are at the lowest already. `"args": "-winmalloc -disable_small_tex_pool"` takes 1.1 GB less
commit per game; use it only where that decides, players do not have it.

`tools/memwatch.py` samples every game of the run that is going on while they stand, walk, go from place to place or load; the scenario `memory` has two games for it that know
nothing of each other, one without any feature of the mod.

## Tests

`testenv_tests` runs the real supervisor against `st2-fakegame.exe`, on a made-up PC in the build folder: 1, 2 and 8 games, reconnect, crash, crash at start,
hang, supervisor killed, Ctrl+Break, stop, the user's own game running, a game that writes to the real saves, and the journal. The options `--root --game-dir --game-exe
--documents --tag` exist for this; `--tag` gives a test a mutex of its own (it and `--documents` are refused with `DS2.exe`). With any other name than `DS2.exe` the checks of Steam, game version, cloud folder and registry are left out.
