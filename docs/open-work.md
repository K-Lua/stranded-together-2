# What is open

Open problems and missing pieces are [issues on GitHub](https://github.com/TrollTaylor/stranded-together-2/issues). The points of each feature that nobody has seen working yet, with the steps to test them, are in:

- [live-campaign.md](live-campaign.md): orders, facts, facilities, story scenes
- [live-cargo.md](live-cargo.md): cargo
- [live-enemies.md](live-enemies.md): bandits, BTs, bosses
- [live-world.md](live-world.md): structures, roads, vehicles, craters, weather

The standard long test is `python -u tools/longtest.py 2 --phantoms 6` ([testenv.md](testenv.md)): two real games and six players without a game.
