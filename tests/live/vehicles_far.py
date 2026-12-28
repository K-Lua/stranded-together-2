# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Vehicles that players made stay where they are when everybody goes far away, also when the world is saved and loaded meanwhile: nobody's game takes them."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=1, spot="yard", minutes=9)     # it is the host's game that might take them
FAR = (YARD[0] - 40, YARD[1] - 640, YARD[2] + 25)


def counters(t, g):
    return {k: v for k, v in t.ask(g, "status")["features"]["vehicles"]["counters"].items() if k in ("gone", "removed_told", "removed_here", "lost_far", "strays_removed", "spawned_here", "second_removed", "twice")}


def test(t):
    host = t.games[0]
    t.together(lambda g: t.play.teleport(g, YARD[0] + 16 * t.games.index(g), YARD[1] - 6 + 30 * (t.games.index(g) % 2), YARD[2]))
    time.sleep(4)
    mine = {}
    for g in t.games:
        for kind, m in (("bike", 6), ("truck", 14)):
            key = spawn(t, g, kind, m)
            if t.expect(key, "%s of %s is not in the host's table" % (kind, g)):
                mine[key] = (g, kind)
    t.expect(everywhere(t, lambda g: all(rows(t, g).get(k, {}).get("here") for k in mine), 25), "a vehicle is missing somewhere")
    time.sleep(4)
    at = {k: (rows(t, host)[k]["x"], rows(t, host)[k]["y"], rows(t, host)[k]["z"]) for k in mine}
    c = {g: counters(t, g) for g in t.games}
    t.say("before %s" % c)

    def there(when):
        for g in t.games:
            r = rows(t, g)
            for k, (who, kind) in mine.items():
                x = r.get(k)
                t.expect(x and not x["gone"], "%s: the %s of %s is gone in the table of %s" % (when, kind, who, g))
        t.say("%s: here %s, %s" % (when, {g: [rows(t, g).get(k, {}).get("here") for k in mine] for g in t.games}, {g: counters(t, g) for g in t.games}))
    t.together(lambda g: t.play.teleport(g, FAR[0] + 5 * t.games.index(g), FAR[1], FAR[2]))
    t.say("far away: %s" % {g: [round(x) for x in t.play.pos(g)] for g in t.games})
    t.expect(all(math.dist(t.play.pos(g)[:2], YARD[:2]) > 400 for g in t.games), "nobody got far away")
    for n in range(4):
        time.sleep(30)
        there("%d s far away" % (30 * n + 30))
    save_and_load(t)
    time.sleep(5)
    there("after the load, far away")
    t.together(lambda g: t.play.teleport(g, YARD[0] + 4 * t.games.index(g), YARD[1], YARD[2]))
    t.expect(everywhere(t, lambda g: all(rows(t, g).get(k, {}).get("here") for k in mine), 40), "a vehicle is missing when they are back")
    time.sleep(3)
    there("back")
    for k, (who, kind) in mine.items():
        for g in t.games:
            v = t.play.vehicle(g, k, 200)
            m = math.dist(at[k], (v["x"], v["y"], v["z"])) if v else -1
            t.expect(0 <= m < 1.5, "the %s of %s is %.1f m off its place in %s" % (kind, who, m, g))
    settled(t, "all of it")
