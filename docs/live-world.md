# world: what is still open

Structures, roads, vehicles, weather and time run live between a host and guests. What was seen and how it works: docs/re/world.md, above all sections 5.4 and 12.
Here is only what nobody has seen working yet, or what is known to be missing.

## To test

- **Players on different maps for a longer time**, each driving. Journeys to the other map and back, apart and together, went well in both directions; five minutes of play apart were not done.
  - do: the host in area 200, the guest in 100, five minutes, each driving around and putting cargo down; 'vehicles table', 'cargo hash' in both before and after; then together again
  - expect: no more rows marked gone, 'gone' and 'removed_told' do not rise, 'wrong' of 'cargo hash' 0 in both; a truck with cargo that came along has the same pieces in both
- **A structure's level raised by a guest on the map where the host is not.** A road he paid for, a generator, a bike and cargo were all there, once, when the host came.
- **A crater and a late joiner.** Everything else about craters was seen (docs/re/world.md, section 13).
  - do: 'craters make' at about (-690, 960, 143) in area 200 makes one 90 m in radius around (-754, 1038, 128); everybody out, then a guest joins
  - expect: he has it, too, once. Seen in both tables and both games with the same angle; nobody looked at the pictures
- **Coming back while the crater is held closed**, and dying in it a second time: docs/live-enemies.md, the dead player in a running boss area.
- **Four to eight players.** Three real games were seen for a late join, building, paying and the race for a seat; two real games with six players without a game for building, paying (five at once)
  and a bike driven by player 7. All at one place. Not seen: players far from each other, each driving.
- **Cargo on a friend's vehicle while he drives.** A guest's piece on the host's truck, 14 m of driving by command and the guest taking it back were fine.
  - do: load a truck, let the friend drive it over rocks, look at the pieces from both sides; then try to load it while the friend sits in it
- **Two in one truck** (docs/re/ride.md): on and off, at rest and at 10 m/s, and saves were seen. Not seen, or only while riders and craters shared one type number (before 2026-12-27, 17:53):
  - do: a third player at a full truck (`st2_phantoms`: `beside`); a guest who joins while two ride; the passenger gets off at speed; the truck breaks (+0x910 = 0) or drowns (+0x4f4 bit 14);
    the line of the driver, then of the passenger, is cut; death, a scene and the private room while seated; somebody on the roof while it drives off
  - expect: the game's own refusal; the same `rider` in 'vehicles table' of all; everybody ends on the ground beside the truck and can walk; no engine runs on in a truck nobody drives
- **A body at the wheels** (docs/re/world.md 5.5). The capsule is no longer deleted while its player gets on. Three rounds at a truck went well, that proves little: the crash came once in about thirty.
  - do: `python tools/testq.py submit wheels`, the same with a bike; then a friend who leaves, and one who changes his character, right beside a wheel
  - expect: no crash; 'players list' says "let through" while he sits and "solid" when he stands again
- **Cases on the hips of a rider.** The friend's game drew them from the table although the rider's own game hides them. Corrected, not seen since.
  - do: a player with cases on both hips and a weapon in one gets on, first at the wheel, then beside the driver; look at him in both games after 3 s, and again after he got off
- **Player-made vehicles far from everybody.** The host's game may remove them for reasons of its own; they are then gone for all.
- **Slow building.** If the host's game needs more than 20 s for a guest's vehicle, or 60 s for a structure, the repeated request could make a second one. Read in the code.
- **A road finished by a guest on the map where the host is not**, and the host saves and loads before he was there: read in the code, his save does not have it.
- **Monorail trains:** each game drives its own and stops them in menus and scenes, so they are probably not at the same place (docs/re/world.md, section 4).
- **Fire and flood:** both follow facts and the weather, which are shared (docs/re/world.md, section 8). Not compared in running games.
- **Crystals:** a guest takes one, the host still has his. The ids were seen to be equal.

## Known to be missing

- Crystals and other pickups: each player has his own, on purpose (docs/re/world.md, section 9).
- Vehicles of enemies are left out of the table; the enemies feature moves the ones with a driver. For an empty one the host tells every 5 s where his stands, and a guest who has the same one puts it there when it is more than 2 m
  off (seen for a truck moved 12 m by hand; a camp that really starts again was not repeated). None is made or taken away: one that only one game has stays so.
- The test command `vehicles drive` often does not move a vehicle in some directions (the bike of the save, 005ce30e8ed5bb43, and a new truck), cause unknown. Riding by hand works; the pad's x gets on and off.
- A player who joins while a crater is still closed has it open: a save does not say that it waits. A structure of the save inside it is missing in his game.

## Test commands

An unknown word after `structures` or `vehicles` answers with the list. `structures copy <id> [metres]` makes an own copy of any structure, a rope or ladder included. After a start wait until
'vehicles near 1' answers with a vehicle before riding one.
