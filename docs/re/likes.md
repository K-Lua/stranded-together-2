# Likes: how the game gives and shows them

DS2.exe build 23923251, image base 0x140000000. PROVEN = read in code; LIVE = seen in the running game.
Built as `native/mod/features/players_status_likes.cpp` (feature `likes`), bindings `tools/re/bindings/status.json`.

## The manager

`L = *(0x14623f9b8)`. PROVEN:

| Offset | Content |
|---|---|
| +0x00 | table of everything that can be liked, below |
| +0x10 | SRWLOCK of the table |
| +0x18 | `DSLikeSettingsResource`, 0 until the game is ready |
| +0x20 / +0x28 | likes received from the game's people / from other players |
| +0x30 / +0x38, +0x40 / +0x48 | more sums; the last two: given |
| +0x50, +0x120 | 26 sums by category each; the second ones feed the porter grade (0x140c01870) |
| +0x1f0, count +0x1fc | listeners that are told of every like received |

The table: +0 count, +8 record pointers, +0x10 last id, +0x18 and +0x20 what is near the player, +0x28 time until that is collected anew (0 = now), +0x48 id of the one being liked now, +0x61 its sign.

A record (0xC0 bytes): +0 id, +4 user (0 none, 1 the player himself, from 2 on other users), +8, +0xC (given by the player), +0x10 counts, +0x18 WorldTransform, +0x58 name, +0x64 u8 type
(`EDSLikeTargetType`, 50 = another player's echo), +0xA8 the entity that is told, +0xB8 flags: 1 on, 2 and 4 on its way out, 8 liked already, 0x80 refused.

## Giving

The player's like component (0x140fba840) looks through the near ones every frame: at most 3 m higher or lower, in front of him, the nearest. It shows the button, and a press gives one like
(0x141e13ab0), with the gesture, the voice and the sign that is chosen (0x141639330). Some seconds after the last press the go is over (0x141e17050): flag 8 is set, and the record cannot be liked any more.
**With user 0 that is all: no sum is raised, nothing goes to the online service.**

A press also sends `MsgMissionPlayerNotify(0x52835865)`. After the first go Dollman gives the player 10 likes (LIVE twice, once in each session; LIKELY his answer to that message). They count: +0x20 and +0x30 by 10, and
one category of each table. Two more goes at the same friend within 95 s raised nothing, nor did 12 s of standing there without a like (`tests/live/likes.py`). When he would do it again was not looked for.

So a friend is a record of type 50 with user 0 at his body. LIVE: the game shows "Like" and "Change Like Icon" (BACK on a pad), the gesture, the subtitle and the bar over him; five presses gave five.
The mod reads +0xC and flag 8, tells his game, takes the record away and makes a new one half a minute later.

The game draws a thumb with "0" over every record that is near, up to 20 m and more (LIVE). So there is only one at a time (`LikeWhom`): the nearest friend within 5 m, while both stand.

## Receiving

0x141e141b0 raises the sums, shows the counter at the edge of the screen (0x1416364b0) and tells the listeners. The mod calls **only the counter**, with the sum as it is and the friend's likes on top, and
adds the notice the game has for likes from another porter (0x60d53a04, 0x141632b40) with his name. LIVE: "7 Like received from p1." Nothing is counted, so no grade can be raised by two friends who like each other all day.
One go counts 100 at most, and one player is heard every 15 s.

Echoes at a hot spring (`DSPlayerEcho`, around 0x140daeb41) end their visit with the same notice. An answer of theirs to the player's call was not found in the code.
