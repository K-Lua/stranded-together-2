# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Grenades that lie and wait for their thrower: laid beside them by his double, who only tells that they lie there, also after a way through the dark. Gone with the signal."""
import math, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=4)
WEAPONS = (93, 94, 95, 62, 63, 65, 86)
KINDS = (229, 230, 231)                     # ammo: those that wait for a signal
OTHERS = {226: "pulls", 227: "pulls more", 374: "firework"}


def state(t, g):
    s = t.ask(g, "throws state")
    return {k: s[k] for k in ("placed", "placed_known", "lying", "sent", "copies")}


def throw(t, g, ammo, speed=6):
    for w in WEAPONS:
        r = t.ask(g, "throws own %d %d %d" % (w, ammo, speed))
        if r["ok"]:
            return w
    t.say("%s: nothing throws ammo %d: %s" % (g, ammo, r))


def test(t):
    g = t.games[0]
    p = t.play.pos(g)
    thrown = 0
    for ammo in KINDS:
        thrown += throw(t, g, ammo) is not None
        time.sleep(0.7)
    t.need(thrown, "none could be thrown")
    same = lambda: state(t, g)["placed"] == thrown and state(t, g)["lying"] == thrown
    ok = t.until(same, 15)
    t.say("%d thrown" % thrown, state(t, g))
    t.expect(ok, "%d thrown: %s" % (thrown, state(t, g)))
    t.shot("lie")

    # The game takes away the own ones when their thrower goes that far. His double stays there with his: those have to be back.
    n = t.phantoms.all()[0]["n"]
    t.phantoms.ask("stay %d 1" % n)
    t.play.teleport(g, p[0] + 700, p[1] + 700, p[2])
    time.sleep(3)
    t.say("far away", state(t, g))
    t.play.teleport(g, *p)
    t.expect(t.until(lambda: state(t, g)["lying"] == thrown, 20), "back again: %s, his %d" % (state(t, g), thrown))
    time.sleep(2)
    t.shot("back")
    t.phantoms.ask("stay %d 0" % n)
    t.expect(t.until(lambda: state(t, g)["lying"] == 0, 10), "he has none any more: %s" % state(t, g))

    thrown = 0
    for ammo in KINDS:
        thrown += throw(t, g, ammo) is not None
        time.sleep(0.7)
    t.expect(t.until(same, 15), "%d thrown again: %s" % (thrown, state(t, g)))
    t.ask(g, "throws bang")
    time.sleep(0.3)
    t.shot("bang")
    t.expect(t.until(lambda: not any(state(t, g)[k] for k in ("placed", "placed_known", "lying")), 10), "after the signal: %s" % state(t, g))

    # What had been left out so far: thrown by the test body.
    t.ask(g, "players echo sam")
    time.sleep(3)
    for ammo, name in OTHERS.items():
        r = next((r for r in (t.ask(g, "throws make %d %d 10" % (w, ammo)) for w in WEAPONS) if r["ok"]), None)
        t.say(name, r)
        for k in range(3):
            time.sleep(0.8)
            t.shot("%s_%d" % (name.replace(" ", "_"), k))
        time.sleep(2)
        t.say("played", t.ask(g, "throws state")["played"])
    t.ask(g, "players echo off")
    t.say({k: v for k, v in t.ask(g, "status")["features"]["throws"]["counters"].items() if v})
