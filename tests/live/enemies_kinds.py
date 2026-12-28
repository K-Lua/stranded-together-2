# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The kinds no level of the finished save has (mechs, drones, the bosses): the same one in every game, hurt by everybody, a boss fights everybody in turn, dead for all."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, statistics

import npcs
from common import *

NEEDS = dict(games=2, spot="yard", minutes=9)
KINDS = ("mech_dog", "dron", "mech_bike", "red_samurai", "higgs", "mech_octopus", "neil")
SEEN = ("id", "dist", "owner", "full", "led", "frozen", "awake", "life", "max", "defeat", "off", "guid", "name", "z")
COUNTED = ("defeat_failed", "snapbacks", "placed", "handovers", "bosses_fetched", "defeats_applied", "frozen_again", "parts_changed", "slowest_us", "nameless")


def counters(t, g):
    return t.ask(g, "status")["features"]["enemies"]["counters"]


def one(t, kind, n):
    a, b = t.games[0], t.games[-1]
    show = lambda g: next((e for e in enemies(t, g, 200).values() if e["type"] == kind), None)
    x, y, z = YARD[0] + 3 * (n % 3), YARD[1] + (16 if n < 3 else 25), YARD[2] + 1
    t0 = time.time()
    if not t.expect(all(t.together(lambda g: npcs.ready(t, g, kind)).values()), "%s: the setup does not load" % kind):
        return
    loaded = time.time() - t0
    made = t.together(lambda g: npcs.spawn(t, g, kind, "5d1c0e00-7a11-4c3e-9b00-0000000000%02x" % (n + 1), x, y, z))
    if not t.expect(all(made.values()), "%s: not made: %s" % (kind, made)):
        return
    if not t.expect(everywhere(t, show, 10), "%s: the mod does not see it, nameless %s" % (kind, counters(t, a).get("nameless"))):
        t.shot(kind)
        return
    time.sleep(2)
    for g in t.games:
        e = show(g)
        t.say("%s %s (setup after %.1f s): %s" % (kind, g, loaded, {k: e.get(k) for k in SEEN} if e else "gone"))
    apart, owners = [], []
    end = time.time() + (24 if kind in ("higgs", "mech_octopus", "red_samurai") else 2 if kind == "mech_bike" else 8)   # the bike drives off after 9 s
    while time.time() < end:
        p, q = show(a), show(b)
        if p and q:
            apart.append(math.dist((p["x"], p["y"], p["z"]), (q["x"], q["y"], q["z"])))
            if not owners or owners[-1] != p["owner"]:
                owners.append(p["owner"])
        time.sleep(0.3)
    if apart:
        t.say("%s: apart by median %.2f, worst %.2f m; led by %s in turn" % (kind, statistics.median(apart), max(apart), owners))
        t.expect(statistics.median(apart) < 1.5, "%s: not at one place in all games" % kind)
    t.shot(kind)
    t.expect(len({(show(g) or {}).get("id") for g in t.games}) == 1, "%s: another one in the other game" % kind)
    for g in t.games:
        e = show(g)
        if not e:
            continue
        before = e["life"]
        t.ask(g, "enemies hit %s %d" % (e["id"], max(20, e["max"] * 0.1)))
        t.expect(everywhere(t, lambda o: (show(o) or {"life": 0})["life"] < before - 1, 5), "%s: a hit by %s is not felt everywhere: %s" % (kind, g, {o: (show(o) or {}).get("life") for o in t.games}))
    e = show(b)
    if e:
        for _ in range(12):                                 # Neil loses 5000 of 32000 at most with one blow
            t.ask(b, "enemies kill %s" % e["id"])
            time.sleep(0.5)
            if (show(b) or {"defeat": 0})["defeat"] != -1:
                break
        s = down_everywhere(t, e["id"])
        t.say("%s: killed by %s, down everywhere after %s s" % (kind, b, s))
        t.expect(s is not None, "%s: killed by %s and not down everywhere" % (kind, b))
        time.sleep(3)
        t.shot(kind + "_dead")


def test(t):
    for g in t.games:
        npcs.shield(t, g)
    try:
        for n, kind in enumerate(KINDS):
            one(t, kind, n)
    finally:
        for g in t.games:
            npcs.shield(t, g, False)
    t.say("counters", {g: {k: counters(t, g).get(k) for k in COUNTED} for g in t.games})
