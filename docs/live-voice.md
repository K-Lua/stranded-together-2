# Voices: what was seen in the game, and what is open

How it works: [re/voice.md](re/voice.md). As it stood when 0.5.0 was frozen, 2026-12-28. Nobody has listened to anything: all of this was counted and measured in Wwise.

| Part | State |
|---|---|
| Who plays Tomorrow is silent as Sam, in the own game | **on.** Seen in run 20261228-054941-queue1: every line of Sam's was muted and ran its full time. They were left about 25 dB below his loudness, by the echoes; the rest is now taken away in the callback of the levels, and that step has never run in the game |
| Tomorrow is not heard as Sam by the others | **true either way**: as in 0.4.0 no voice of a friend is played while the part below is off |
| Friends' Sams are heard: breath, words, whistle, harmonica | **off.** One friend at a time was heard. Several at once cut each other, for the game has one voice for Sam, and a friend would probably have cut the player's own Sam too. They have another event now, never run |
| Friends' cloth, straps and landings are heard | **off.** Told to all, but never played: the table of the sounds was looked for in the wrong place. The new place is read in code, never run |

Both parts that are off are switched on in `st2.ini` of every player, with `friends=1` under `[voice]`. `on=0` there gives everybody Sam's voice back, as in 0.4.0.

## Open

- `tests/live/voice_alone.py` (one game, seven players without one) and `tests/live/voice.py` (two games) need `[voice] friends=1`. Neither has run since the last changes. When they pass, the default in `players_voice.cpp` can become true.
- Never seen: a spoken comment whose subtitle is hidden, a harmonica, a shouted call, death and revival, a private room, a cutscene. These follow rules that only unit tests cover.
- The voice was never tested between two real games.
