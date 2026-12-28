# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host's side of players without a game: they carry, leave, lose the line and come back, accept an order, pay and drive."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, statistics, time

from common import *

NEEDS = dict(games=1, phantoms=3, spot="yard", minutes=5)


def test(t):
    host = t.games[0]                       # a session of two may run this too: only the host is looked at
    one = [host]
    ph = t.phantoms
    t.need(ph, "no players without a game")
    t.need(t.until(lambda: len(ph.all()) == NEEDS["phantoms"] and not ph.wrong(), 40), "the phantoms are not all there: %s" % ph.wrong())
    ids = {x["n"]: x["id"] for x in ph.all()}
    last = max(ids)
    t.play.teleport(host, *YARD)

    # Cargo: each takes a piece; one puts it down, one leaves with it, one loses the line with it.
    pieces = {}
    for n in ids:
        key = make(t, host, n)
        t.need(key, "the host has no new piece of cargo")
        pieces[n] = key
        t.ask(host, "cargo drop " + key)
    t.expect(everywhere(t, lambda g: all(piece(t, g, k)["here"] == "ground" for k in pieces.values()), 20, one), "the pieces do not lie there")
    time.sleep(2)
    for n, k in pieces.items():
        t.expect(ph.ask("take %d %s" % (n, k))["ok"] and held_by(t, k, ids[n], one), "p%d does not have %s: %s" % (n, k, piece(t, host, k)))
    ph.ask("drop %d %s" % (last, pieces[last]))
    t.expect(everywhere(t, lambda g: piece(t, g, pieces[last])["here"] == "ground", games=one), "what p%d put down does not lie there" % last)
    t.expect(take(t, host, pieces[last]), "the host cannot pick up after p%d" % last)
    ph.ask("leave 1")
    t.expect(everywhere(t, lambda g: piece(t, g, pieces[1])["where"] == "ground", games=one), "p1 left, and what he carried does not lie anywhere")
    ph.ask("crash 2")
    time.sleep(12)
    t.expect(piece(t, host, pieces[2])["where"] == "player", "p2 lost the line, and his cargo with it")
    ph.ask("join 2")
    back = t.until(lambda: next((x for x in ph.all() if x["n"] == 2 and x["synced"]), None), 40)
    if t.expect(back, "p2 is back and has not the whole table"):
        t.expect(back["id"] == ids[2], "p2 is back under another number")
        ph.ask("drop 2 " + pieces[2])
        t.expect(everywhere(t, lambda g: piece(t, g, pieces[2])["where"] == "ground", games=one), "what p2 put down does not lie there")

    # An order: one accepts it, another gives it up.
    def run(m):
        return t.ask(host, "campaign mission " + m).get("mission", {}).get("run")
    for m in t.ask(host, "campaign missions open")["missions"]:
        if m["type"] == 18 and m["run"] == 10 and m["id"] not in RECOVERIES:
            ph.ask("start %d %s" % (last, m["id"]))
            if t.until(lambda: run(m["id"]) == 20, 8):
                ph.ask("cancel 2 " + m["id"])
                t.expect(t.until(lambda: run(m["id"]) not in (20, 90, 100), 12), "order %s, given up by p2, still runs" % m["id"])
                break
    else:
        t.expect(False, "no order could be accepted")

    # A building that two of them pay for at once.
    i = t.ask(host, "structures build generator 9").get("id")
    first = i and t.until(lambda: shown(t, host, i), 25)
    if t.expect(first, "the building for the phantoms is not there"):
        payers = [n for n in ids if n != 1]
        for n in payers:
            ph.ask("pay %d %x 6 %d" % (n, i, 10 + n))
        want = first[1][1] + sum(10 + n for n in payers)
        t.expect(t.until(lambda: shown(t, host, i)[1][1] == want, 12), "the phantoms paid at once, %d wanted: %s" % (want, shown(t, host, i)))
        t.ask(host, "structures remove %d" % i)

    # A bike that one of them drives.
    key = spawn(t, host, "bike", 9)
    if t.expect(key and t.until(lambda: rows(t, host)[key]["here"], 25), "the bike for the phantoms is not there"):
        ph.ask("seat %d %s" % (last, key))
        t.expect(t.until(lambda: rows(t, host)[key]["driver"] == ids[last], 12), "p%d does not drive" % last)
        off, way, was = [], 0.0, None
        for _ in range(16):
            x = rows(t, host)[key]
            off.append(x["off"])
            way += math.dist(was or (x["x"], x["y"]), (x["x"], x["y"]))
            was = (x["x"], x["y"])
            time.sleep(0.4)
        t.expect(way > 10 and statistics.median(off) < 1.5, "the bike p%d drives: moved %.0f m, off %s" % (last, way, off))
        t.shot("phantom_rides", one)
        ph.ask("left %d %s" % (last, key))
        t.expect(t.until(lambda: rows(t, host)[key]["owner"] == 0 and rows(t, host)[key]["off"] < 4.2, 12), "p%d got off, and the bike is not the host's again" % last)
        t.ask(host, "vehicles remove " + key)

    ph.ask("join 1")
    t.expect(t.until(lambda: not ph.wrong(), 40), "not all phantoms are back with the whole table: %s" % ph.wrong())
    delete(t, pieces.values())
    settled(t, "the players without a game")
