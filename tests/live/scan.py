# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The pulse of a scan is heard by the others from where the one stands who scans: his double scans when he does."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=3)


def test(t):
    g = t.games[0]
    count = lambda what: t.ask(g, "status")["features"]["scan"]["counters"].get(what, 0)
    time.sleep(2)
    t.need(free_hands(t, g), "his hands are not free")
    t.expect(not count("own") and not count("heard"), "a scan before there was one")
    for n in range(1, 4):
        t.play.pad(g, buttons="lb", ms=120, wait=False)
        time.sleep(0.5)
        t.shot("scan%d" % n)
        t.expect(t.until(lambda: count("own") == n and count("heard") == n, 5, 0.2), "scan %d: told %d, heard %d" % (n, count("own"), count("heard")))
        time.sleep(4)
    t.say(t.ask(g, "status")["features"]["scan"]["counters"])
