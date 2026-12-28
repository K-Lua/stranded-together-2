# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The garage on the ship is in the same list: a guest without a game stores there, it lasts through a load, and the host takes it out by the ship's own menu."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, struct, time

from common import *
from garage import alive, equal, garage, kept, menu

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=7)
GARAGE, PUT, SHIP = 229, 1, 300


def test(t):
    host, who = t.games[0], t.phantoms.all()[0]["n"]
    t.expect(t.until(lambda: garage(t, host)["settled"], 30), "the garage was never made a list")
    n = garage(t, host)["kept"]
    body = struct.pack("<BQ", PUT, 2001) + struct.pack("<IHHIIIQBB", SHIP, 2, 0, 0, 0, 0, 0, 0, 0) + struct.pack("<QI", 0, 0)
    t.expect(t.phantoms.ask("word %d %x 1 1 %s" % (who, GARAGE, body.hex()))["ok"], "the guest cannot say it")
    equal(t, "a bike put into the ship's garage", n + 1)
    save_and_load(t)
    equal(t, "a load", n + 1, 30)
    here = [x for x in kept(t, host).values() if x["place"] == SHIP and x["kind"] == 2]
    t.need(here, "it is not on the ship after the load: %s" % kept(t, host))
    ship = next((p for p in garage(t, host, "places")["places"] if p["place"] == SHIP), None)
    t.say("the ship: %s" % ship)
    t.need(ship, "the level does not know the ship as a place")
    # Its own place is in the water: first to the facility on the shore beside it.
    shore = min((p for p in garage(t, host, "places")["places"] if p["category"] in (0, 1)), key=lambda p: math.dist((p["x"], p["y"]), (ship["x"], ship["y"])))
    t.play.teleport(host, shore["x"] + 6, shore["y"] + 6, shore["z"] + 1)
    at = t.until(lambda: (lambda r: r if r["ok"] else None)(garage(t, host, "where %d" % SHIP)), 40)
    t.shot("garage_ship")
    t.need(at, "no elevator of the ship near it: %s" % garage(t, host, "where %d" % SHIP))
    t.say("its elevator: %s" % at)
    t.play.teleport(host, at["x"], at["y"], at["z"] + 2)
    time.sleep(5)
    before = alive(t, host)
    menu(t, host, ("leave", lambda x: x["id"] == here[-1]["id"]), place=SHIP)
    equal(t, "the host took it out on the ship", n)
    new = t.until(lambda: alive(t, host) - before, 15)
    t.expect(new and len(new) == 1, "%s came out" % new)
    t.shot("garage_ship_out")
