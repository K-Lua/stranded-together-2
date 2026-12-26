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
- **Facts that differ without being shared**
  - do: `campaign hash` in both right after a join and after some play: compare saved_facts, not only facts
  - expect: Equal, or every fact that differs has a reason. 'here' and 'table' cover only what was published. Seen equal after a join, after four loads by the
    host and after 25 minutes. In a new game four saved facts were only in the guest's list: three are 0,
    83bd28c200f44aa0a24b62e0e3e2e67e is 1. The host's game never wrote it; why, was not looked at. The script of a facility sets ac470663d23e430eb520bf5401ef8664 in each game to another value right after a load (docs/re/missions.md, 3.3).
- **A story scene while one player is on the other map.** On the same map a far player is taken to it (docs/re/missions.md, 6.3).
  - do: The host on foot into a scene of the story whose order goes on by itself, the guest in the other area; `campaign state` and `shot` in both
  - expect: Not known. If his game goes on to a scene there it waits in the dark for a place that cannot load, and the mod moves nobody to another map.
- **A story scene that begins at a terminal**
  - do: Hand in a main order at a terminal; `campaign state` in both
  - expect: Kind 1 is shared even there. If it is kind 0, only the player at the terminal sees it.
- **More than two players**
  - do: Host and two guests: a skip wished by one, two and three of them, one guest dead or away. Orders from each were seen, with players 3 to 8 without a game.
  - expect: One outcome everywhere. The skip runs only with the last wish; dead and distant players hold nobody up.
- **What the fact filter does in real play**
  - do: Play 15 minutes in both games, then `campaign filtered`, `campaign facts recent`, counters facts_filtered, facts_fought, facts_too_many
  - expect: No fact with a per-player meaning in the shared list; facts_fought near 0. Wrong ones go into st2.ini [campaign] skip=<guid>,<guid>.
- **Area change with something pending**
  - do: Guest asks for an order right before a fast travel or a change of the country
  - expect: The order runs in both afterwards, or was refused and runs in none.

## Known gaps

- Not shared: messages of a mission's steps between start and success, sections that scripts switch on after the start, full-screen movies, in-game cutscenes
  (state bit 20), corpus and tips, Vec3 and WorldPosition facts. Floats only with campaign.floats=1.
- Orders with ids of one machine (lost cargo, aid requests, online) stay each player's own.
- One shared scene at a time; a second one stays with the player who sees it.
- What to say in a scene each player chooses for himself. The game of who is done first goes on, and he waits for nobody.
- Two players who deliver to the same facility while one of them is still on his results screen: the higher total counts, a part of the other's points
  can be lost.
- Fact changes between a load and the first look (10 s on a guest, 3 s on the host) are measured against what the save says and are told late, not lost. Where the
  table already has the fact, a guest takes the table's value.
- Two players who raise the same number by the same amount before the host has answered: it counts once.
- If the host's own game reloads after his death, the world goes back for everybody.
- FactShardLocks has no signature: after a game update fact sync stays off until it is bound again.
- The run states 90 and 100 were never seen in a run.
