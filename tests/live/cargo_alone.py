# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Cargo with one real game and two friends without one: all grab a piece at once, a friend's delivery is undone by an older save, and one saved in its first seconds leaves nothing behind."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=2, spot="yard", minutes=7)


def test(t):
    g = t.games[0]
    order = lambda: t.ask(g, "cargo order " + m)
    row = lambda n, key: t.phantoms.ask("row %d %s" % (n, key))
    transfer = lambda: t.ask(g, "status")["transfer"]
    parked = lambda: {p["local"] for p in t.ask(g, "cargo local 1000000 parked")["pieces"]}

    def save():
        s = transfer()["serial"]
        t.need(t.until(lambda: t.ask(g, "save")["ok"], 20), "the host cannot save")
        return lambda: t.need(t.until(lambda: transfer()["serial"] > s and transfer()["make"] == "idle", 60), "the save does not end")

    def load():
        n = t.play.state(g)["serial"]
        t.need(t.until(lambda: t.ask(g, "save load")["ok"], 20), "the host cannot load")
        t.need(t.until(lambda: t.play.state(g)["serial"] > n and t.play.in_world(g), 150), "the host is not back after the load")
        time.sleep(10)

    # One piece, three hands, ten times.
    key = make(t, g, 0)
    t.need(key, "no new cargo")
    won = []
    for i in range(10):
        t.need(t.ask(g, "cargo drop " + key)["ok"] and on_ground(t, key), "%s does not lie there" % key)
        t.expect(t.until(lambda: all(row(n, key).get("where") == 0 for n in (1, 2)), 5), "the friends do not see it lie")
        asks = [lambda: t.ask(g, "cargo take " + key), lambda: t.phantoms.ask("take 1 " + key), lambda: t.phantoms.ask("take 2 " + key)]
        for f in asks[i % 3:] + asks[:i % 3]:
            f()
        same = lambda: (piece(t, g, key)["where"] == "player" and len({row(n, key).get("holder") for n in (1, 2)} | {piece(t, g, key)["holder"]}) == 1 and
                        (piece(t, g, key)["here"] == "player") == (piece(t, g, key)["holder"] == number(t, g)))
        t.expect(t.until(same, 8), "race %d has no one winner: %s %s %s" % (i, piece(t, g, key), row(1, key), row(2, key)))
        won.append(piece(t, g, key).get("holder"))
        n = won[-1]
        if n != number(t, g):
            t.phantoms.ask("drop %d %s" % (next(k for k in (1, 2) if t.phantoms.ask("status")["phantoms"][k - 1]["id"] == n), key))
            t.expect(on_ground(t, key), "the friend cannot put it down")
    t.say("the races went to %s" % won)
    delete(t, [key])

    # A friend hands in a piece of an order; the host goes back to the save before it.
    m = order_with_cargo(t)
    t.need(m, "no order with pieces of its own")
    had = {p["id"]: p["where"] for p in order()["pieces"]}
    before, piece1, at_first = order()["delivered"], next(iter(had)), parked()
    t.say("order %s, delivered %d: %s, parked %s" % (m, before, had, sorted(at_first)))
    save()()
    t.expect(t.phantoms.ask("hand 1 " + piece1)["ok"] and t.until(lambda: order()["delivered"] == before + 1, 8), "the friend's delivery does not count")
    load()
    t.expect(t.until(lambda: order()["delivered"] == before, 20), "the delivery still counts after the older save: %d" % order()["delivered"])
    t.expect(t.until(lambda: {p["id"]: p["where"] for p in order()["pieces"]} == had, 20), "the order's pieces are not as before: %s" % order()["pieces"])
    t.expect(t.until(lambda: row(1, piece1)["ok"] and row(1, piece1)["where"] != 3, 10), "the friend does not hear that it is there again: %s" % row(1, piece1))

    # And once more, saved while the host's game still holds the piece.
    t.expect(t.phantoms.ask("hand 2 " + piece1)["ok"] and t.until(lambda: order()["delivered"] == before + 1, 8), "the second delivery does not count")
    end = save()
    t.say("parked while it saves: %s" % sorted(parked() - at_first))
    t.expect(parked() - at_first, "the piece was not held any more when the save began: nothing was tested")
    end()
    load()
    t.expect(not parked() - at_first, "the save has kept the piece: %s" % sorted(parked() - at_first))
    p = piece(t, g, piece1)
    t.expect(p["where"] in ("none", "gone"), "the piece is there again although the save is younger than its delivery: %s" % p)
    t.say("in the end: delivered %d, %s" % (order()["delivered"], p))
    t.shot("cargo_alone")
    settled(t, "the cargo")
