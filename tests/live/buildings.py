# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Everybody builds, all pay for one building at once, and each takes down another one's, the same in all games."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

BUILDINGS = ["postbox", "generator", "watchtower"]

NEEDS = dict(games=2, spot="yard", minutes=3)


def test(t):
    # They stand apart and look away from the yard: who is put onto the ground where a watchtower stands comes out on its roof and falls.
    def at(g):
        return YARD[0] + 14 * t.games.index(g), YARD[1] + 14
    t.together(lambda g: t.play.teleport(g, *at(g), YARD[2]))
    t.together(lambda g: t.play.put(g, *at(g), YARD[2] + 2, math.pi / 2))
    time.sleep(1.5)
    made = {g: t.ask(g, "structures build %s 9" % BUILDINGS[i % 3]).get("id") for i, g in enumerate(t.games)}
    t.need(all(made.values()), "not everybody can build: %s" % made)
    t.expect(everywhere(t, lambda g: all(shown(t, g, i) for i in made.values()), 25), "buildings %s are not everywhere" % made)
    host = t.games[0]
    target = made[host]
    first = shown(t, host, target)
    if t.expect(first, "the host has not his own building"):
        pays = {g: 10 + number(t, g) for g in t.games}
        t.together(lambda g: t.ask(g, "structures pay %d 0 %d 0 0 0 0" % (target, pays[g])))
        want = first[1][1] + sum(pays.values())
        t.expect(everywhere(t, lambda g: shown(t, g, target) and (shown(t, g, target)[1][1] == want or shown(t, g, target)[0] > first[0])),
                 "all paid at once, %d wanted: %s" % (want, {g: shown(t, g, target) for g in t.games}))
    t.shot("buildings")
    t.together(lambda g: t.ask(g, "structures remove %d" % made[t.games[t.games.index(g) - 1]]))
    t.expect(everywhere(t, lambda g: all(shown(t, g, i) is None or shown(t, g, i)[2] for i in made.values()), 25), "buildings taken down are left")
    settled(t, "the buildings")
