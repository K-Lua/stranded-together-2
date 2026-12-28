# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Garages, the rest: a bike stored with its cargo while the guest's line is down, painted, sent by the monorail and there once when the train stops; a truck a guest takes out keeps its colour."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *
from garage import alive, at_lift, equal, garage, go, kept, menu, on_lift

NEEDS = dict(games=2, spot="yard", minutes=10, errors_ok=True)


def carrier(t, g, key):
    """The load of a bike in one game: its carrier's number and a slot."""
    v = t.play.vehicle(g, key, 200)
    c = min((c for c in t.ask(g, "cargo carriers 60")["carriers"] if c["type"] == 6), key=lambda c: abs(c["dist"] - v["m"]), default=None)
    return (c["id"], next(iter(c["slots"]))) if c else None


def test(t):
    host, guest = t.games[0], t.games[1]
    t.need(everywhere(t, lambda g: garage(t, g)["settled"], 30), "a garage was never compared")
    n = garage(t, host)["kept"]
    at = go(t)
    others = [p["place"] for p in garage(t, host, "places")["places"] if p["place"] != at["place"] and p["loaded"] and p["category"] < 2]     # of this map only

    # Stored with a piece of cargo on it, by a guest whose line is down.
    key = on_lift(t, host)
    t.need(everywhere(t, lambda g: rows(t, g).get(key, {}).get("here"), 20), "the guest has no copy of the bike")
    piece_id = make(t, host)
    where = carrier(t, host, key)
    loaded = piece_id and where and t.expect(t.ask(host, "cargo load %s %s %s" % (piece_id, where[0], where[1]))["ok"], "the piece does not go on the bike")
    if loaded:
        t.expect(everywhere(t, lambda g: piece(t, g, piece_id)["where"] == "carrier"), "the piece is not on the bike everywhere")
        t.say("on the bike: %s" % piece(t, host, piece_id))
    old = set(kept(t, host))
    t.ask(guest, "cut 14")
    time.sleep(4)
    menu(t, guest, ("store", lambda x: x["state"] == "out" and x["kind"] == 2))
    s = garage(t, guest)
    t.expect(s["kept"] == n + 1 and garage(t, host)["kept"] == n and rows(t, host)[key]["here"], "the guest is not alone: %s" % s)
    t.need(t.until(lambda: garage(t, host)["kept"] == n + 1, 90), "the guest's word never came")
    equal(t, "a bike stored while the line was down", n + 1, 40)
    t.expect(everywhere(t, lambda g: rows(t, g)[key]["gone"] and not rows(t, g)[key]["here"], 20), "it still stands in the world: %s" % [rows(t, g).get(key) for g in t.games])
    if loaded:
        t.say("its cargo: %s" % {g: piece(t, g, piece_id) for g in t.games})
        t.expect(len({piece(t, g, piece_id)["where"] for g in t.games}) == 1 and piece(t, host, piece_id)["where"] not in ("none", "gone"), "the cargo of the bike is lost")
    mine = t.need(next(iter(set(kept(t, host)) - old), None), "the bike is nowhere")

    # Painted by the guest while it stands in there.
    x = next(x for x in garage(t, guest, "list")["list"] if x["id"] == mine)
    t.ask(guest, "garage begin")
    t.expect(garage(t, guest, "paint %d 3" % x["n"])["ok"], "it cannot be painted")
    t.until(lambda: garage(t, guest, "close").get("closed"), 15)
    t.expect(everywhere(t, lambda g: kept(t, g).get(mine, {}).get("colour") == 3, 10), "the colour is not the same: %s" % [kept(t, g).get(mine) for g in t.games])

    # Out again by the guest: the host's game makes it, in that colour.
    before = alive(t, host)
    menu(t, guest, ("leave", lambda x: x["id"] == mine))
    equal(t, "the guest took it out", n)
    new = t.until(lambda: alive(t, host) - before, 25)
    t.need(new and len(new) == 1, "%s vehicles came out" % (new and len(new)))
    key = new.pop()
    t.expect(everywhere(t, lambda g: len(at_lift(t, g, at)) == 1, 30), "bikes at the elevator: %s" % [at_lift(t, g, at) for g in t.games])
    time.sleep(6)
    seen = {g: next(iter(at_lift(t, g, at)), {}) for g in t.games}
    t.say("after the elevator: %s" % seen)
    t.expect(all(abs(seen[guest].get(k, 0) - seen[host].get(k, 99)) < 1 for k in "xyz"), "it stands elsewhere: %s" % seen)
    t.shot("garage_painted")

    # By the monorail to another facility: on the way in every game, and after a load it is there, once.
    if t.expect(others, "no other facility with a garage is known"):
        # what is the nearest vehicle now has to be the one on the elevator
        t.expect(garage(t, guest, "begin")["ok"], "the garage does not open")
        time.sleep(1)
        r = next((x for x in garage(t, guest, "list")["list"] if x["state"] == "out" and x["kind"] == 2), None)
        if t.expect(r and garage(t, guest, "send %d %d" % (r["n"], others[0]))["ok"], "it cannot be sent"):
            time.sleep(1)
            t.expect(t.until(lambda: garage(t, guest, "close").get("closed"), 15), "the garage does not close")
            equal(t, "it went by the monorail", n + 1)
            t.expect(everywhere(t, lambda g: any(x["state"] == "on the train" and x["place"] == others[0] for x in kept(t, g).values()), 10), "it is not on its way everywhere")
            save_and_load(t)
            equal(t, "a load with one on the monorail", n + 1, 40)
            before = alive(t, host)
            t.together(lambda g: garage(t, g, "arrive %d" % others[0]))       # the train stops there in both games
            equal(t, "the train brought it", n, 40)
            time.sleep(5)
            out = {g: sorted(alive(t, g) - before) for g in t.games}
            t.expect(all(len(o) == 1 for o in out.values()) and len({tuple(o) for o in out.values()}) == 1, "what came off the train: %s" % out)
        else:
            t.until(lambda: garage(t, guest, "close").get("closed"), 15)
    settled(t, "the garage")
