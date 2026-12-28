# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""More than five minutes with the host on one map and the guest on the other: both drive, put cargo down, and pay for buildings, a road among them."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, random, time

from common import *

NEEDS = dict(games=2, spot="start", minutes=16)
APART = 330                       # seconds


def test(t):
    host, guest = t.games[0], t.games[1]
    area = lambda g: t.play.state(g)["area"]
    road = lambda g, i, *what: t.ask(g, " ".join(["structures road %d" % i, *what]))
    home = area(host)
    there = 300 - home                                      # 200 and 100
    stations = t.ask(guest, "structures stations %d" % there)["stations"]
    back = t.ask(guest, "structures stations %d" % home)["stations"][0]["id"]
    for s in stations[:6]:
        if t.ask(guest, "structures travel %d" % s["id"])["ok"] and t.until(lambda: t.play.in_world(guest) and area(guest) == there, 60):
            break
    t.need(area(guest) == there, "the guest did not get to the other map")
    time.sleep(8)
    t.say("host in %s, guest in %s" % (area(host), area(guest)))

    # ---- buildings over there: a level paid by the guest, a road finished by him
    near = t.ask(guest, "structures near 400")["near"]
    can = [s for s in near if s["area"] == there and s["kind"] in ("postbox", "generator", "watchtower", "shelter", "bridge") and 1 <= s["level"] < 3][:1]
    made = t.ask(guest, "structures build postbox 8")
    if t.expect(made.get("id") and everywhere(t, lambda g: shown(t, g, made["id"]), 30), "his postbox is not everywhere"):
        can.append(dict(id=made["id"], kind="postbox", level=1))
    for s in can:
        before = {g: shown(t, g, s["id"]) for g in t.games}
        t.ask(guest, "structures pay %d 5000 5000 5000 5000 5000 5000" % s["id"])
        up = everywhere(t, lambda g: shown(t, g, s["id"]) and shown(t, g, s["id"])[0] > s["level"], 40)
        t.say("%s %d" % (s["kind"], s["id"]), before, {g: shown(t, g, s["id"]) for g in t.games})
        t.expect(up, "the level of %s, raised on the other map, is not higher everywhere" % s["kind"])
    pavers = [p for p in t.ask(guest, "structures pavers 80")["pavers"] if p["kind"] == "paver" and p["section"] and p["area"] == there and road(guest, p["section"])["ok"]]
    i = None
    if t.expect(pavers, "no paver over there"):
        p = pavers[0]
        i = p["section"]
        t.play.teleport(guest, p["x"] + 4, p["y"] + 4, p["z"])
        if road(guest, i)["done"]:
            road(guest, i, "destroy")            # his alone, so the table gives it back at once: what a road of the other map does here
            t.expect(t.until(lambda: road(guest, i)["done"], 40), "a road only his game lost did not come back")
            t.say("lost here only", {g: road(g, i) for g in t.games})
            road(host, i, "destroy")             # and the host's, for a map where he is not
            t.expect(everywhere(t, lambda g: not road(g, i)["done"], 40), "the road the host's world lost is not gone everywhere")
        t.say("no road", {g: road(g, i) for g in t.games})
        t.ask(guest, "structures pay %d 9000 9000 9000 9000 9000 9000" % p["id"])
        t.expect(t.until(lambda: road(guest, i)["done"], 40), "the guest's road was not finished")
        t.expect(t.until(lambda: road(host, i).get("row_done"), 10), "the host's table does not know the guest's road")
        t.say("built by the guest", {g: road(g, i) for g in t.games})
        t.shot("road", [guest])

    # ---- both drive about and put cargo down
    cars, left = {}, []
    for g in t.games:
        cars[g] = spawn(t, g, "truck", 9)
        t.expect(cars[g], "%s has no truck" % g)
    time.sleep(4)

    def trip(g):
        rnd = random.Random(g)
        end = time.time() + APART
        while time.time() < end:
            if cars[g] and not t.play.seated(g):
                t.play.get_on(g, cars[g])
            for _ in range(6):
                t.play.pad(g, lx=rnd.uniform(-0.6, 0.6), rt=1.0, ms=2500)
                t.play.pad(g, lx=rnd.uniform(-0.6, 0.6), lt=1.0, ms=1800)
            if t.play.seated(g):
                t.play.get_off(g)
            key = make(t, g, len(left))
            if key and t.ask(g, "cargo drop " + key)["ok"]:
                left.append(key)
            time.sleep(1)
    t.together(trip)
    t.say("%d pieces put down in %d s" % (len(left), APART))
    t.expect(len(left) >= 6, "hardly any cargo was put down")
    t.shot("apart")
    where = {g: {k: (piece(t, g, k)["where"], piece(t, g, k).get("area")) for k in left} for g in t.games}
    t.expect(where[host] == where[guest], "the cargo differs: %s" % where)
    t.say(where[host])
    cars_ = {g: {k: [round(v) for v in (r["x"], r["y"], r["z"])] if "x" in r else r for k, r in rows(t, g).items() if k in cars.values()} for g in t.games}
    t.say("trucks", cars_)

    # ---- together again
    settled(t, "the time apart", 40)
    save_and_load(t)
    if i:
        t.say("after the host's save and load", {g: road(g, i) for g in t.games})
        t.expect(everywhere(t, lambda g: (r := road(g, i))["done"] or r["building"], 20), "the guest's road is lost after the host's save")
    t.ask(guest, "structures travel %d" % back)
    t.expect(t.until(lambda: t.play.in_world(guest) and area(guest) == home, 60), "the guest did not come back")
    settled(t, "being together again", 60)
