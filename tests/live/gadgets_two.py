# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Two real games: lamp, scan, waiting grenades and a thrown Dollman of the host are there in the guest's game, and the guest's in the host's."""
import math, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="yard", minutes=5)
LAMP = "5e76b158-beeb-f643-8f81-cfc2844d6676"
WEAPONS = (93, 94, 95, 62, 63, 65, 86)


def shines(lights):
    return any(x["light"] == LAMP and x.get("on") for x in lights)


def scans(t, g, what):
    return t.ask(g, "status")["features"]["scan"]["counters"].get(what, 0)


def lying(t, g):
    return t.ask(g, "throws state")["lying"]


def throw(t, g, ammo, speed):
    return any(t.ask(g, "throws own %d %d %d" % (w, ammo, speed))["ok"] for w in WEAPONS)


def one_way(t, a, b):
    """What a does, as b has it."""
    me = number(t, a)
    seen = lambda: next((x["lights"] for x in t.ask(b, "gear lights")["bodies"] if x["player"] == me), [])

    switch_lamp(t, a)
    t.expect(t.until(lambda: shines(t.ask(a, "gear lights")["own"]), 4, 0.2), "%s cannot switch his lamp on" % a)
    t.expect(t.until(lambda: shines(seen()), 6, 0.2), "%s does not see the lamp of %s" % (b, a))
    time.sleep(1)
    t.shot("lamp_of_%s" % a)
    switch_lamp(t, a)
    t.expect(t.until(lambda: not shines(seen()), 6, 0.2), "%s still sees the lamp of %s" % (b, a))

    glows = lambda g, who, all: sorted((x["part"], x["v"]) for x in t.ask(g, "gear glow")["parts"] if x["player"] == who and x["field"] > 0 and (all or any(x["v"])))
    lines = lambda: glows(a, -1, False)
    t.expect(t.until(lambda: lines() and all(x in glows(b, me, True) for x in lines()), 8, 0.5), "%s does not see what glows on %s" % (b, a))

    t.expect(free_hands(t, a), "the hands of %s are not free" % a)
    before = scans(t, b, "heard")
    t.play.pad(a, buttons="lb", ms=120)
    t.expect(t.until(lambda: scans(t, b, "heard") == before + 1, 5, 0.2), "%s does not hear the scan of %s" % (b, a))

    was = lying(t, b)
    t.expect(throw(t, a, 229, 6), "%s has no waiting grenade" % a)
    t.expect(t.until(lambda: lying(t, b) == was + 1, 12), "%s: the grenade of %s does not lie there: %d" % (b, a, lying(t, b)))
    t.shot("grenade_of_%s" % a)
    t.ask(a, "throws bang")
    t.expect(t.until(lambda: lying(t, b) == was, 10), "%s: the grenade of %s still lies there" % (b, a))

    t.expect(throw(t, a, 377, 14), "%s has no Dollman" % a)
    flew = []
    t.until(lambda: flew.extend(x["at"] for x in t.ask(b, "props state")["theirs"] if x["from"] == me and x["seen"]) or len(flew) > 12, 4, 0.05)
    t.expect(flew and math.dist(flew[0], flew[-1]) > 1, "%s does not see the Dollman of %s fly: %s" % (b, a, flew[-1:]))
    t.shot("dollman_of_%s" % a)


def test(t):
    host, guest = t.games[:2]
    line_up(t)
    for g in (host, guest):
        t.ask(g, "weather time 1")
    p, q = t.play.pos(host), t.play.pos(guest)
    t.play.put(host, p[0], p[1], p[2] + 0.3, math.atan2(q[1] - p[1], q[0] - p[0]))
    t.play.put(guest, q[0], q[1], q[2] + 0.3, math.atan2(p[1] - q[1], p[0] - q[0]))
    time.sleep(8)
    one_way(t, host, guest)
    one_way(t, guest, host)
    t.ask(host, "weather time 12")
