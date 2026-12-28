# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A road that falls to pieces does so for everybody, a guest builds it again, and wear and repair of roads and rails are the same in all games."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="start", minutes=8)


def test(t):
    host, guest = t.games[0], t.games[1]
    road = lambda g, i, *what: t.ask(g, " ".join(["structures road %d" % i, *what]))
    pavers = [p for p in t.ask(host, "structures pavers 60")["pavers"] if p["kind"] == "paver" and p["section"]]
    done = [p for p in pavers if (r := road(host, p["section"]))["ok"] and r["done"]]
    t.say("pavers near: %d, with a finished road: %d; %s" % (len(pavers), len(done), t.ask(host, "structures roads")))
    t.need(done, "no finished road here")
    p = done[0]
    i, paver = p["section"], p["id"]
    t.say("road %d of paver %d, %.0f m away at %.0f %.0f %.0f" % (i, paver, p["m"], p["x"], p["y"], p["z"]))
    t.expect(all(t.together(lambda g: t.play.teleport(g, p["x"] + 4 + 3 * t.games.index(g), p["y"] + 4, p["z"])).values()), "not everybody got to the paver")
    time.sleep(3)
    alike = lambda f, s=25: everywhere(t, lambda g: f(road(g, i)), s)
    table = lambda: t.say({g: {k: v for k, v in road(g, i).items() if k != "ok"} for g in t.games}, {g: shown(t, g, paver) for g in t.games})
    table()
    t.shot("before")

    # ---- wear and repair
    road(host, i, "wear", "45")
    want = road(host, i)["condition"]
    t.expect(alike(lambda r: abs(r["condition"] - want) < 2), "the host's worn road is not worn everywhere")
    table()
    road(guest, i, "mend", "20")
    t.expect(alike(lambda r: abs(r["condition"] - want - 20) < 2), "what a guest mended by 20 is not mended everywhere")
    table()
    t.ask(guest, "structures repair %d" % paver)              # the game's own repair of an auto-paver
    t.expect(alike(lambda r: r["condition"] > 98), "a guest's repair at the paver did not reach everybody")
    table()

    # ---- gone
    road(host, i, "destroy")
    t.expect(alike(lambda r: not r["done"], 60), "the road is not gone everywhere")
    time.sleep(6)
    table()
    t.expect(alike(lambda r: not r["done"], 1), "the road came back by itself")
    t.expect(everywhere(t, lambda g: shown(t, g, paver) == shown(t, host, paver), 20), "the paver is not the same everywhere")
    t.shot("gone")

    # ---- a guest builds it again
    for _ in range(4):
        if road(guest, i)["done"] or road(guest, i)["building"]:
            break
        t.ask(guest, "structures pay %d 4000 4000 4000 4000 4000 4000" % paver)
        time.sleep(3)
    t.expect(alike(lambda r: r["done"] and r["condition"] > 95, 60), "the road a guest paid for is not finished everywhere")
    time.sleep(6)
    table()
    t.expect(alike(lambda r: r["done"], 1), "it did not stay")
    t.expect(everywhere(t, lambda g: shown(t, g, paver) == shown(t, host, paver), 20), "the paver is not the same everywhere")
    t.shot("again")

    # ---- rails
    rails = {g: dict(t.ask(g, "structures roads")["rail_condition"]) for g in t.games}
    if t.expect(rails[host], "no rails here"):
        rail = max(rails[host], key=rails[host].get)
        road(host, rail, "wear", "40")
        want = road(host, rail)["condition"]
        same = lambda f: everywhere(t, lambda g: f(road(g, rail)["condition"]), 20)
        t.expect(same(lambda c: abs(c - want) < 2), "the host's worn rail is not worn everywhere")
        t.say("rail %d" % rail, {g: road(g, rail)["condition"] for g in t.games})
        road(guest, rail, "mend", "25")
        t.expect(same(lambda c: abs(c - want - 25) < 2), "what a guest mended at the rail did not reach everybody")
        t.say("rail %d" % rail, {g: road(g, rail)["condition"] for g in t.games})
    settled(t, "the roads")
