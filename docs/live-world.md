# world: what is still open

Structures, roads, vehicles, weather and time run live between a host and guests. What was seen and how it works: docs/re/world.md, above all sections 5.4 and 12.
Here is only what nobody has seen working yet, or what is known to be missing.

## To test

- **Players on different maps for a longer time**, each driving. Journeys to the other map and back, apart and together, went well in both directions; five minutes of play apart were not done.
  - do: the host in area 200, the guest in 100, five minutes, each driving around and putting cargo down; 'vehicles table', 'cargo hash' in both before and after; then together again
  - expect: no more rows marked gone, 'gone' and 'removed_told' do not rise, 'wrong' of 'cargo hash' 0 in both; a truck with cargo that came along has the same pieces in both
- **A structure's level raised by a guest on the map where the host is not.** A road he paid for, a generator, a bike and cargo were all there, once, when the host came.
- **A crater and a late joiner.** Everything else about craters was seen (docs/re/world.md, section 13).
  - do: 'craters make' at about (-690, 960, 143) in area 200, everybody out, save, then a guest joins
  - expect: he has it, too, once
- **Coming back while the crater is held closed**, and dying in it a second time: docs/live-enemies.md, the dead player in a running boss area.
- **Four to eight players.** Three real games were seen for a late join, building, paying and the race for a seat; two real games with six players without a game for building, paying (five at once)
  and a bike driven by player 7. All at one place. Not seen: players far from each other, each driving.
- **Cargo on a friend's vehicle while he drives.** A guest's piece on the host's truck, 14 m of driving by command and the guest taking it back were fine.
  - do: load a truck, let the friend drive it over rocks, look at the pieces from both sides; then try to load it while the friend sits in it
- **A vehicle hit by electricity.** The game makes it unusable for a while. This state is not sent, and whether both games show it was not looked at. Where the game keeps it was not found.
- **Player-made vehicles far from everybody.** The host's game may remove them for reasons of its own; they are then gone for all.
- **Slow building.** If the host's game needs more than 20 s for a guest's vehicle, or 60 s for a structure, the repeated request could make a second one. Read in the code.
- **A road section that is destroyed** is not taken back on the guests: only finished sections and the condition of the rails are passed on.
- **Monorail trains, fire and flood:** whether they are the same in all games is not known.

## Known to be missing

- Engine sound and exhaust of a friend's vehicle: the copy has no driver.
- Vehicle parts or colour changed after the vehicle was made.
- Crystals and other pickups: each game has its own. It is not proven that their ids are equal.
- Vehicles of enemies are left out here; the enemies feature moves the ones with a driver. An empty one stays where each game has it: after a camp was reset the host's truck was back at its start and the guest's 70 m away.
- The test command `vehicles drive` often does not move a vehicle in some directions (the bike of the save, 005ce30e8ed5bb43, and a new truck), cause unknown. Riding by hand works; the pad's x gets on and off.
- A parked bike can slide up to a metre on a slope in one game: only more than 4 m is put right.
- A player who joins while a crater is still closed has it open: a save does not say that it waits.

## Test commands

An unknown word after `structures` or `vehicles` answers with the list. `structures copy <id> [metres]` makes an own copy of any structure, a rope or ladder included. After a start wait until
'vehicles near 1' answers with a vehicle before riding one.
