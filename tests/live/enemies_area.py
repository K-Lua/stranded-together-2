# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A BT area with its boss: who comes in the middle of it has the same fight, who is caught and comes back too, and the boss is dead for all."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npcs
from common import *

NEEDS = dict(games=2, spot="yard", minutes=7)
EDGE = (-690, 960, 143)


def area(t, g):
    return t.ask(g, "enemies territories")


def active(t, g):
    return any(x["active"] for x in area(t, g).get("territories", []))


def boss(t, g):
    return next((b for b in area(t, g).get("bosses", [])), None)


def look(t, what):
    t.say(what, {g: (active(t, g), boss(t, g), next(((e["owner"], e["life"], e["defeat"]) for e in enemies(t, g, 400).values() if e["type"] == "catcher"), None)) for g in t.games})


def test(t):
    host, last = t.games[0], t.games[-1]
    npcs.shield(t, host)
    try:
        t.play.teleport(host, *EDGE)
        t.need(t.ask(host, "enemies boss near").get("ok"), "the area does not start")
        t.need(t.until(lambda: boss(t, host), 30), "no boss with the host")
        look(t, "the host alone")
        if last != host:
            time.sleep(5)
            t0 = time.time()
            t.play.teleport(last, EDGE[0], EDGE[1] - 4, EDGE[2])      # in the middle of the fight
            t.expect(t.until(lambda: active(t, last) and boss(t, last), 40), "%s came later and has no such fight" % last)
            t.say("%s has it %.1f s after he set out" % (last, time.time() - t0))
            time.sleep(6)
            look(t, "both")
            t.shot("both")
            a, b = boss(t, host), boss(t, last)
            if t.expect(a and b and a["id"] == b["id"], "not the same boss"):
                d = math.dist([float(a[k]) for k in "xyz"], [float(b[k]) for k in "xyz"])
                t.say("the boss: %.1f m apart" % d)
                t.expect(d < 5, "the boss stands elsewhere")
            # He is left to it, without a shield, until it has him.
            died = t.until(lambda: t.play.state(last)["phase"] == "dead", 90)
            t.say("%s %s" % (last, "was caught" if died else "was not caught in 90 s"))
            look(t, "then")
            if died:
                t.expect(t.play.repatriate(last), "%s does not come back" % last)
                t.expect(t.until(lambda: active(t, last) and boss(t, last), 40), "%s is back and has no such fight" % last)
                look(t, "back")
                t.shot("back")
        e = next((e for e in enemies(t, last, 500).values() if e["type"] == "catcher"), None)
        if t.expect(e, "no boss near %s to kill" % last):
            t.ask(last, "enemies kill %s" % e["id"])
            t.expect(down_everywhere(t, e["id"], 500, 10) is not None, "the boss is not dead everywhere")
            t.expect(everywhere(t, lambda g: not active(t, g), 60), "the area goes on in some game")
        look(t, "at the end")
        settled(t, "the area", 60)
    finally:
        npcs.shield(t, host, False)
