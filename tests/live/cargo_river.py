# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Cargo thrown into a river by the host and by a friend: what the friend has heard is held against where the pieces are in the host's game. The friend is a player without a game."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=4)
GROUND, PLAYER, CARRIER, GONE = range(4)         # Where in cargo_rules.hpp
RIVER = (1048, 672, 107.6)                       # as deep as to the chest


def heard(t, key):
    return t.phantoms.ask("row 1 " + key)


def apart(t, host, key):
    """Metres between the piece in the host's game and where the friend's table has it; 0 when neither has it any more."""
    p, r = piece(t, host, key), heard(t, key)
    if p["where"] in ("gone", "none") or not r["ok"]:
        return 0.0 if p["where"] in ("gone", "none") and (not r["ok"] or r["where"] == GONE) else 1e9
    return math.dist(p["pos"], r["pos"]) if p["where"] == p["here"] == "ground" and r["where"] == GROUND else 1e9 if p["where"] == "ground" else 0.0


def throw(t, g, key):
    """With the hand: hold it (or it falls to the ground), swing, let go, swing on."""
    t.play.pad(g, rt=1.0, ms=4000, wait=False)
    time.sleep(0.4)
    if not t.ask(g, "cargo take %s 8" % key)["ok"]:
        return False
    time.sleep(1.5)
    t.play.pad(g, buttons="b", rt=1.0, ms=150)
    t.play.pad(g, buttons="b", ms=200)
    return bool(t.until(lambda: piece(t, g, key)["where"] == "ground", 6, 0.1))


def test(t):
    host = t.games[0]
    t.need(t.until(lambda: t.phantoms.all() and not t.phantoms.wrong(), 40), "the friend is not there")
    me = t.phantoms.all()[0]["id"]

    # The river takes a piece along: both know where it is, at any time, and at last where it stays.
    t.need(t.play.teleport(host, *RIVER), "the river is not to be reached")
    time.sleep(2)
    for who in ("host", "friend"):
        key = make(t, host, 2)
        if not t.expect(key, "no new piece"):
            continue
        if who == "host":
            if not t.expect(throw(t, host, key), "the piece did not leave the hand: %s" % piece(t, host, key)):
                t.ask(host, "cargo drop %s 3" % key)
        else:
            t.ask(host, "cargo drop " + key)
            t.expect(t.until(lambda: piece(t, host, key)["here"] == "ground", 8), "the friend's piece does not lie there")
            t.expect(t.phantoms.ask("take 1 " + key)["ok"] and held_by(t, key, me), "the friend does not have the piece")
            t.expect(t.phantoms.ask("throw 1 " + key)["ok"], "the friend cannot throw")
        off, way, was = [], 0.0, None
        for _ in range(24):
            p = piece(t, host, key)
            if p["where"] == "ground" == p["here"]:
                if was:
                    way += math.dist(was, p["pos"])
                was = p["pos"]
                off.append(round(apart(t, host, key), 2))
            time.sleep(0.5)
            if len(off) == 3:
                t.shot("river_" + who)
        t.say("%s's piece went %.1f m in the water; the friend's table was off by %s" % (who, way, off))
        t.expect(t.until(lambda: apart(t, host, key) < 0.6, 90), "%s's piece in the river: %s, the friend heard %s" % (who, piece(t, host, key), heard(t, key)))
        if piece(t, host, key)["where"] not in ("gone", "none"):
            delete(t, [key])
    settled(t, "the river")
