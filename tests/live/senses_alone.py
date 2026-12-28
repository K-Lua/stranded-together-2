# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One game and the test body beside Sam (himself of a second ago): it steps, sounds and leaves prints as he does, and it is dirty when he is."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=1, spot="yard", minutes=6)
ECHO = 254
WATER, SAND, SOOT, MUD, BLOOD, TAR, SNOW = 0, 1, 2, 3, 5, 6, 7
CHARACTERS = ("sam", "tomorrow", "fragile", "deadman", "ghost_mech")


def senses(t, g, line="state"):
    return t.ask(g, "senses " + line)


def body(t, g, who=ECHO):
    return next((o for o in senses(t, g)["others"] if o["player"] == who), None)


def counters(t, g):
    return t.ask(g, "status")["features"]["senses"]["counters"]


def sounds(t, g):
    """What was posted near the test body and near the own Sam that is no speech."""
    n = {x["who"]: x["others"] for x in t.ask(g, "voice posts 1").get("near", [])}
    return n.get(ECHO, 0), n.get(-2, 0)


BESIDE, NEAR = "-1.6", "-0.75 1.8"              # metres to Sam's right and ahead of him: in the open half of the picture, and right before the camera
BODY = "-1.25 0.8"                               # near, from the knees up
SAND = (1948, 2125, 377)                         # level


def show(t, g, who, where=BESIDE):
    """The test body as that character, there and drawn."""
    t.ask(g, "players echo off")
    t.until(lambda: not body(t, g), 5)
    t.ask(g, "players echo %s %s" % (who, where))
    ok = t.until(lambda: body(t, g), 30)
    time.sleep(2.5)
    return ok


def in_view(t, g):
    """By day, and Sam walks towards the camera: who is beside or before him is seen from the front, and the tracks lie behind them."""
    t.ask(g, "weather time 12")
    t.play.pad(g, ry=-0.4, ms=350)
    t.play.pad(g, ly=-1.0, ms=1200)
    time.sleep(1.6)


def way(t, g, name, seconds, **stick):
    before = counters(t, g)
    t.ask(g, "voice trace on")
    t.play.pad(g, ms=int(seconds * 1000), wait=False, **stick)
    time.sleep(seconds * 0.7)
    t.shot(name)
    time.sleep(seconds * 0.3 + 1.6)
    after = counters(t, g)
    made = {k: after.get(k, 0) - before.get(k, 0) for k in after if after.get(k, 0) != before.get(k, 0)}
    t.say("%s: %s, sounds near it %d, near Sam %d" % ((name, made) + sounds(t, g)))
    t.say("   last steps [ms, up, left, gait, ground, z]: %s" % (body(t, g) or {}).get("steps"))
    return made


def test(t):
    g = t.games[0]
    f = t.ask(g, "status")["features"]["senses"]
    t.need(f["state"] in ("ok", "waiting"), "the feature: %s" % f)
    t.need(show(t, g, "sam"), "the test body is not there")
    t.ask(g, "weather time 12")

    made = way(t, g, "walk", 5, ly=1.0)
    t.expect(6 <= made.get("steps", 0) <= 25, "walking: %d steps in 5 s" % made.get("steps", 0))
    made = way(t, g, "slow", 4, ly=0.4)
    t.expect(made.get("steps", 0) >= 3, "slowly: %d steps" % made.get("steps", 0))
    made = way(t, g, "back", 4, ly=-1.0)
    t.expect(made.get("steps", 0) >= 5, "back: %d steps" % made.get("steps", 0))
    t.play.pad(g, ly=1.0, ms=900, wait=False)
    time.sleep(0.6)
    way(t, g, "jump", 1.5, ly=1.0, buttons="x")
    before = counters(t, g).get("steps", 0)
    time.sleep(3)
    t.expect(counters(t, g).get("steps", 0) - before <= 2, "it steps while he stands")

    t.play.teleport(g, *YARD)
    in_view(t, g)
    t.ask(g, "gear only none")
    for who in CHARACTERS:
        if not t.expect(show(t, g, who, BODY), "%s is not there" % who):
            continue
        t.shot("clean_" + who)
        for name, kind in (("water", WATER), ("mud", MUD), ("blood", BLOOD), ("tar", TAR), ("snow", SNOW)):
            senses(t, g, "dirt off")
            senses(t, g, "dirt %d 255" % kind)
            ok = t.until(lambda: (body(t, g) or {"dirt": [0] * 11})["dirt"][kind] == 255, 8)
            t.expect(ok, "%s: no %s: %s" % (who, name, body(t, g)))
            time.sleep(0.5)
            t.shot("%s_%s" % (name, who))
        senses(t, g, "dirt off")
        t.expect(t.until(lambda: max(body(t, g)["dirt"]) < 100, 8), "%s is not washed: %s" % (who, body(t, g)))
        time.sleep(0.5)
        t.shot("washed_" + who)

    t.ask(g, "gear only all")

    # Two lines of prints on the sand, and only one without the feature.
    t.need(t.play.teleport(g, *SAND), "the sand is not to be reached")
    for name in ("off", "on"):
        senses(t, g, name)
        t.need(show(t, g, "sam"), "the test body is not there")
        in_view(t, g)
        t.play.pad(g, lx=1.0, ms=3500)              # to where nobody has walked yet
        t.play.pad(g, ly=-1.0, ms=3000)
        time.sleep(1.5)
        t.shot("sand_" + name)
    senses(t, g, "on")
    t.say("counters: %s" % counters(t, g))
    t.ask(g, "players echo off")
