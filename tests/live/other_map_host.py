# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What a guest without a game pays for and finishes on the map where the host is not: the host's save has it, and it stands there when he comes."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collections, time

from common import *

NEEDS = dict(games=1, phantoms=1, spot="start", minutes=10)


def test(t):
    g, ph = t.games[0], t.phantoms
    n = ph.all()[0]["n"]
    area = lambda: t.play.state(g)["area"]
    road = lambda i, *what: t.ask(g, " ".join(["structures road %d" % i, *what]))
    def pavers():
        """Those with a section, of both maps; and how many of each map there are at all."""
        all = [p for p in t.ask(g, "structures pavers 400")["pavers"] if p["kind"] == "paver"]
        good = [p for p in all if p["section"] and road(p["section"])["ok"]]
        t.say("in area", area(), "pavers", dict(collections.Counter(p["area"] for p in all)), "with a section", dict(collections.Counter(p["area"] for p in good)))
        return good

    def travel(to):
        for s in t.ask(g, "structures stations %d" % to)["stations"][:6]:
            if t.ask(g, "structures travel %d" % s["id"])["ok"] and t.until(lambda: t.play.in_world(g) and area() == to, 60):
                time.sleep(8)
                return
        t.need(False, "the host did not get to area %d" % to)
    found = pavers() or travel(300 - area()) or pavers()    # the maps are 100 and 200
    t.need(found, "no paver with a section on either map")
    there = found[0]["area"]
    home = 300 - there                                      # where the host is while the guest works over there
    if area() != there:
        travel(there)
    made = t.ask(g, "structures build generator 9").get("id")
    t.need(made and t.until(lambda: shown(t, g, made), 25), "no generator")
    time.sleep(3)
    p = next(p for p in pavers() if p["area"] == there)
    i = p["section"]
    if road(i)["done"]:
        road(i, "destroy")
        t.expect(t.until(lambda: not road(i)["done"], 40), "the road is not gone")
        time.sleep(3)
    t.play.teleport(g, p["x"] + 4, p["y"] + 4, p["z"])
    time.sleep(4)
    t.shot("no_road")
    before = shown(t, g, made), road(i)
    travel(home)

    ph.ask("payall %d %x 6 5000" % (n, made))
    ph.ask("road %d %x" % (n, there << 32 | i))
    time.sleep(6)
    t.say("done by the guest", before, shown(t, g, made), road(i))
    t.expect(shown(t, g, made)[1][1] == before[0][1][1] + 5000, "the payment did not count: %s" % (shown(t, g, made),))
    t.expect(road(i)["done"] or road(i)["building"], "the host's world does not have the road: %s" % road(i))
    save_and_load(t)
    t.say("after the save and load", shown(t, g, made), road(i))
    t.expect(road(i)["done"] or road(i)["building"], "the road is lost with the load: %s" % road(i))
    travel(there)
    t.play.teleport(g, p["x"] + 4, p["y"] + 4, p["z"])
    ok = t.until(lambda: road(i)["done"], 40)
    time.sleep(4)
    t.say("over there again", shown(t, g, made), road(i), t.ask(g, "status")["features"]["structures"]["counters"])
    t.expect(ok, "the road is not finished: %s" % road(i))
    t.expect(shown(t, g, made)[0] > before[0][0], "the level is not higher: %s, before %s" % (shown(t, g, made), before[0]))
    t.shot("road")
