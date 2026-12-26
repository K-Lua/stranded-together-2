# cargo: what is still open

How it works and what was seen live: `re/cargo.md`, sections 11 and 13. Tested on one 100 % save with a host and one guest, and with six more players without a game
(`tools/longtest.py 2 --phantoms 6`): who made, takes, puts down, leaves or loses the line does not matter, all have the same table. `cargo tell 1` writes every change of place to the log.

## Built and tested without the game only: run these first

The rules without the game in them are in `cargo_rules.hpp` and run in `tests/cargo_tests.cpp`. What the game does with them was not seen yet.

- **A piece that still rolls** can be picked up by a third player. Needs three games.
- **The delivered count** goes back when the host loads a save from before the delivery.
- **A guest who was away for more than 5 minutes** still wears everything afterwards. Seen after a restart of the host's game (away for 46 s) only.
- **The 30 s a held creation may wait** do not run on through a load of the host.

Two worlds are equal when `cargo hash` gives the same `table` on all, and `wrong` and `open` are 0 on each. `strays` are pieces that only that game has.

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
- A moving vehicle's position is up to 5 s old, so its load can stay invisible to others until it stops.
- What a guest picks up in the first moments after a load, before he has the whole table, is likely put back (seen once, right after the join; the cause is a guess).
- What a guest does with cargo while his connection is down is undone when he is back: the table rules.
- If a guest returns under another player number just after making a new piece whose answer was lost, that piece can exist twice.
- If a save happens in the 10 s in which the host holds a piece delivered by a guest, it stays in the save as an invisible record in slot 60. Harmless, but it takes a
  place in the category limits.
- If the host goes back to an older save and the guests do not reload, a new host piece can match a leftover piece of the same kind and id in a guest's world.
- Parked pieces count towards the game's category limits. Refused creations are tried again every 2 s.
- Pieces that a guest's game made (his copies of the equipment too) have no record in the host's game while he carries them: they are not in the host's save.
- Pieces that lie on a terminal shelf from the start are shared only once somebody takes them out. Online cargo of strangers (public lockers) is not shared.
- A mission key that changes at pick-up is shared in the table but not written into records that already exist in the other games.
- Handing a piece directly to another player exists only as `cargo give`. In play it is put down and picked up.
- Not shared: vehicles and carts as pieces, bodies, the coffin board, thrown items, ammunition inside weapons.
