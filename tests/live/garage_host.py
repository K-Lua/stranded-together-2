# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host's garage by his own menu: put in, through a load, taken out; a guest without a game is a moment before him; recycled."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *
from garage_guests import PUT, TAKE, Guests
from garage import alive, at_lift, equal, garage, go, kept, menu, on_lift

NEEDS = dict(games=1, phantoms=2, spot="yard", minutes=7)
OUT = lambda x: x["state"] == "out" and x["kind"] == 2


def test(t):
    host = t.games[0]
    a, b = [x["n"] for x in t.phantoms.all()]
    t.expect(t.until(lambda: garage(t, host)["settled"], 30), "the garage was never made a list")
    n = garage(t, host)["kept"]
    t.say("at the start", garage(t, host, "list"))
    at = go(t)
    spot = (at["x"], at["y"], at["z"] + 1)

    # ---- the host by his own menu
    key = on_lift(t, host)
    old = set(kept(t, host))
    t.shot("garage_host_bike")
    menu(t, host, ("store", OUT))
    equal(t, "the host stored a bike", n + 1)
    t.expect(t.until(lambda: rows(t, host)[key]["gone"] and not rows(t, host)[key]["here"], 15), "it still stands in the world: %s" % rows(t, host).get(key))
    save_and_load(t)
    equal(t, "a load", n + 1, 30)
    here = [k for k, x in kept(t, host).items() if x["place"] == at["place"] and x["state"] == "stored" and x["kind"] == 2]
    t.need(here, "it is not in the garage after the load")
    go(t)
    before = alive(t, host)
    menu(t, host, ("leave", lambda x: x["id"] == here[-1]))
    equal(t, "the host took it out", n)
    new = t.until(lambda: alive(t, host) - before, 15)
    if t.expect(new and len(new) == 1 and len(at_lift(t, host, at)) == 1, "%s came out: %s" % (new, at_lift(t, host, at))):
        key = next(iter(new))
    t.shot("garage_host_out")

    # ---- against guests
    guests, place = Guests(t), at["place"]
    # The host takes what a guest took a moment before, while his menu is open.
    guests.says(a, PUT, id=1004, place=place)
    equal(t, "a new one", n + 1)
    before = alive(t, host)
    garage(t, host, "begin")
    time.sleep(1)
    x = next(x for x in garage(t, host, "list")["list"] if int(x["id"], 16) == 1004)
    guests.says(b, TAKE, id=1004, token=70004, told=guests.told(70004, (spot[0] + 12, spot[1] + 12, spot[2])))
    garage(t, host, "leave %d" % x["n"])
    time.sleep(3)
    t.expect(t.until(lambda: garage(t, host, "close").get("closed"), 15), "the garage does not close")
    equal(t, "the host was a moment too late", n + 1, 30)       # his menu put away what stood on the elevator
    time.sleep(8)
    left = alive(t, host) - before
    t.expect(len(left) == 1, "%s vehicles instead of one: %s" % (len(left), left))

    t.shot("garage_host_late")
    menu(t, host, ("scrap", lambda x: x["state"] == "stored" and x["place"] == place and x["kind"] == 2))
    equal(t, "the host recycled the stored one", n)
    t.expect(alive(t, host) - before == left, "recycling it changed the world")
    t.say("counters", t.ask(host, "status")["features"]["garage"], garage(t, host))
