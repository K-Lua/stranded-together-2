# senses: what is still open

What a friend's body does to the world, and the world to it. How it works: [re/senses.md](re/senses.md). Code: `native/mod/features/players_senses.cpp`.
Seen live means: one game with the test body beside Sam. Two real games have never run with this.

## Seen live

- Steps are heard and counted right: walking, slow, backwards, jumping, in a river; none while he stands.
- Mud, blood, tar and snow on Sam, Tomorrow and the ghost mech, and washed off again.

## To test

| What | Test | State |
|---|---|---|
| Blinking and the mouth while his voice is heard, measured at the joints | `senses_face` | never run in this form; that the jaw is channel 142 is read in the game's data |
| Blood, guard sparks and dragging at the right place on the body | `senses_face` | they are made without a crash, never seen in a picture |
| Plants bend under a friend | `senses_face`, last two pictures | the component is made, the bending never seen |
| Two lines of footprints | `senses_prints` | never run; in `senses_alone` a sandstorm hid the ground |
| Seven friends at once, and what it costs | `senses_friends` | stopped by a mistake of the test, since corrected, not run again |
| A real guest: steps, dirt, hits, who speaks | `senses` (two games) | never run |

## Known to be missing

- Fragile and Deadman stay clean: their materials have no layer for dirt. Not every character was looked at.
- Nobody looks wet. The game's paint for water shows nothing, and how it makes Sam wet is not found.
- Breath in the cold: no effect for it was found in the data, and no cold place was reached.
- A hard fall (3 to 12 m) makes no landing sound of ours on a friend: he tumbles, his feet do not come down.
- A lifted foot does something on few grounds only: the game has no entry for the others.

## Switch

`senses off` in the console of the debug mode stops all of it but the blinking and the plants, `senses on` brings it back.
