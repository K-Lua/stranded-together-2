# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host's garage against two guests without a game: they store one bike at one moment, say it again, lose a word, take it out both at once, paint and recycle it; one sent by the monorail arrives once."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import struct, time

from common import *
from garage import alive, at_lift, equal, garage, kept

NEEDS = dict(games=1, phantoms=2, spot="yard", minutes=7)
GARAGE = 229
PUT, TAKE, DROP, CHANGE = 1, 2, 3, 4


class Guests:
    def __init__(self, t):
        self.t, self.last, self.waiting = t, {}, {}

    def says(self, who, what, id=0, vehicle=0, token=0, told=b"", place=0, colour=0, state=0, times=1, lost=False):
        """One new wish of a guest, laid out as Wish in vehicle_garage_rules.hpp; lost: it never arrives, and comes with his next one."""
        n = self.last[who] = self.last.get(who, 0) + 1
        body = struct.pack("<BQ", what, id) + struct.pack("<IHHIIIQBB", place, 2, 0, colour, 0, 0, 0, state, 0) + struct.pack("<QI", vehicle, token) + told
        words = self.waiting.setdefault(who, [])
        words.append((n, body))
        if lost:
            return
        for k, body in words * times:
            self.t.expect(self.t.phantoms.ask("word %d %x %d %d %s" % (who, GARAGE, words[0][0], k, body.hex()))["ok"], "p%d cannot say it" % who)
        words.clear()

    def told(self, token, at):
        """A bike as the guest's game describes one he took out (kBuilt in world_vehicles.cpp)."""
        area = self.t.ask(self.t.games[0], "vehicles table")["table"][0]["area"]
        ident = struct.pack("<QQQIIIBBB", 0, 0, 0, 0, 0, token, 2, 255, 0)
        pose = struct.pack("<d3d3f3h3hHBB6x", 0, *at, 0, 0, 0, 32767, 0, 0, 0, 32767, 0, area, 255, 0)
        return b"\x01" + ident + pose + struct.pack("<4f", 100, 0, 1000, 0)


def test(t):
    host, guests = t.games[0], Guests(t)
    a, b = [x["n"] for x in t.phantoms.all()]
    t.expect(t.until(lambda: garage(t, host)["settled"], 30), "the garage was never made a list")
    n = garage(t, host)["kept"]
    place = garage(t, host, "places")["places"][0]["place"]
    near = lambda: {x["key"]: x for x in t.ask(host, "vehicles near 60")["near"] if x["kind"] == "bike" and x.get("key")}
    old = near()                                          # the table fills while the guests come: the new one is the one beside him
    t.expect(t.ask(host, "vehicles spawn bike 9")["ok"], "no bike")
    key = t.need(t.until(lambda: next(iter(set(near()) - set(old)), None), 25), "no new bike beside him")
    time.sleep(4)
    at = near()[key]
    t.say("the bike: %s" % at)
    spot = (at["x"], at["y"], at["z"] + 1)
    others = len(at_lift(t, host, at)) - 1                # bikes that stood there before
    t.play.put(host, *seen_from(t, host, at, 7))
    time.sleep(2)
    t.shot("guests_bike")

    number = int(key, 16)
    guests.says(a, PUT, id=1001, vehicle=number, place=place, times=4)
    guests.says(b, PUT, id=1002, vehicle=number, place=place)
    equal(t, "two guests stored the same bike, one said it four times", n + 1)
    t.expect(t.until(lambda: len(at_lift(t, host, at)) == others and rows(t, host)[key]["gone"], 15), "the bike is still there: %s" % at_lift(t, host, at))
    mine = [k for k in kept(t, host) if int(k, 16) in (1001, 1002)]
    t.expect(len(mine) == 1 and int(mine[0], 16) == 1001, "it is not the first one's: %s" % mine)
    guests.says(a, CHANGE, id=1001, place=place, colour=3)
    t.expect(t.until(lambda: kept(t, host).get(mine[0], {}).get("colour") == 3, 8), "it was not painted")

    before = alive(t, host)
    guests.says(a, TAKE, id=1001, token=70001, told=guests.told(70001, spot), times=3)
    guests.says(b, TAKE, id=1001, token=70002, told=guests.told(70002, spot))
    equal(t, "two guests took it", n, 30)
    time.sleep(6)
    t.expect(len(alive(t, host) - before) == 1 and len(at_lift(t, host, at)) == others + 1, "vehicles made: %s" % (alive(t, host) - before))
    t.shot("guests_out")
    new = alive(t, host) - before
    if new:
        number = int(next(iter(new)), 16)
        guests.says(b, PUT, id=1003, vehicle=number, place=place, lost=True)
        guests.says(b, TAKE, id=1003, token=70003, told=guests.told(70003, spot))
        equal(t, "stored and taken by one whose first word was lost", n, 30)
        time.sleep(4)
        t.expect(len(alive(t, host) - before) == 1 and len(at_lift(t, host, at)) == others + 1, "after that: %s" % at_lift(t, host, at))
        number = int(next(iter(alive(t, host) - before), "0"), 16)
        guests.says(a, DROP, vehicle=number)
        t.expect(t.until(lambda: len(at_lift(t, host, at)) == others, 15), "the recycled bike stays")
    t.shot("guests_recycled")

    # ---- the monorail: under way through a load, and there once when the train stops
    far = t.need(next((p for p in garage(t, host, "places")["places"] if p["loaded"] and p["category"] < 2), None), "no facility far off")
    guests.says(a, PUT, id=1005, place=far["place"], state=3)
    equal(t, "one on the monorail", n + 1)
    save_and_load(t)
    equal(t, "a load with one on the monorail", n + 1, 30)
    before = alive(t, host)
    t.say("the train at %s: %s" % (far, garage(t, host, "arrive %d" % far["place"])))
    garage(t, host, "arrive %d" % far["place"])           # and again before it is made
    equal(t, "the train brought it", n, 30)
    time.sleep(5)
    came = alive(t, host) - before
    t.expect(len(came) == 1, "from the train came %s" % came)
    t.say("it stands at %s" % [rows(t, host)[k] for k in came])
    t.say("counters", t.ask(host, "status")["features"]["garage"])
