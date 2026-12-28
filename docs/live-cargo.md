# cargo: what is still open

How it works and what was seen live: `re/cargo.md`, sections 11, 13 and 16. Tested on one 100 % save with a host and one guest, and with six more players without a game
(`tools/longtest.py 2 --phantoms 6`): who made, takes, puts down, leaves or loses the line does not matter, all have the same table. `cargo tell 1` writes every change of place to the log.

## Tests

The rules without the game in them are in `cargo_rules.hpp` and `cargo_flight_rules.hpp` and run in `tests/cargo_tests.cpp`. In the real game (`tools/testq.py`, docs/testenv.md):

| test in `tests/live` | games | what it shows |
|---|---|---|
| `cargo_alone` | 1 and 2 players without one | three grab a piece at once, a delivery undone by an older save, a save made while a delivered piece is still held |
| `carts` | 1 and 1 | needs `kShareCarts`. A floating carrier: open, loaded, tied, pulled by either, ridden, carried, saved |
| `cargo_river` | 1 and 1 | pieces thrown into a river by the host and by a friend |
| `board` | 1 and 1 | needs `kShareBoard`. The coffin board pulled by the host: a friend cannot take it from his line |
| `cargo_spill` | 1 and 1 | a load lost in deep water. Not run yet; a truck without a driver and falls of 14 and 20 m took nothing off his back |
| `cargo` | 2 | from hand to hand, one grabbed by both |
| `cargo_loads` | 2 | not run yet. Picked up right after a load, an older save for a guest, joining while a loaded truck drives |
| `cargo_guest` | 2 | needs them all but the lockers, the mines and `kKnownAgain`. Not run yet. Carrier, coffin board, body, a piece of an order and the river with a guest's own hands |

## Written, but switched off in 0.5.0

0.5.0 went out without a run of two real games. What was not proven, and could lose or double cargo, is off by a constant at the top of `native/mod/features/cargo.cpp`; the game does there what 0.4.0 did. Set it to `true`, build, and run the test.

