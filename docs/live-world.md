# world: what is still open

Structures, roads, vehicles, weather and time run live between a host and guests. What was seen and how it works: docs/re/world.md, above all sections 5.4 and 12.
Here is only what nobody has seen working yet, or what is known to be missing.

## Written and switched off in 0.5.0

Off by default because no two games were seen with them; without them every game goes by itself, as in 0.4.0. Each is switched on by a line in st2.ini, **the same for all players**.
A test needs these lines, too (the scenario's `set`), before `one_world`, `stocks_host`, `stocks`, `trains`, `ship`, `ship_host`, `other_map_host` or `twomaps` can pass.

- **`[ship]` `on=1`: the ship at the same place for all.** FAILED live (`ship_host`): the fact changes, `Ship_Move` was called, and the ship stays at the old place, 3 km away, although its entity is there. Off it lies in the other games
  where it was until the next load of the host's world.
  - do: find out where it gets lost: the queue at construction manager +0x720, the GUID behind the component at +0x810 (+0x128, +0x10) against that of construction 300 (+0x58), and whether 0x14128e3c0 called on construction 300 itself moves it.
- **`[stocks]` `on=1`: one stock of materials for all, and a guest's own crystals over a load.** The host's half passed (`stocks_host`, `one_world`: put, taken, taken back, said twice, two at once, save and load). A guest's own half never ran.
  A fault would lose or double materials in the host's save. Off, every game counts its own stores and a load brings the host's crystals.
- **`[trains]` `on=1`: the monorail's trains at the same place.** Unit tested only.
- **`[structures]` `other_map=1`: a level a guest paid for, and a road he finished, on the map where the host is not.** Never seen: the test found no auto-paver on the other map. Off, as in 0.4.0: such a road is lost when the host saves
  and loads before he goes there.

## To test

- **Players on different maps for a longer time**, each driving. Journeys to the other map and back, apart and together, went well in both directions; five minutes of play apart were not done.
  - do: the host in area 200, the guest in 100, five minutes, each driving around and putting cargo down; 'vehicles table', 'cargo hash' in both before and after; then together again
  - expect: no more rows marked gone, 'gone' and 'removed_told' do not rise, 'wrong' of 'cargo hash' 0 in both; a truck with cargo that came along has the same pieces in both
- **A crater held closed and a late joiner** (`testq.py submit craters`). Everything else about craters was seen (docs/re/world.md, section 13).
  - do: 'craters make' at about (-690, 960, 143) in area 200 makes one 90 m in radius around (-754, 1038, 128); everybody out, then a guest joins
  - expect: he has it, too, once, closed as long as the others have it closed, and what stands in it is there
- **Coming back while the crater is held closed**, and dying in it a second time: docs/live-enemies.md, the dead player in a running boss area.
- **Four to eight players.** Three real games were seen for a late join, building, paying and the race for a seat; two real games with six players without a game for building, paying (five at once)
  and a bike driven by player 7. All at one place. One real game with five players without a game driving far from each other: every visit found them within 1 m
  of where they were, and all tables equal after ten minutes (`far_apart_host`). Not seen: real games far from each other.
- **Cargo on a friend's vehicle while he drives.** A guest's piece on the host's truck, 14 m of driving by command and the guest taking it back were fine.
  - do: load a truck, let the friend drive it over rocks, look at the pieces from both sides; then try to load it while the friend sits in it
- **Two in one truck** (docs/re/ride.md, section 3, has what was seen). Not seen: a guest who joins while two ride, a scene and the private room while seated, all of it with a second real game.
  - do: `testq.py submit ride`, `ride_ends`, `ride_more`, `truck_more`; `ride_cut` kills a game and so needs a turn of its own
  - expect: the same `rider` in 'vehicles table' of all; everybody ends on the ground beside the truck and can walk; no engine runs on in a truck nobody drives
- **Cases on the hips of a rider.** The friend's game drew them from the table although the rider's own game hides them. Corrected, not seen since.
  - do: a player with cases on both hips and a weapon in one gets on, first at the wheel, then beside the driver; look at him in both games after 3 s, and again after he got off
- **A vehicle that drowns with two in it.** Not seen: the mark for it (+0x4f4 bit 14) lasts one frame on dry land, brings the message "Vehicle sunk" and stops the engine, and the driver sits on until he gets off himself.
  - do: `testq.py submit ride_alone` holds a truck under the bed of the river; it was changed for that and has not run since
- **The roof of a friend's truck while it drives.** `ride_alone` failed twice, the last time because he had slid off before it drove; it now starts from level ground and has not run since.
- **Slow building.** If a game needs more than 60 s to load what a structure looks like, the repeated request could make a second one. Read in the code, never seen. A vehicle is not asked for again while the first request is open.
- **Animals in the shelter, broken things, looks of structures, signs** (`testq.py submit shelter`, `broken`, `looks`, `signs`, two games each; docs/re/world.md, sections 16 to 19).
  Each half was seen alone (`things_host`; a guest whose host is no game). Not seen: two real games side by side, a full shelter, the settings of a hot spring and a private room.
- **A mine with only a guest beside it.** Whether it gives anything while the host is far away is not known; what makes a mine dig was not found.
- **Every weather, fire and flood side by side** (`testq.py submit disasters`): they follow facts and the weather, which are shared (section 8). All nine scenarios of the fire in the game's data start by facts or weather.
- **Avalanches:** what starts one is not known. The scripts of the level that ask for it have no names.
- **Crystals:** a guest takes one, the host still has his. The ids were seen to be equal.

- **A friend's lamp, and what glows on his suit, exoskeleton, Odradek and Dollman.** Complete, unit-tested, never seen, so it is **off**: `lights = true` under `[gear]` in `st2.ini` of every player switches it on.
  - do: with that setting `testq.py submit lamps` (one game, a double at night, own values against his), then `gadgets_two` (two games)
  - expect: the same parts glow on both, the lamp comes and goes with his, on Tomorrow the exoskeleton glows; docs/re/bodies-gear.md, 6b and 6d
- **What bola gun and sticky gun shoot, in flight.** Read in the code only, **off**: `shot = true` under `[props]`. The catapult's shell and projectile 254 are left out altogether (`Flies` in `prop_rules.hpp`).
- **The disc in flight** goes along at the double, up to 1.1 m off its way in two runs, where it bounces perhaps. `testq.py submit flight` allows for that now and has not run since.
- **The pulse of a friend's scan.** Told and received (LB with empty hands), but in the one run where a scan happened no sound could be made of `sd_hud_sonar_ping` (counter `no_sound` of the feature `scan`): it stays silent.
  - do: find out whether the resource is not loaded or `Sound_At` refuses it; `testq.py submit scan`

## Switched off: vehicles

Written for 0.5.0, never run in the real game, so off: constants at the top of `vehicle_rules.hpp`, `true` switches one on.

- `kShareHits`: a hit on a friend's vehicle counts in its owner's game only. Test: `truck_more` (two games). Until then a copy takes damage of its own, and one that breaks here stays broken here.
- `kShareLamps`: headlights. Test: `ride_alone` with `LAMPS = True` (one game). Until then a friend's lamps are always on while he drives.
- `kOneOfTwo`: the second of a vehicle made twice goes. Test: `truck_more`.
- `kTellTakenDown`: a vehicle a guest takes apart while his line is down. Test: none yet. Until then it is made again after he is back.

## Known to be missing

- **One garage for everybody** is written but switched off (`garage::kShared` in vehicle_garage.hpp; docs/re/world.md, section 5.6), so every game has its own garages, as in 0.4.0: a vehicle of the host's that a guest
  stores is lost with the guest's next load of the host's save, and one from the loaded save can be taken out once by every player.
  - seen with it on, one game and guests without a game: the list through a load, the host's menu (store, load, take out), a guest storing on the ship and the host taking it out there, a vehicle on the monorail through a load
  - not seen: a guest's own menu, two real games at all, two guests at one moment and lost words in the game (`garage_guests`: its last finished run failed, probably because the test picked another vehicle), the host a moment
    after a guest (`garage_host`), a train that brings one. Two players who recycle one vehicle at one moment may both get its materials
  - do: `kShared = true`, build, then `testq.py submit garage_guests`, `garage_host`, `garage_ship` (one game), `garage`, `garage_more` (two)
  - expect: each vehicle once, in a garage or in the world, the same list in all games
- Crystals and other pickups: each player has his own, on purpose (docs/re/world.md, section 9).
- Vehicles of enemies are left out of the table; the enemies feature moves the ones with a driver. For an empty one the host tells every 5 s where his stands, and a guest who has the same one puts it there when it is more than 2 m
  off (seen for a truck moved 12 m by hand; a camp that really starts again was not repeated). None is made or taken away: one that only one game has stays so.
- The test command `vehicles drive` often does not move a vehicle in some directions (the bike of the save, 005ce30e8ed5bb43, and a new truck), cause unknown. Riding by hand works; the pad's x gets on and off.

## Test commands

An unknown word after `structures` or `vehicles` answers with the list. `structures copy <id> [metres]` makes an own copy of any structure, a rope or ladder included. After a start wait until
'vehicles near 1' answers with a vehicle before riding one.
