# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Cargo through loads: a piece picked up in the first moments after one, a delivery the host's older save knows nothing of, and a friend who joins while a loaded truck drives."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, threading, time

from common import *

NEEDS = dict(games=2, spot="truck", minutes=9)


def load_slot(t, g, truck):
    """The carrier number and the slot of a truck's load, in one game."""
    v = t.play.vehicle(g, truck, 200)
    c = min((c for c in t.ask(g, "cargo carriers 60")["carriers"] if c["type"] == 6), key=lambda c: abs(c["dist"] - v["m"]), default=None)
    return (c["id"], next((s for s in ("1", "3", "9") if s in c["slots"]), next(iter(c["slots"])))) if c else None


def order_of(t, m):
    return t.ask(t.games[0], "cargo order " + m)


def test(t):
    host, g = t.games[0], t.games[1]
    truck = the_truck(t)
    t.together(lambda x: t.ask(x, "cargo tell 1"))

    # A delivery made after the save is undone by loading it, and the piece is there again.
    m = order_with_cargo(t)
    if t.expect(m, "no order with pieces of its own"):
        had = {p["id"]: p["where"] for p in order_of(t, m)["pieces"]}
        key = next(iter(had))
        before = order_of(t, m)["delivered"]
        t.say("order %s, delivered %d: %s" % (m, before, had))

    # Two pieces on the ground beside the guest, for his first moments after the load.
    keys = [make(t, host, i) for i in range(2)]
    t.need(all(keys), "no new cargo")
    q = t.play.pos(g)
    home = t.play.pos(host)
    t.play.put(host, q[0] + 2, q[1], q[2] + 0.5)
    time.sleep(1.5)
    for k in keys:
        t.expect(t.ask(host, "cargo drop " + k)["ok"] and on_ground(t, k), "%s does not lie there" % k)
    t.play.put(host, home[0], home[1], home[2] + 0.5)
    settled(t, "the preparations")

    n = {x: t.play.state(x)["serial"] for x in t.games}
    transfer = lambda: t.ask(host, "status")["transfer"]
    s = transfer()["serial"]
    t.need(t.until(lambda: t.ask(host, "save")["ok"], 20) and t.until(lambda: transfer()["serial"] > s and transfer()["make"] == "idle", 60), "the host cannot save")
    if m:
        t.expect(t.ask(host, "cargo deliver " + key)["ok"], "the piece of the order cannot be delivered")
        t.expect(everywhere(t, lambda x: t.ask(x, "cargo order " + m)["delivered"] == before + 1), "the delivery does not count everywhere")
    t.need(t.until(lambda: t.ask(host, "save load")["ok"], 20), "the host cannot load")
    tries = []

    def grab():
        """As soon as his game lets him, long before the table is whole."""
        end = time.time() + 150
        while time.time() < end:
            if t.play.state(g)["serial"] > n[g] and t.play.state(g)["phase"] == "world":
                r = t.ask(g, "cargo take " + keys[0])
                tries.append((round(time.time() % 1000, 1), r.get("error", "ok"), t.ask(g, "cargo state").get("ready")))
                if r["ok"]:
                    return
            time.sleep(0.05)
    grab()
    t.say("the guest grabs: %s ... %s" % (tries[:2], tries[-3:]))
    t.need(t.until(lambda: all(t.play.state(x)["serial"] > n[x] and t.play.in_world(x) for x in t.games), 150), "not everybody is back after the load")
    t.expect(held_by(t, keys[0], g), "what the guest took right after the load is not his: %s" % {x: piece(t, x, keys[0]) for x in t.games})
    settled(t, "the load", 45)
    if m:
        t.expect(everywhere(t, lambda x: t.ask(x, "cargo order " + m)["delivered"] == before), "the delivery still counts after the older save: %s" % {x: t.ask(x, "cargo order " + m)["delivered"] for x in t.games})
        now = {p["id"]: p["where"] for p in order_of(t, m)["pieces"]}
        t.expect(now == had, "the order's pieces are not as before: %s" % now)
    t.shot("cargo_after_load")

    # The guest goes to his menu, the host drives a loaded truck, the guest joins again.
    truck = the_truck(t)
    where = load_slot(t, host, truck)
    t.say("the truck's load: %s" % (where,))
    t.expect(take(t, host, keys[1]), "the host cannot take the other piece")
    r = t.ask(host, "cargo load %s %s %s" % (keys[1], where[0], where[1]))
    t.need(r["ok"], "the piece does not go onto the truck: %s" % r)
    t.expect(everywhere(t, lambda x: piece(t, x, keys[1])["where"] == "carrier" == piece(t, x, keys[1])["here"]), "the load is not on the truck everywhere")
    t.ask(g, "start title")
    t.need(t.until(lambda: t.ask(g, "status")["title"]["again"], 60), "the guest does not get to his menu")
    t.need(t.play.get_on(host, truck), "the host does not get into the truck")
    going = [True]
    way = [0.0]

    def drive():
        p = t.play.pos(host)
        while going[0]:
            t.play.pad(host, 0.55, 0, 1500, rt=0.6)
            q = t.play.pos(host)
            if math.dist(p, q) < 1:
                t.play.pad(host, -0.6, 0, 1500, lt=0.9)
            way[0] += math.dist(p, q)
            p = q
    d = threading.Thread(target=drive)
    d.start()
    try:
        time.sleep(3)
        t.play.pad(g, buttons="a", ms=80)
        ok = t.until(lambda: t.play.in_world(g), 120)
        t.expect(ok, "the guest is not back in the world")
        on = lambda: piece(t, g, keys[1])["here"] == "carrier"
        t.expect(t.until(on, 40), "the moving truck's load is not on it for the guest: %s" % piece(t, g, keys[1]))
        t.say("while it still drives: %s" % piece(t, g, keys[1]))
        t.shot("cargo_moving_truck")
        p = [r for r in t.ask(g, "cargo carriers 400")["carriers"] if r["type"] == 6]
        t.say("the guest's trucks: %s" % p)
    finally:
        going[0] = False
        d.join()
    t.say("the truck went %d m" % way[0])
    t.expect(way[0] > 30, "the truck did not get anywhere")
    t.play.pad(host, 0, 0, 2500, lt=1.0)
    t.expect(t.play.get_off(host), "the host does not get off")
    time.sleep(3)
    a, b = t.play.vehicle(host, truck, 400), t.play.vehicle(g, truck, 400)
    t.expect(a and b and math.dist((a["x"], a["y"]), (b["x"], b["y"])) < 1.5, "the truck stands elsewhere: %s %s" % (a, b))
    t.expect(everywhere(t, lambda x: piece(t, x, keys[1])["here"] == "carrier"), "the load is lost after the drive")
    t.shot("cargo_truck_parked")
    settled(t, "the truck", 45)
