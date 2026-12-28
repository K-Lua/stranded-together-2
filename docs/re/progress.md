# What a player earned: play record, likes, skills, training, music, vehicle presets, difficulty

Game 1.10.89.0. READ: from the code. LIVE: seen in the running game. The code is `features/players_progress.cpp`, the rules `players_progress_rules.hpp`.

A guest plays in a copy of the host's save, and every load brings the host's numbers again. His own are kept in files of the mod's and put back.

## 1. Whose is what

| What | Whose | Why |
|---|---|---|
| Orders done, by kind (u32 0x17 to 0x1e of the play record) | shared, the host's stay | MissionSucceed (0x141396730, by 0x140c02850) counts them in every game, whoever ends the order. Put back they would be counted twice |
| u32 0x76 of the play record | the game's | it is made anew with every load, from the trophies |
| u64 7 of the play record | the game's | the seconds played: the game writes its clock there all the time |
| Everything else in the play record: points and grade of the porter, best grade, distances, times, deliveries, fights, and how it all stood at the last rest | the player's | the game counts what its own player does |
| Likes: in all, by kind, and those the next rest makes points of | the player's | the same. The likes of a facility are another manager's (0x14623e4d8) and shared |
| Skills unlocked | both | the host's stay unlocked, the player's own are added. Nothing is taken away |
| Skills switched on, and their order | the player's | he chose them. Not more than the capacity, which comes from the facilities and is the host's |
| Training results, music player, the three vehicle presets | the player's | the same |
| Difficulty | the host's, for all | one world |

The own values go back as they were, not as a difference: what the host's world already has cannot be added to them. If the host goes back to an older save, the player keeps what he earned after it, and doing the
same order again gives him its points again.

## 2. The files

`progress\<account>-<campaign>-0.st2` and `-1.st2` in the instance folder. `<account>` is the mark of the Steam account as in `saves`, `<campaign>` is `transfer::Campaign()`: a second host, or a new game of the same one,
begins from his save again. Two files take turns, each with a number and a checksum over all of it: the whole one with the higher number counts, the next one goes over the other. So a file that is cut or damaged costs at
most the last few seconds. A part that this version does not know, or whose size is wrong, is left out and the others are used.

Written at the latest 10 s after something changed, 1 s after a skill, a preset or a training result, and when the world ends. A first join has no file: the player starts with what the host's save has.

Put back half a second after the world stands, once for each load. How it knows: `PlayRecord_Load` (0x140c007a0) runs for every save that is loaded and for nothing else; a change of the area does not call it. If the game
faults over one part, nothing is learnt from that world, and the files stay as they are.

## 3. The game's managers

All READ, addresses in `tools/re/bindings/progress.json`.

- **Play record** [0x14623e5e8]. +0x18: a block of 1000 bytes, 16 u32 of mask, then u32[0x79] at +0x40, u64[9] at +0x228 and double[0x2f] at +0x270, each behind a mask of its own; the getters take it off. +0x28: 0xa8 bytes, how
  it stood at the last rest, plain. The setters (0x140c00b50, 0x140c00d70, 0x140c00e60, 0x140c00c30, 0x140c00fa0) call listeners and trophies, so the mod writes the difference behind the mask instead.
  Points of the five porter grades: u64 0 to 4; the grades: u32 0 to 4, the best ones 5 to 9. A rest (0x140c01870) turns the pending likes into points, sets the grade and unlocks skills by it (0x140be38d0).
- **Likes** [0x14623f9b8]: +0x10 SRWLOCK, i64[6] at +0x20, i64[26] by kind at +0x50, i64[26] pending at +0x120. The list at +0 is other people's.
- **Skills (APAS)** [0x14623e5d0]: +8 capacity, +0x30 instance*[0x37] (0 to 3 are built in), +0x1e8 u8 the active ones in their order, +0x220 how many, +0x238 u32 the mark of each in saves. Instance: +8 place on the board,
  +0x78 active, +0x79 seen, +0x7a its number. `Apas_Unlock` finds a free place itself.
- **Music** [0x14623e630]: 0x1910 bytes at +0, with +0x1904 from +0x1930 and +0x190c from +0x1911, as the save has them.
- **Training** [0x14623e498]: map at +0x3a0 from the mission to its result, +0x18c u32. Its reader empties nothing and
  changes no result that is there (LIVE: the host's 200 stayed over the player's 199), so the mod empties the map first. While a training runs it reads nothing.
- **Vehicle presets** [0x14623e628]: SRWLOCK at +0, three records of 0x20 at +0x50048: u16[4], u32, u32, String, the user who made it.
- **Difficulty** [[0x146281f68]+0xa0]: +1 the level, +0x48 "Brutal", which goes with level 3. The game's menu (0x14160e300) writes these two and nothing else. The host tells both (`kRules`), and every guest has them within a
  second. In a world that is sent, and in the mod's own saves, Brutal is 4.

## 4. The game's readers and writers

A manager's part of a save is written by a function (unused, writer) and read by one (unused, reader), and both work on a stream in memory.

- Writer: +0x1188 stream (calls: +8 write, +0x30 tell), +0x1194 bit 0: no marks around the sections, +0x1648 a count, +0x1198 a table.
- Reader: +0x1060 stream (+0x18 read, +0x28 seek, +0x30 tell), +0x1068 begin, +0x106c size, +0x1090 the map of the sections {entries*, count, capacity}, an entry of 0x18: offset and above it the version, tag, hash = CRC-32C of
  the tag | 0x80000000. +0x10a0 bit 0 must be 0.
- Before and after a section stands a mark: h = crc(0x12345678), mark = ((h >> 2) + h * 0x40 + crc(tag) + 0x9e3779b9) ^ h. **A wrong one ends the game at once.** `Wrap` and `Tags` make them, `tests/progress_tests.cpp` looks them up
  as the game does.

Pipe commands: `progress state`, and for tests `progress level|count|points|sum|like|unlock|switch|preset|keep|back`.

## 5. What is proven

LIVE, one real guest with a host without a game: grade points, counters, sums, likes, skills switched on, training, music and presets are his again after a load, the orders done by kind stay the host's; the same with the newer file cut in
half during the load; every level and Brutal reach him in less than a second, and he cannot change them himself. LIVE, one game alone: what was put back is what the game itself saves and loads.
Not seen live: a skill unlocked by the guest (the test save has no more to unlock), the training left alone while one runs, two real games, a real host's menu.
How a load begins while a page is open: save-flow.md, 6.1.
