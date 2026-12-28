# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What flies and does not go off (Dollman, the blood boomerang and the like) goes the same way at the others: thrown here, and seen at his double, who tells it over the line."""
import math, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=4)
WEAPONS = (93, 94, 95, 62, 63, 65, 86)
AMMO = {377: "dollman", 265: "boomerang", 266: "boomerang_strong", 366: "electric_pile", 378: "disc"}


def from_line(p, a, b):
    """How far p is from the way between a and b."""
    d = [y - x for x, y in zip(a, b)]
    n = sum(x * x for x in d)
    k = max(0, min(1, sum((x - y) * z for x, y, z in zip(p, a, d)) / n)) if n else 0
    return math.dist(p, [x + k * z for x, z in zip(a, d)])


def test(t):
    g = t.games[0]
    n = t.phantoms.all()[0]["n"]
    p = t.play.pos(g)
    t.play.put(g, p[0], p[1], p[2] + 0.3, 0.9 * n)
    time.sleep(3)
    beside = (2.5 * math.cos(0.9 * n), 2.5 * math.sin(0.9 * n), 0)         # where his double throws, seen from here
    for ammo, name in AMMO.items():
        r = next((r for r in (t.ask(g, "throws own %d %d 14" % (w, ammo)) for w in WEAPONS) if r["ok"]), None)
        if not t.expect(r, "%s cannot be thrown" % name):
            continue
        own, theirs, shots, t0 = [], [], 0, time.time()
        while time.time() - t0 < 3.5:
            s = t.ask(g, "props state")
            now = time.time() - t0
            own += [(now, x["at"]) for x in s["own"][:1]]
            theirs += [(now, x["at"], x["seen"], x["why"]) for x in s["theirs"][:1]]
            if shots < 2 and now > 0.35 + 0.5 * shots:
                shots += 1
                t.shot("%s_%d" % (name, shots))
            time.sleep(0.03)
        t.expect(theirs and any(x[2] for x in theirs), "%s: nothing is seen at the double: %s" % (name, theirs[:1]))
        # The double's throw is told over the line and shown a little later, so it is the way that has to be the same, not the moment.
        way = [[a + b for a, b in zip(q, beside)] for _, q in own]
        off = [min((from_line(at, a, b) for a, b in zip(way, way[1:])), default=99) for _, at, seen, _ in theirs if seen]
        t.say(name, "own %d samples over %.1f m; seen %d, farthest off its way %.2f m" % (len(own), math.dist(way[0], way[-1]) if way else 0, len(off), max(off, default=-1)))
        # What bounces does so between two looks at it, so both ways cut that corner, each at its own place: by no more than one step of it.
        step = max((math.dist(a, b) for (_, a), (_, b) in zip(own, own[1:])), default=0)
        t.expect(len(off) > 10 and sorted(off)[len(off) * 9 // 10] < 0.3 and max(off) < 0.3 + step,
                 "%s: does not go the same way: %s, longest step %.2f" % (name, [round(x, 2) for x in sorted(off)[-10:]], step))
        t.until(lambda: not t.ask(g, "props state")["own"], 6)
    t.say({k: v for k, v in t.ask(g, "status")["features"]["props"]["counters"].items() if v})
