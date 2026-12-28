# campaign: still open

Orders, facts, the chiral network, facilities, shared scenes, the agreed skip, a death by command and the reload of a held world were run with a
host and one guest. Orders were also accepted by one, carried by all and handed in by another at a real terminal, and accepted and given up by players 7 and 8 (without a game).
A guest who quit or whose game was killed came back to equal orders and facts; an order accepted while he was away was his too. What was seen is in docs/re/missions.md. This is what no run has shown yet.

`campaign busy <seconds>` makes a game behave as if its player stood in a scene or a menu: a host decides nothing about facts, network and
facilities meanwhile. `campaign busy 0` ends it.

## Probes

- **A place question that waits through a load of the host**
  - do: Host `save`, wait 5 s, `campaign busy 120`. Guest `campaign points <facility> 100` at a facility that is not at its maximum. When the host's `campaign state` shows
    places_to_decide 1: host `save load`, then `campaign busy 0`
  - expect: places_to_decide is 0 right after the load, the points are gone in both. Facts were seen to do this; points only with the host's game ended and started again.
- **An answer that takes more than 5 minutes**
  - do: Host busy for longer than that while a guest's points wait
  - expect: The guest goes back to the table's points and gets no second reward for a level he already had.
- **A real death**
  - do: Die with an order running that forbids it, close to the other player
  - expect: mission_death_fails above 0, and the order runs on in both. A fatal fall of a guest was seen: 43 orders ran on, and the revival scene stayed his own.
- **A story scene that begins at a terminal**
  - do: Hand in a main order at a terminal; `campaign state` in both
  - expect: Kind 1 is shared even there. If it is kind 0, only the player at the terminal sees it.

- **A game that stands still among eight**
  - do: Six `st2_phantoms`, a scene that both real games watch, all wish to skip but one phantom, that one `watch <n> 22`
  - expect: The skip comes about 10 s later. Seen with one real guest whose game was stopped, not with more players.
- **Several guests after one scene**
  - do: Three real games in one scene, nobody walks
  - expect: After 4 s the guests stand on two places beside the host. Seen with one guest, in a narrow room.

## Known gaps

- An order that somebody ends goes on for a player who has its cargo on a terminal's pages, until he has left the terminal: the game crashes when the pieces vanish
  under these pages (0x141196519, 0x141236f84). Seen with the host and with the guest at the terminal, back to the order list and out by HEAD OUT.
- A scene that waits in the dark for its place because the story leads there of itself (not stepped by a command) was seen only on the same map. The way out of the dark (docs/re/missions.md, 6.3)
  was proven with networks stepped there by hand.
- The private room was entered by stepping its network, not through a terminal. The guest was not drawn into the scene; his picture was black before the scene began, from that kind of entry.
- The messages of an order's steps are not sent: each game begins and ends the same steps (sections) and says them by itself. A step that begins while
  somebody is in a scene, a menu or a terminal begins for him after it; one that is over by then does not begin for him any more. An order that begins a finished step a second time does so
  for everybody. When a player begins it whose own script never came to it the first time, it begins 15 s after the order has come to a stop.
- A full-screen movie that a place starts plays only for who walks in. One that belongs to an order's start, end or step should play for everybody, since every game runs that itself: read in the code. One
  inside a scene is shared with the scene: seen at the host (tests/live/story_movie.py), not yet with a real guest. The game has a state for "in-game cutscenes" (bit 20) too, but this version never uses it (docs/re/missions.md, 6.2).
- Vec3, WorldPosition and float facts are not shared (floats with campaign.floats=1): the ones that are saved are about this player's own hints and his distance to a sandstorm (docs/re/missions.md, 3.1).
- What is new or read in the corpus is each player's own; that an entry is open is shared. The host opens what guests found only while he stands in the world.
- Three parts are written but off, as no real guest has played them. Each is a line in the settings, the same one for every player; without it all is as in 0.4.0:
  - `campaign.lost_orders=1`: orders for lost cargo are everybody's, like the others (docs/re/missions.md, 2.9). A guest's own ones are the host's only once he is asked, about 5 s later. Off, each game makes up and
    counts its own. Seen at the host with a simulated guest (tests/live/story_alone.py); that such an order is written off when a load takes it along was not seen by itself. To do: tests/live/lost_orders.py.
  - `campaign.offline_orders=1`: an order that a guest ends, gives up or begins while his line is down is told when it is back. Off, an order he handed in meanwhile goes on for all, though its cargo is delivered.
    Never run. To do: tests/live/order_offline.py.
  - `campaign.fact_sweep=1`: a guest's fact that stays different from the host's for 10 s is set to it again. Never run with a guest.
- With a real guest, not seen either: the way back into a refused step, two scenes at once, a film in a scene, an answer after more than 5 minutes. Tests: story_steps, story_long, story_movie.
- Online orders and aid requests of the online service cannot come
  in a session, which runs offline.
- Nobody waits for a player whose game shows another scene, or none, for longer than 8 s, in the dark 15 s, or whose game stands still for 10 s: skip and end go on without him. He finishes his own,
  and sees the next one from its start afterwards.
- At most four shared scenes at a time; one more stays with the player who sees it. What it changes (orders, facts) is everybody's all the same.
- What to say in a scene each player chooses for himself. The game of who is done first goes on, and he waits for nobody.
- Fact changes between a load and the first look (10 s on a guest, 3 s on the host) are measured against what the save says and are told late, not lost. Where the
  table already has the fact, a guest takes the table's value. One fact, 83bd28c200f44aa0a24b62e0e3e2e67e, is written by the game itself at every load of a save, so it is told as well; it is the same for all.
- Two players who raise the same number by the same amount before the host has answered: it counts once.
- If the host's own game reloads after his death, the world goes back for everybody.
- The run states 90 and 100 were never seen in a run.
