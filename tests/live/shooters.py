# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Three players shoot at the same time: each of the others is heard and seen, with flash and shells. Then what lasts: the charge of the maser
pistol, the jet of the water gun and the tip of the high-voltage rod, at both others as long as he does it, at one after the other has left in the middle, and at nobody once he is done. The two others have no game of their own, they do what the real player does."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=1, phantoms=2, spot="yard", minutes=8)
GUN = (44, "3b9271bc")                    # number of the weapon, name code of its cargo
LASTING = (("maser", 59, "1fa9e883"), ("water", 204, "73719c89"), ("rod", 128, "0d831036"))
SLOTS = (1, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 25, 26)           # where carried weapons are


def in_hand(t, g): return any(p.get("joint") in (27, 28) for p in t.ask(g, "gear list")["pieces"])


def draw(t, g, weapon, code):
    """Takes everything else off him, gives him this one and picks it in the wheel, wherever it is in there."""
    me = number(t, g)
    pad = lambda **k: t.play.pad(g, **k)
    away = lambda: t.until(lambda: not in_hand(t, g) or pad(buttons="right", ms=120), 8, 1.4)
    away()
    for p in t.ask(g, "cargo held %d" % me)["pieces"]:
        if p["slot"] in SLOTS: t.ask(g, "cargo delete " + p["id"])
    time.sleep(1)
    for slot in (6, 4, 10):
        t.ask(g, "cargo make %s %d" % (code, slot))
        time.sleep(1)
        if any(p["name"].zfill(8) == code for p in t.ask(g, "cargo held %d" % me)["pieces"]): break
    for x, y in ((0, 1), (0.87, 0.5), (-0.87, 0.5), (1, 0), (-1, 0), (0.7, -0.7), (-0.7, -0.7), (0, -1)):
        pad(buttons="right", ms=700); pad(buttons="right", rx=x, ry=y, ms=400); pad(buttons="right", ms=400)
        pad(buttons="right+a", ms=150); pad(buttons="right", ms=300); pad(ms=100)
        time.sleep(1.6)
        if in_hand(t, g) and weapon in [w["weapon"] for w in t.ask(g, "shots effects")["weapons"]]: return True
        away()
    return False


def test(t):
    g, ph = t.games[0], t.phantoms
    count = lambda: t.ask(g, "status")["features"]["shots"]["counters"]
    since = lambda old: {k: v - old.get(k, 0) for k, v in count().items() if v != old.get(k, 0)}
    glowing = lambda: t.ask(g, "shots state")["glowing"]
    t.need(ph and t.until(lambda: len(ph.all()) == 2 and not ph.wrong(), 40), "the players without a game are not there")
    t.ask(g, "weather time 12")
    t.ask(g, "shots glow 1")                        # off by default
    t.play.put(g, -479.7, 171.5, 276.0, 1.57)       # the two stand before him, so that their hands are in the picture
    for n in (1, 2): ph.ask("fire %d 1" % n)
    t.need(draw(t, g, *GUN), "the machine gun is not in his hand")
    before = count()
    t.play.pad(g, lt=1, ms=9000, wait=False)
    time.sleep(1.5)
    t.play.pad(g, lt=1, rt=1, ms=3000, wait=False)
    time.sleep(0.8)
    t.shot("three_shoot")
    time.sleep(4)
    t.play.pad(g, ms=100)
    n = since(before)
    t.say("gun", n)
    t.expect(n.get("fired", 0) >= 5, "he did not shoot")
    for what in ("heard", "played", "flashes", "shells"):
        t.expect(n.get(what, 0) >= 2 * n.get("fired", 0) * 0.9, "%s: %d for two others who shot %d times each" % (what, n.get(what, 0), n.get("fired", 0)))
    before = count()
    for name, weapon, code in LASTING:
        if not draw(t, g, weapon, code):
            t.expect(False, "the %s is not in his hand" % name)
            continue
        t.play.pad(g, lt=1, ms=9000, wait=False)
        time.sleep(1.5)
        t.play.pad(g, lt=1, rt=float(name != "rod"), ms=15000, wait=False)
        t.expect(t.until(lambda: glowing() == 2, 6, 0.2), "%s: not seen at both others: %s" % (name, t.ask(g, "shots state")))
        time.sleep(1)
        t.shot(name)
        if name == "rod":
            ph.ask("leave 1")
            t.expect(t.until(lambda: glowing() == 1, 8, 0.2), "who left in the middle still glows: %s" % t.ask(g, "shots state"))
            t.shot("one_glows")
        t.play.pad(g, ms=200)
        t.expect(t.until(lambda: glowing() == 0, 8, 0.2), "%s: goes on after he is done: %s" % (name, t.ask(g, "shots state")))
        t.shot(name + "_over")
    n = since(before)
    t.say("what lasts", n)
    t.expect(not n.get("effects_refused"), "%d effects could not be begun" % n.get("effects_refused", 0))
    t.expect(not n.get("shells_told"), "shells are told of weapons that have none")
