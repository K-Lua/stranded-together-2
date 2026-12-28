# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One game and the test body beside Sam: splashes in the river, a hard landing, and every effect that comes over Sam comes over the body as well."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *
from senses_alone import body, counters, in_view, senses, show, way

NEEDS = dict(games=1, spot="yard", minutes=5)
RIVER = (1048, 672, 107.6)                       # as deep as to the chest


def effects(t, g, when):
    t.say("effects on Sam, %s: %s" % (when, senses(t, g, "effects")["effects"]))
    c = counters(t, g)
    t.say("   of the feature: %s" % {k: v for k, v in c.items() if "effect" in k})


def test(t):
    g = t.games[0]
    in_view(t, g)
    t.need(show(t, g, "sam"), "the test body is not there")
    x, y, z = t.play.pos(g)
    for height in (3, 7, 12):
        before = counters(t, g).get("landings", 0)
        t.play.put(g, x, y, z + height, exact=True)
        time.sleep(1.2)
        t.shot("fall_%d" % height)
        time.sleep(3)
        t.say("a fall of %d m: %d landings, steps %s" % (height, counters(t, g).get("landings", 0) - before, (body(t, g) or {}).get("steps", [])[-4:]))
        effects(t, g, "after a fall of %d m" % height)
        heal(t, g)
        t.until(lambda: t.play.in_world(g), 30)

    t.need(t.play.teleport(g, *RIVER), "the river is not to be reached")
    t.need(t.until(lambda: body(t, g), 30), "the test body is not there")
    in_view(t, g)
    t.shot("river")
    for i, stick in enumerate((dict(ly=1.0), dict(ly=-1.0), dict(lx=1.0), dict(lx=-1.0))):
        way(t, g, "river_%d" % i, 4, **stick)
        t.say("   Sam at %s" % (t.play.pos(g),))
    effects(t, g, "in the river")
    t.say("own dirt after the river: %s" % senses(t, g)["own_dirt"])
    t.say("counters: %s" % counters(t, g))
    t.ask(g, "players echo off")
