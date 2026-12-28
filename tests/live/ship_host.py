# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The fact alone says that the ship was sailed, as it does in the game of everybody who did not sail it: the ship comes after, whether the player is far from
it (no entity) or beside it, and a save has it there."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=7)


def test(t):
    g = t.games[0]
    ship = lambda: t.ask(g, "ship state")
    s = ship()
    t.say(s)
    t.need(s["ship"] and s["lies"] >= 0, "the ship is nowhere")
    t.expect(s["lies"] == s["fact"], "it does not lie where the fact says from the start")
    here = t.play.state(g)["area"]
    p = s["places"]
    others = sorted((i for i in range(len(p)) if i != s["lies"]), key=lambda i: (p[i]["area"] != here, not p[i]["may"]))
    t.need(others, "there is only one place")
    home, to = s["lies"], others[0]

    def look(name):
        t.play.teleport(g, p[to]["x"] + 150, p[to]["y"] + 150, p[to]["z"] + 30)
        time.sleep(8)
        at = t.play.pos(g)
        t.play.put(g, at[0], at[1], at[2] + 0.5, math.atan2(p[to]["y"] - at[1], p[to]["x"] - at[0]))
        t.shot(name)
    if p[to]["area"] == here:
        look("before")

    def sailed(i, entity):
        had = ship()["entity"]
        t.expect(had == entity, "to %d: an entity %s, %s wanted" % (i, had, entity))
        r = t.ask(g, "campaign fact global %s enum %s" % (s["fact_id"], p[i]["value"]))
        t.expect(r["ok"], "the fact cannot be set: %s" % r)
        t.expect(t.until(lambda: ship()["fact"] == i, 5), "the fact did not take: %s" % ship()["fact"])
        t0 = time.time()
        t.expect(t.until(lambda: ship()["lies"] == i, 45), "the ship did not come after: it lies at %s, %d wanted" % (ship()["lies"], i))
        t.say("to %d after %.0f s" % (i, time.time() - t0), {k: v for k, v in ship().items() if k != "places"}, t.ask(g, "status")["features"]["ship"]["counters"])
    sailed(to, False)
    if p[to]["area"] == here:
        look("after")
        t.expect(t.until(lambda: ship()["entity"], 30), "the ship does not appear at its new place")
        t.shot("appeared")
        sailed(home, True)
        t.shot("gone")
        sailed(to, False)
    save_and_load(t)
    t.expect(ship()["lies"] == ship()["fact"] == to, "after the load: %s" % {k: v for k, v in ship().items() if k != "places"})
