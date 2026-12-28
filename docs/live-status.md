# How a friend is, what he is doing, likes: what is still open

Seen in the real game with one game and players without one (`tests/live/names.py`, `status.py`, `likes.py`): names, all words at them, the thin line, the map, likes in both directions; the bits of a real
delivery terminal (0, 83) and of the ring terminal (5).

## Not proven live

- **Two real games:** `tests/live/friends.py` (health, ring terminal and likes between two players) is written and has never run.
- **Hot spring:** that the body is hidden (`Mine` in `players.cpp`, state bit 27) is read in code only. The end of `status.py` raises the bit and reads what the others hear of the body; that end has never run.
  The double of `players echo` cannot show it: it is drawn whatever the frame's flag says.
- **"Resting", "Asleep", "Unconscious":** the action flags they go by (118, 119 and 120, 238 and 239) come from the game's enum. Sam was not brought to sit: holding B does not do it, with a weapon or without.
  Holding RB makes him crouch; whether a longer press sits him down was not tried.
- **"Menu" and "Photo Mode":** bits 2, 4, 45 and 77 come from the enum. No button tried opened the pause menu or photo mode (start opens the ring terminal).
- **Calls:** a call Sam shouts is one of the lines feature `players_voice` tells the others; read in code, not seen in a run.

## Known limits

- After the first likes for a friend Dollman gives the player 10 likes that count, as the game does it by itself. Going on at once gives nothing more; when he does it again is not known (`re/likes.md`).
- Nobody can help an unconscious friend. The game has no such action between players; it would have to be a request to his own game, which heals him (AddHealth, 0x140E6BCC0).
