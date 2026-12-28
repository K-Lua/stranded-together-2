# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""At night the lamp of a player's Odradek is seen by the others, and what glows on his suit and gear: switched on and off in the wheel, and seen on his double, who tells it over the line."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=4)
LAMP = "5e76b158-beeb-f643-8f81-cfc2844d6676"


def lit(lights):
    return sorted((x["field"], x["light"]) for x in lights if x.get("on"))


def both(t, g, who):
    """What is lit on the own Sam, and on the body of that player."""
    r = t.ask(g, "gear lights")
    return lit(r["own"]), lit(next((b for b in r["bodies"] if b["player"] == who), {"lights": []})["lights"])


def glow(t, g, who):
    """What glows: {(field, part): values}; of the exoskeleton that hangs on another character too (field -1)."""
    return {(x["field"], x["part"]): x["v"] for x in t.ask(g, "gear glow")["parts"] if x["player"] == who}


def unlike(t, g, who, body=0):
    """What glows on the own Sam and does not on that body: (field, part, own, there)."""
    own, there = glow(t, g, -1), glow(t, g, who)
    seen = {(p[0] if p[0] else body, p[1]): (p, v) for p, v in own.items() if any(v[:2])}
    return [(p, v, there.get(k)) for k, (p, v) in seen.items() if there.get(k) != v and (k[0] > 0 or k in there or body == 0)]


def test(t):
    g = t.games[0]
    ghost = t.phantoms.all()[0]
    n, who = ghost["n"], ghost["id"]
    t.phantoms.ask("model %d sam" % n)
    t.ask(g, "weather time 1")
    p = t.play.pos(g)
    t.play.put(g, p[0], p[1], p[2] + 0.3, 0.9 * n)       # the double stands before him and looks the same way
    time.sleep(8)
    same = lambda: t.until(lambda: len(set(map(tuple, both(t, g, who)))) == 1, 5, 0.3)
    has = lambda side: any(x[1] == LAMP for x in both(t, g, who)[side])
    t.expect(same(), "before: own and seen %s" % (both(t, g, who),))
    t.expect(t.until(lambda: not unlike(t, g, who), 6, 0.5), "glows here and not there: %s" % unlike(t, g, who)[:6])
    t.say("parts that glow", sum(any(v[:2]) for v in glow(t, g, -1).values()), "on him", sum(any(v[:2]) for v in glow(t, g, who).values()))
    t.shot("dark")

    switch_lamp(t, g, "wheel")
    t.shot("switched")
    t.need(t.until(lambda: has(0), 3, 0.2), "the lamp is not lit")
    t.say("lit", t.ask(g, "gear lights")["own"])
    t.expect(t.until(lambda: has(1), 5, 0.2) and same(), "on: own and seen %s" % (both(t, g, who),))
    time.sleep(1)
    t.shot("both_on")

    t.phantoms.ask("stay %d 1" % n)                         # he keeps his, the host puts his own out
    time.sleep(0.5)
    switch_lamp(t, g)
    t.expect(t.until(lambda: not has(0), 5, 0.2) and has(1), "his alone: own and seen %s" % (both(t, g, who),))
    time.sleep(1)
    t.shot("his_alone")
    t.phantoms.ask("stay %d 0" % n)
    t.expect(t.until(lambda: not has(1), 5, 0.2) and same(), "off: own and seen %s" % (both(t, g, who),))
    time.sleep(0.5)
    t.shot("off_again")
    t.say({k: v for k, v in t.ask(g, "status")["features"]["gear"]["counters"].items() if "light" in k})
    t.phantoms.ask("model %d tomorrow" % n)
    t.until(lambda: any(k[0] == -1 for k in glow(t, g, who)), 15, 0.5)
    time.sleep(1)
    t.say("on Tomorrow", sorted((k, v) for k, v in glow(t, g, who).items() if any(v[:2]))[:12], "different", unlike(t, g, who, -1)[:6])
    t.shot("tomorrow")
    t.ask(g, "weather time 12")
