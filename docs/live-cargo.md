# cargo: what is still open

How it works and what was seen live: `re/cargo.md`, sections 11 and 13. Tested on one 100 % save with a host and one guest, and with six more players without a game
(`tools/longtest.py 2 --phantoms 6`): who made, takes, puts down, leaves or loses the line does not matter, all have the same table. `cargo tell 1` writes every change of place to the log.

## Built and tested without the game only: run these first

The rules without the game in them are in `cargo_rules.hpp` and run in `tests/cargo_tests.cpp`. What the game does with them was not seen yet.

- **A truck that was moved while a player joined**: the load finds it by its driver (`Which`). Live only a piece put on a truck under way was seen: it rode along at once.
- **What a guest picks up between his load and the first complete table** stays with him (`JustTaken`).
- **A load that a fall scatters**: only `cargo drop` of everything at once was seen. A fall from 11 m took nothing off his back.
- **A piece thrown into water** or carried off by a river. The way is told 10 times a second then, for up to 90 s.
- **A piece that still rolls** can be picked up by a third player. Needs three games.
- **The delivered count** goes back when the host loads a save from before the delivery.
- **A guest who was away for more than 5 minutes** still wears everything afterwards. Seen after a restart of the host's game (away for 46 s) only.
- **The 30 s a held creation may wait** do not run on through a load of the host.

Two worlds are equal when `cargo hash` gives the same `table` on all, and `wrong` and `open` are 0 on each. The games are asked one after the other: only a difference that stays for some
seconds is one. Where a porter walks with his load is told now and then without a word in the log, and is not in the hash (`RowHash`). `strays` are pieces that only that game has.

## Not proven live

- **A fourth real game and more.** Three were seen; players 4 to 8 were so far only partners on the line: they hold the table and act, but no such game created and parked the pieces.
- **A slow line.** Both games ran on one PC. In 57 races for one piece there was always one holder, but the host never had to refuse: the table was quicker than the loser's question.
- **State byte 4** is taken as "gone" after 3 s. No piece was seen in it, neither broken nor delivered.
- **Terminal shelves and the locker screens.** Loading into a locker and onto a truck was done with `cargo load`, not in the menus.
- **A loaded truck driven by hand.** It was moved with `vehicles drive`, for 25 m, with two equal trucks near.
- **30 minutes and more in one world**; the longest run was 28, and the guest loaded once in it.

## Known limits

- A piece whose truck cannot be found stays for 30 s in the truck this player drives, and is then parked until it is found.
- While a player stands in a terminal or a menu his game changes no cargo: `open` is above 0 there and goes back to 0 when he leaves.
- After a load of the host a guest stands where the host stands.
- What a guest did while his line was down counts when he is back, unless somebody else moved the same piece since: then the table rules.
- If a guest returns under another player number just after making a new piece whose answer was lost, that piece can exist twice.
- If a save happens in the 10 s in which the host holds a piece delivered by a guest, it stays in the save as an invisible record in slot 60. Harmless, but it takes a
  place in the category limits.
- If the host goes back to an older save and the guests do not reload, a new host piece can match a leftover piece of the same kind and id in a guest's world.
- Parked pieces count towards the game's category limits. Refused creations are tried again every 2 s.
- A guest's copies of his equipment are in no save, on purpose: they are made again from the host's when he joins.
- Pieces that lie on a terminal shelf from the start are shared only once somebody takes them out. Online cargo of strangers (public lockers) is not shared.
- A mission key that changes at pick-up is shared in the table but not written into records that already exist in the other games.
- Handing a piece directly to another player exists only as `cargo give`. In play it is put down and picked up.
- Not shared: floating carriers (carts) as pieces and what lies on them. Their mover (`DSCartMover`) has no way to be given a speed, and where the game keeps "folded or
  open" is not known. A cart thrown or pulled by one player is not seen by the others.
- The coffin board is a vehicle, bodies belong to the enemies, thrown grenades to the shots. Public lockers are filled by the game's servers for each account.
- A thrown piece is drawn as far behind as the thrower's body and a little more (0.12 to 0.18 s on one PC), so it can hit something on the thrower's screen a moment before it does on the others'.
- A piece led by another player's game takes no damage here and pushes nothing hard: its mover's game decides.

## Measuring a throw

`cargo trail <id> <seconds>` notes where the piece is drawn in every frame, `cargo trail` returns it; ask it in both games for the same piece and compare by the time in it.
Seen on one PC at 30 pictures a second, 28 throws by hand (pad: hold RT with the piece in the right hand, B, let go of RT, B again): largest step 0.6 to 1.1 m where the thrower's own
is 0.6 to 1.05 m, 0.02 to 0.05 m beside the thrower's line on average, up to 1 m where it hits something, the same resting place. Before, by the table alone, a step was up to 7.5 m.
With 2 % of the packets lost, 80 ms and 20 ms of jitter the steps are the same, about 0.2 s behind. 19 pieces let go of at once came to the same places in both games.
A player without a game throws with `throw <n> <id>` in `st2_phantoms`: so host and guest both see a third one's throw.
