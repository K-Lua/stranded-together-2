# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Orders that a guest ends, gives up and begins while his line is down: when it is back they stand so for everybody."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="yard", minutes=5)
DONE, GIVEN_UP, BEGUN = "0000010100000014", "000001010000003c", "0000010100000046"


def order(t, g, o):
    return t.ask(g, "campaign mission " + o)["mission"]


def runs(t, g, o):
    return order(t, g, o)["run"] in (20, 90, 100)


def test(t):
    guest = t.games[-1]
    line_up(t)
    for o in (DONE, GIVEN_UP):
        t.need(t.until(lambda: t.ask(guest, "campaign start " + o)["ok"], 20), "the guest cannot start " + o)
        t.need(everywhere(t, lambda g: runs(t, g, o), 30), o + " does not run everywhere")
    t.settled(30)
    before = {g: order(t, g, DONE) for g in t.games}
    t.ask(guest, "cut 40")
    t.need(t.until(lambda: not t.ask(guest, "campaign")["acting"], 30), "the line did not break")
    t.need(t.until(lambda: t.ask(guest, "campaign success " + DONE)["ok"], 10) and t.until(lambda: not runs(t, guest, DONE), 10), "he cannot end his order alone")
    t.need(t.until(lambda: t.ask(guest, "campaign cancel " + GIVEN_UP)["ok"], 10) and t.until(lambda: not runs(t, guest, GIVEN_UP), 10), "he cannot give his order up alone")
    t.need(t.until(lambda: t.ask(guest, "campaign start " + BEGUN)["ok"], 10) and t.until(lambda: runs(t, guest, BEGUN), 10), "he cannot begin an order alone")
    alone = order(t, guest, DONE)
    t.need(not t.ask(guest, "campaign")["acting"], "the line was back too early")
    t.need(t.until(lambda: t.ask(guest, "campaign")["acting"], 60), "the guest does not come back")
    t.expect(everywhere(t, lambda g: not runs(t, g, DONE) and order(t, g, DONE)["successes"] == before[g]["successes"] + 1, 20), "the order he ended: %s" % {g: order(t, g, DONE) for g in t.games})
    t.expect(everywhere(t, lambda g: not runs(t, g, GIVEN_UP), 20), "the order he gave up runs")
    t.expect(everywhere(t, lambda g: runs(t, g, BEGUN), 20), "the order he began does not run everywhere")
    t.expect(order(t, guest, DONE)["starts"] == alone["starts"], "his game began the ended order once more")
    t.shot("after")
    t.settled(30)
