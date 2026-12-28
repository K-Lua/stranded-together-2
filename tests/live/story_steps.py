# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Steps of an order: begun and ended for all, put off by a menu and late, and begun a second time by a player who only followed the first time."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="yard", minutes=6)
ORDER = "0000010100000014"


def steps(t, g):
    return {s["section"]: s for s in t.ask(g, "campaign steps " + ORDER)["sections"]}


def on(t, g, s):
    return steps(t, g)[s]["under_way"]


def count(t, g, name):
    return t.ask(g, "status")["features"]["campaign"]["counters"].get(name, 0)


def test(t):
    host, guest = t.games[0], t.games[-1]
    line_up(t)
    t.need(t.ask(guest, "campaign start " + ORDER)["ok"], "the guest cannot start the order")
    t.need(everywhere(t, lambda g: any(s["under_way"] for s in steps(t, g).values()), 30), "the order has no step under way: %s" % {g: steps(t, g) for g in t.games})
    time.sleep(8)
    for s in steps(t, host).values():
        t.say("%(order)d %(section)s in %(within)s first %(first)s on %(under_way)s" % s)
    free = [k for k, s in sorted(steps(t, host).items(), key=lambda x: x[1]["order"]) if not s["under_way"] and not s["within"] and not s["first"]]
    t.need(free, "no step to play with")
    step = free[0]
    t.say("the step " + step)
    t.expect(t.ask(host, "campaign step %s 1" % step)["ok"] and everywhere(t, lambda g: on(t, g, step), 15), "a step begun by the host is not under way everywhere")
    t.shot("step")
    time.sleep(3)
    t.ask(host, "campaign step %s 0" % step)
    t.expect(everywhere(t, lambda g: not on(t, g, step), 15), "a step ended by the host is not over everywhere")
    time.sleep(12)
    late = {g: count(t, g, "steps_late") for g in t.games}
    t.ask(guest, "campaign step %s 1" % step)              # its script, for the first time: the host's was there before
    begun = t.until(lambda: all(on(t, g, step) for g in t.games), 60)
    t.say("late: %s, now %s; order: %s" % (late, {g: count(t, g, "steps_late") for g in t.games}, {g: [s["order"] for s in steps(t, g).values() if s["under_way"]] for g in t.games}))
    t.expect(begun, "a second begin by the player who only followed the first is lost")
    t.settled(30)
