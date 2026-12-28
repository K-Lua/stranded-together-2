# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What several tests in tests/live need. t is what tools/testq.py hands a test (docs/testenv.md, "The queue")."""
import time

from longtest import KINDS, RECOVERIES, TERMINAL, YARD              # places, cargo and orders of the save complete-100


def everywhere(t, f, seconds=12, games=None):
    """True as soon as f(game) is true in every game."""
    return bool(t.until(lambda: all(f(g) for g in games or t.games), seconds))


def number(t, g):
    return t.ask(g, "status")["self"]


def line_up(t, x=YARD[0], y=YARD[1], step=(4, 0)):
    """Everybody side by side on the ground, in the yard if nothing else is said."""
    t.together(lambda g: t.play.teleport(g, x + step[0] * t.games.index(g), y + step[1] * t.games.index(g), YARD[2]))


def settled(t, what, seconds=30):
    t.say("all games equal after " + what + "?")
    return t.settled(seconds)               # it records by itself what differs


# ---------------------------------------------------------------- cargo

def piece(t, g, key):
    r = t.ask(g, "cargo show " + key)
    return r["piece"] if r["ok"] else {"where": "none", "here": "none"}


def held(t, g, player):
    return {p["id"] for p in t.ask(g, "cargo held %d" % player)["pieces"]}


def make(t, g, kind=0):
    """A new piece in this player's hands: its id, or None."""
    me = number(t, g)
    before = held(t, g, me)
    t.ask(g, "cargo make %s 1" % KINDS[kind % len(KINDS)])
    new = t.until(lambda: held(t, g, me) - before, 15)
    return new.pop() if new else None


def held_by(t, key, who, games=None):
    """who: a game, or the number of a player without one."""
    me = who if isinstance(who, int) else number(t, who)

    def right(g):
        p = piece(t, g, key)
        return p["where"] == "player" and p["holder"] == me and p["here"] in (("player",) if g == who else ("parked", "absent"))
    return everywhere(t, right, games=games)


def on_ground(t, key):
    return everywhere(t, lambda g: piece(t, g, key)["where"] == "ground" == piece(t, g, key)["here"])


def take(t, g, key):
    """As a player would: when the game says no, again a moment later."""
    r = {}
    return bool(t.until(lambda: r.update(t.ask(g, "cargo take " + key)) or r["ok"], 5)) and held_by(t, key, g)


def delete(t, keys):
    for k in keys:
        p = piece(t, t.games[0], k)             # who holds it takes it away, else the host
        t.ask(next((g for g in t.games if p["where"] == "player" and p["holder"] == number(t, g)), t.games[0]), "cargo delete " + k)
    t.expect(everywhere(t, lambda g: all(piece(t, g, k)["where"] in ("gone", "none") for k in keys)), "pieces taken away are left")


def save_and_load(t):
    """The host's save, loaded again for everybody."""
    n = {g: t.play.state(g)["serial"] for g in t.games}
    made = lambda: t.ask(t.games[0], "status")["transfer"]
    before = made()["serial"]
    t.need(t.until(lambda: t.ask(t.games[0], "save")["ok"], 20) and t.until(lambda: made()["serial"] > before and made()["make"] == "idle", 60), "the host cannot save")
    t.need(t.until(lambda: t.ask(t.games[0], "save load")["ok"], 20), "the host cannot load")
    t.need(t.until(lambda: all(t.play.state(g)["serial"] > n[g] and t.play.in_world(g) for g in t.games), 150), "not everybody is back after the load")
    time.sleep(10)


# ---------------------------------------------------------------- buildings, vehicles

def shown(t, g, i):
    """A building as one game has it: (level, materials, removing), or None."""
    r = t.ask(g, "structures show %d" % i)
    return (r["level"], r["materials"], r["removing"]) if r["ok"] else None


def rows(t, g):
    return {x["key"]: x for x in t.ask(g, "vehicles table")["table"]}


def spawn(t, g, kind, metres):
    """A vehicle of the player's own, as a garage gives it: its key, or None."""
    host = t.games[0]
    old = set(rows(t, host))
    t.expect(t.ask(g, "vehicles spawn %s %d" % (kind, metres))["ok"], "%s gets no %s" % (g, kind))
    new = t.until(lambda: set(rows(t, host)) - old, 25)
    return new.pop() if new else None
