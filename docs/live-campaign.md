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
  for everybody, but a player whose own script never came to it the first time cannot be the one who begins it, for 10 s.
- A full-screen movie that a place starts plays only for who walks in. One that belongs to an order's start, end or step should play for everybody, since every game runs that itself: read in the code, no run
  has shown one. In-game cutscenes (state bit 20) follow their networks and are not started for others.
- Vec3 and WorldPosition facts are not shared, floats only with campaign.floats=1.
- What is new or read in the corpus is each player's own; that an entry is open is shared. The host opens what guests found only while he stands in the world.
- Orders with ids of one machine (lost cargo, aid requests, online) stay each player's own: their numbers come from a counter of that machine, so the same number is another order elsewhere, or none.
  The points they earn count for all.
- Nobody waits for a player whose game shows another scene, or none, for longer than 8 s, in the dark 15 s, or whose game stands still for 10 s: skip and end go on without him. He finishes his own,
  and sees the next one from its start afterwards.
- One shared scene at a time; a second one stays with the player who sees it. What it changes (orders, facts) is everybody's all the same.
- What to say in a scene each player chooses for himself. The game of who is done first goes on, and he waits for nobody.
- Fact changes between a load and the first look (10 s on a guest, 3 s on the host) are measured against what the save says and are told late, not lost. Where the
  table already has the fact, a guest takes the table's value. One fact, 83bd28c200f44aa0a24b62e0e3e2e67e, is written by the game itself at every load of a save, so it is told as well; it is the same for all.
- Two players who raise the same number by the same amount before the host has answered: it counts once.
- If the host's own game reloads after his death, the world goes back for everybody.
- The run states 90 and 100 were never seen in a run.
