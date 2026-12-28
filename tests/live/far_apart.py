# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Six players, each alone at another place of the map, four of them driving: all tables stay equal, and who visits one finds him where he is."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, statistics, time

from common import *

NEEDS = dict(games=2, phantoms=4, spot="yard", minutes=10)


def places(t, g, n, apart=700):
    """Open places far from each other: beside buildings that players' cars reach."""
    out = [YARD]
    for s in t.ask(g, "structures near 6000")["near"]:
        if s["kind"] not in ("postbox", "generator") or s["area"] != t.play.state(g)["area"] or "x" not in s:
            continue
        p = (s["x"] + 9, s["y"] + 9, s["z"] + 1)
        if all(math.dist(p[:2], q[:2]) > apart for q in out):
            out.append(p)
        if len(out) > n:
            break
    return out[1:]


def test(t):
    host, guest = t.games[0], t.games[-1]          # the same game when there is only one
    ph = t.phantoms
    t.need(ph and t.until(lambda: ph.all() and not ph.wrong(), 60), "the phantoms are not all there: %s" % (ph and ph.wrong()))
    ids = {x["n"]: x["id"] for x in ph.all()}
    spots = places(t, host, 7)
    t.need(len(spots) > len(ids), "only %d places" % len(spots))
    cars = {}
    for n, p in zip(ids, spots):                    # the host brings each to his place and gives him a car there
        t.play.teleport(host, *p)
        time.sleep(3)
        key = spawn(t, host, "bike", 7)
        if not t.expect(key and t.until(lambda: rows(t, host)[key]["here"], 25), "no bike at %s" % (p,)):
            continue
        ph.ask("seat %d %s" % (n, key))
        t.expect(t.until(lambda: rows(t, host)[key]["driver"] == ids[n], 12), "p%d does not drive" % n)
        ph.ask("stay %d 1" % n)
        cars[n] = key
    ends = dict(zip(t.games, (spots[len(ids)], YARD)))
    t.together(lambda g: t.play.teleport(g, *ends[g]))
    mine = {g: spawn(t, g, "truck", 9) for g in t.games}
    time.sleep(4)
    t.together(lambda g: mine[g] and t.play.get_on(g, mine[g]))
    t.say("where", {g: [round(v) for v in t.play.pos(g)] for g in t.games}, spots, cars)

    def trip(g):
        for k in range(10):
            t.play.pad(g, lx=0.5 * (-1) ** k, rt=1.0, ms=2500)
            t.play.pad(g, lx=0.5 * (-1) ** k, lt=1.0, ms=2000)
    seen = {g: {n: [] for n in cars} for g in t.games}
    t.together(trip)
    for _ in range(8):
        both = t.together(lambda g: rows(t, g))
        for n, k in cars.items():
            a, b = both[host][k], both[t.games[-1]][k]
            for g in t.games:
                seen[g][n].append((both[g][k]["x"], both[g][k]["y"]))
            t.expect(a["driver"] == b["driver"] == ids[n] and math.dist((a["x"], a["y"]), (b["x"], b["y"])) < 6, "the bike of p%d: %s and %s" % (n, a, b))
        time.sleep(0.6)
    for g in t.games:
        for n, v in seen[g].items():
            way = sum(math.dist(a, b) for a, b in zip(v, v[1:]))
            t.expect(way > 8, "in the table of %s the bike of p%d hardly moves: %.0f m" % (g, n, way))
    t.expect(not ph.wrong(), "the tables of the phantoms differ: %s" % ph.wrong())
    t.together(lambda g: t.play.seated(g) and t.play.get_off(g))

    # Visits to each of them.
    for n, p in list(zip(ids, spots))[:3]:
        if n not in cars:
            continue
        t.play.teleport(guest, p[0], p[1], p[2])
        time.sleep(6)
        off = []
        for _ in range(8):
            off.append(rows(t, guest)[cars[n]]["off"])
            time.sleep(0.4)
        t.say("visit to p%d" % n, off)
        t.expect(rows(t, guest)[cars[n]]["here"] and statistics.median(off) < 2, "the bike of p%d is not where he drives: %s" % (n, off))
        a, x = t.play.pos(guest), rows(t, guest)[cars[n]]
        t.play.put(guest, a[0], a[1], a[2] + 0.3, math.atan2(x["y"] - a[1], x["x"] - a[0]))
        t.shot("visit_%d" % n, [guest])
    for n, k in cars.items():
        ph.ask("left %d %s" % (n, k))
        ph.ask("stay %d 0" % n)
    settled(t, "the time far apart", 40)
    t.expect(t.until(lambda: not ph.wrong(), 30), "the tables of the phantoms differ at the end: %s" % ph.wrong())
