# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host stands in a menu for more than five minutes: what a guest did meanwhile (an order, a step, points) is answered then, and counts once."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="yard", minutes=9)
ORDER, FACT = "0000010100000014", "abcdefabcdefabcdefabcdefabcdef12"


def home(t, g):
    return t.ask(g, "campaign facilities")["households"][0]


def test(t):
    host, guest = t.games[0], t.games[-1]
    line_up(t)
    before = home(t, host)
    t.ask(host, "campaign busy 320")
    began = time.time()
    t.need(t.ask(guest, "campaign start " + ORDER)["ok"], "the guest cannot start the order")
    t.ask(guest, "campaign fact global %s int 7" % FACT)
    t.ask(guest, "campaign points %d 30" % before["id"])
    has = lambda g: any(f["here"] == "7" for f in t.ask(g, "campaign facts " + FACT)["facts"])
    t.expect(has(guest) and not has(host), "the question does not wait")
    t.say("waits: %s" % t.ask(host, "campaign")["facts"])
    time.sleep(325 - (time.time() - began))
    t.expect(everywhere(t, has, 20), "the fact is lost after %.0f s" % (time.time() - began))
    t.expect(everywhere(t, lambda g: t.ask(g, "campaign mission " + ORDER)["mission"]["run"] == 20, 20), "the order is lost")
    t.expect(everywhere(t, lambda g: home(t, g)["points"] == before["points"] + 30 or home(t, g)["level"] > before["level"], 20), "the points: %s before, now %s" % (before, {g: home(t, g) for g in t.games}))
    t.settled(30)
