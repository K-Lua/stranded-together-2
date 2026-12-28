# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Cargo goes from hand to hand, and when all grab one piece at once, exactly one has it."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="yard", minutes=3)


def test(t):
    line_up(t)
    made = {}
    for i, g in enumerate(t.games):
        key = make(t, g, i)
        if t.expect(key and held_by(t, key, g), "%s has no new piece in his hands everywhere" % g):
            made[g] = key
    t.need(made, "no cargo was made")
    for g, key in made.items():
        t.expect(t.ask(g, "cargo drop " + key)["ok"] and on_ground(t, key), "%s, put down by %s, does not lie there everywhere" % (key, g))
    for g, key in made.items():
        o = t.games[(t.games.index(g) + 1) % len(t.games)]
        q = piece(t, o, key)["pos"]
        t.play.teleport(o, q[0], q[1], q[2])
        t.expect(take(t, o, key), "%s, picked up by %s, is not his everywhere" % (key, o))
        t.expect(t.ask(o, "cargo drop " + key)["ok"] and on_ground(t, key), "%s, put down again by %s, does not lie there everywhere" % (key, o))
    key = next(iter(made.values()))
    q = piece(t, t.games[0], key)["pos"]
    t.together(lambda g: t.play.teleport(g, q[0] + t.games.index(g), q[1], q[2]))
    t.together(lambda g: t.ask(g, "cargo take " + key))
    one = t.until(lambda: len({(piece(t, g, key)["where"], piece(t, g, key).get("holder")) for g in t.games}) == 1 and
                  piece(t, t.games[0], key)["where"] == "player" and sum(piece(t, g, key)["here"] == "player" for g in t.games) == 1, 12)
    t.expect(one, "all grabbed %s at once: %s" % (key, {g: piece(t, g, key) for g in t.games}))
    t.shot("cargo")
    delete(t, made.values())
    settled(t, "the cargo")
