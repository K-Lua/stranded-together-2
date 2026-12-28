# What is open

Open problems and missing pieces are [issues on GitHub](https://github.com/TrollTaylor/stranded-together-2/issues). The points of each feature that nobody has seen working yet, with the steps to test them, are in:

- [live-campaign.md](live-campaign.md): orders, facts, facilities, story scenes
- [live-cargo.md](live-cargo.md): cargo
- [live-enemies.md](live-enemies.md): bandits, BTs, bosses
- [live-world.md](live-world.md): structures, roads, vehicles, craters, weather
- [live-senses.md](live-senses.md): steps, dirt, hits, faces and plants of friends
- [live-status.md](live-status.md): how a friend is and what he is doing, likes

The standard long test is `python tools/testq.py submit long --label <you>` ([testenv.md](testenv.md)): two real games and six players without a game.

## A guest on a screen while the host loads

- Seen with one real guest and a host without a game: the map, every page of the ring terminal and photo mode are shut and the load begins within a second. With two games: `tests/live/net_screens.py`, never run.
- At the delivery terminal, on its pages, in the preparation page and in the private room the load goes the way of 0.4.0, with the page left open. Never seen what becomes of the page, and whether Sam can use a terminal afterwards. Shutting the
  page by force is not the way ([save-flow.md](re/save-flow.md), 6.1).
- A map opened in the 0.4 s before the load holds it until the player closes the map, as in 0.4.0.

## Friends and their weapons, not seen yet

- The launcher held at the start: the friend's hand is empty after it was put away, also after a load (seen in one game, at the test body). With two games: `tests/live/hand_weapon.py`.
- What lasts at weapons (fire, gas, water, sparks) is off by default ([shots.md](re/shots.md), "What lasts"): `tests/live/shooters.py` with two players without a game, `tests/live/mech_weapons.py` with two games.
- Another player's shots with three players: `tests/live/shooters.py`. The drum of a revolver from close by, and blows with bare hands.
- Another character than Sam climbing a rock (the game offers "Climb" at (764.6, 716.6, 184), the rock is on the left on the way south-east) and resting (holding circle is not it, it evades).
- The new heights of the cap, the knitted hat and the rat on Tomorrow, from the front.