| constant | what it does | seen so far (one real game, players without one) | before it goes on |
|---|---|---|---|
| `kShareCarts` | floating carriers are pieces of the table: place, load, tied load, pulled and ridden | a friend pulls a loaded one 15.6 m, 0.00 m beside his way; tied both ways, also over a save and load; on his back and down again. The last run of `carts` was red: after the host had pulled it, it hung on his line still, and the table was 2 m off | `carts` green, then `cargo_guest`. Which button takes a cart off the line is not known (hold X did not) |
| `kShareBoard` | a coffin board on a player's line is his, though nobody drives it | the last run of `board` was red: a friend got the board the host pulled. Since then it is known by its place on the line (`BoardOnLine`), not run yet | `board`, `cargo_guest` |
| `kShareBodies` | bodies are pieces of the table | a "Body Bag" made by a command: picked up, seen on the back, put down, taken by a friend, tables equal | a body of a real enemy with two games: his body lies in every game, so it may be there twice when one is picked up |
| `kShareLockers` | what a player takes out of a public locker (strangers' cargo) is shared from then on | nothing | two games, by hand |
| `kHostMines` | a guest's game leaves out the pieces its mines make, he gets the host's | nothing. A guest alone at a mine would perhaps get none at all | how a mine digs (re/world.md) |
| `kOrderNumbers` | an order number that changes at pick-up, or was refused, is written into the records that exist already | nothing | `cargo_guest` (six races for a piece of an order) |
| `kKnownAgain` | who comes back under another player number finds the piece he had just made, not a second one | unit test of the mark only | two games, the line cut right after `cargo make` |

Two worlds are equal when `cargo hash` gives the same `table` on all, and `wrong` and `open` are 0 on each. The games are asked one after the other: only a difference that stays for some
seconds is one. Where a porter walks with his load is told now and then without a word in the log, and is not in the hash (`RowHash`). `strays` are pieces that only that game has.

## Not proven live

- **A fourth real game and more.** Three were seen; players 4 to 8 were so far only partners on the line: they hold the table and act, but no such game created and parked the pieces.
- **A slow line.** Both games ran on one PC. In 57 races for one piece there was always one holder, but the host never had to refuse: the table was quicker than the loser's question.
- **State byte 4** is taken as "gone" after 3 s. No piece was seen in it, neither broken nor delivered.
- **The shelves of "Deliver and Report" by hand.** The private locker's screen was used by hand and the table was right as soon as it closed. Deliveries at a terminal were made by the long test.
- **Joining while a loaded truck drives, a piece picked up in the first moments after a load, an older save with a real guest**: `cargo_loads`.
- **A load that a fall or the water scatters**: `cargo_spill`. Only `cargo drop` of everything at once was seen.
- **A guest who was away for more than 5 minutes** still wears everything afterwards. Seen after 46 s only.
- **A piece that still rolls** picked up by a third player. Needs three games.
- **A loaded truck driven by hand.** It was moved with `vehicles drive`, for 25 m, with two equal trucks near.
- **30 minutes and more in one world**; the longest run was 28, and the guest loaded once in it.

## Known limits

- A piece whose truck cannot be found stays for 30 s in the truck this player drives, and is then parked until it is found.
- While a player stands in a terminal or a menu his game changes no cargo: `open` is above 0 there and goes back to 0 when he leaves.
- After a load of the host a guest stands where the host stands.
- What a guest did while his line was down counts when he is back, unless somebody else moved the same piece since: then the table rules.
- If the host goes back to an older save and the guests do not reload, a new host piece can match a leftover piece of the same kind and id in a guest's world.
- Parked pieces count towards the game's category limits. Refused creations are tried again every 2 s.
- A guest's copies of his equipment are in no save, on purpose: they are made again from the host's when he joins.
- Pieces that lie on a terminal shelf from the start are shared only once somebody takes them out.
- Not shared in 0.5.0, as in 0.4.0: floating carriers and what lies on them, bodies, strangers' cargo from the public lockers. Everybody has his own, the others do not see it move.
- Every game digs in its mines by itself, so a mine may give each player his own pieces.
- A mission key that changes at pick-up is shared in the table but not written into records that already exist in the other games.
- If a guest returns under another player number just after making a new piece whose answer was lost, that piece can exist twice.
- Handing a piece to another player: no such action was found in the game's code (`re/cargo.md`, 16; its data was not searched). In play it is put down and picked up; `cargo give` is a command for tests.
- A floating carrier that lies loose unfolds by itself in every game, that is the game's rule.
- The coffin board on the ground is a vehicle. The one in a player's backpack is his own and is not drawn, not even in his own game.
- A plain fall scatters no load: the game does it in the tumble after certain hits (`DropBaggageAnimEvent`).
- A thrown piece is drawn as far behind as the thrower's body and a little more (0.12 to 0.18 s on one PC), so it can hit something on the thrower's screen a moment before it does on the others'.
- A piece led by another player's game takes no damage here and pushes nothing hard: its mover's game decides.

## Measuring a throw

`cargo trail <id> <seconds>` notes where the piece is drawn in every frame, `cargo trail` returns it; ask it in both games for the same piece and compare by the time in it.
Seen on one PC at 30 pictures a second, 28 throws by hand (pad: hold RT with the piece in the right hand, B, let go of RT, B again): largest step 0.6 to 1.1 m where the thrower's own
is 0.6 to 1.05 m, 0.02 to 0.05 m beside the thrower's line on average, up to 1 m where it hits something, the same resting place. Before, by the table alone, a step was up to 7.5 m.
With 2 % of the packets lost, 80 ms and 20 ms of jitter the steps are the same, about 0.2 s behind. 19 pieces let go of at once came to the same places in both games.
A player without a game throws with `throw <n> <id>` in `st2_phantoms`: so host and guest both see a third one's throw.
