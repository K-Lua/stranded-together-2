# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What the weapons of ghost mechs show, shots and all that lasts (fire, beams, sparks), is to be seen in the game that does not lead them, too."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npcs
from common import *

NEEDS = dict(games=2, spot="yard", minutes=6)
CAMP, ASLEEP = (1546, 1102, 148), "c8abd344a2d449d28d3cd5d47cc4c96b"        # see enemies_mechs.py
KINDS = ("deng", "mech_soldier")


def test(t):
    host, last = t.games[0], t.games[-1]
    count = lambda g: t.ask(g, "status")["features"]["shots"]["counters"]
    since = lambda g: {k: v - before[g].get(k, 0) for k, v in count(g).items() if v != before[g].get(k, 0)}
    for g in t.games:
        npcs.shield(t, g)
        t.expect(t.ask(g, "shots glow 1")["ok"], "%s cannot show what lasts" % g)
    try:
        t.together(lambda g: t.play.teleport(g, 1330, 1130 + 4 * t.games.index(g), 150))
        t.ask(host, "campaign fact global %s bool 0" % ASLEEP)
        t.need(everywhere(t, lambda g: len(standing(enemies(t, g, 300), KINDS)) >= 4, 30), "the mechs do not get up")
        before = {g: count(g) for g in t.games}
        t.play.teleport(last, CAMP[0] - 18, CAMP[1], CAMP[2] + 1)            # alone first: his game leads them
        t.play.put(host, CAMP[0] - 24, CAMP[1] + 8, CAMP[2] + 1)
        pictures, glow, end = 0, None, time.time() + 90
        while time.time() < end:
            now = {g: t.ask(g, "shots state") for g in t.games}
            new = [g for g in t.games if now[g]["glow"] and now[g]["glow"].get("enemy", "0") not in ("0", "") and now[g]["glowing"]]
            if new and now[new[0]]["glow"] != glow and pictures < 8:
                glow = now[new[0]]["glow"]
                pictures += 1
                t.say("at %s: %s" % (new[0], glow))
                t.shot("glow%d" % pictures)
            time.sleep(0.15)
        for g in t.games:
            t.say(g, "leads", sum(e["owner"] == number(t, g) for e in standing(enemies(t, g, 300), KINDS).values()), "shots", since(g))
            t.expect(not since(g).get("effects_refused"), "%s: %d effects could not be begun" % (g, since(g).get("effects_refused", 0)))
        t.shot("end")
    finally:
        for g in t.games:
            npcs.shield(t, g, False)
