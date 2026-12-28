# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The vehicles of enemies in a camp: every game has the same ones, at the same places."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, struct, time

from common import *

NEEDS = dict(games=2, spot="camp", minutes=5)


def theirs(t, g):
    """{number: (kind, place, driver, locator)} of the vehicles of enemies within 400 m."""
    out = {}
    for x in t.ask(g, "vehicles near 100")["near"]:
        if x["origin"] != 3 or x["m"] > 400:
            continue
        b = bytes.fromhex(t.ask(g, "read 0x%x 64" % (int(x["at"], 16) + 0x4A8))["hex"])
        guid = t.ask(g, "read 0x%x 16" % (int(x["at"], 16) + 0x720))["hex"]
        out["%s %s" % (b[:8].hex(), guid[:16])] = (x["kind"], (x["x"], x["y"], x["z"]), x["driver"], x["m"], x["awake"])
    return out


def test(t):
    host = t.games[0]
    for n in range(4):
        all = {g: theirs(t, g) for g in t.games}
        for g in t.games:
            t.say("%s has %d: %s" % (g, len(all[g]), all[g]))
        time.sleep(12)
    t.say("counters %s" % {g: t.ask(g, "status")["features"]["vehicles"]["counters"] for g in t.games})
    for g in t.games[1:]:
        t.expect(set(all[g]) == set(all[host]), "only %s has %s, only the host %s" % (g, set(all[g]) - set(all[host]), set(all[host]) - set(all[g])))
        for k in set(all[g]) & set(all[host]):
            m = math.dist(all[g][k][1], all[host][k][1])
            t.expect(m < 3, "%s %s stands %.1f m off in %s" % (all[host][k][0], k, m, g))
