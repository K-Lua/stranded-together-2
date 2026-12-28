# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The coffin board on the host's line: it goes with him, and a friend who asks for it gets it only when he has let go. The friend is a player without a game."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *
from carts import grips, pulls

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=3)


def test(t):
    host, ph = t.games[0], t.phantoms
    t.need(t.until(lambda: ph.all() and not ph.wrong(), 40), "the friend is not there")
    me = ph.all()[0]["id"]

    # The coffin board: attached to the host it is his, though nobody drives it. Once he has let go a friend may have it.
    t.play.teleport(host, YARD[0] + 4, YARD[1] + 12, YARD[2])
    time.sleep(1.5)
    board = t.need(spawn(t, host, "coffin", 3), "no coffin board")
    at = lambda: (lambda v: (v["x"], v["y"], v["z"]))(t.play.vehicle(host, board, 200))
    owner = lambda: rows(t, host)[board]["owner"]
    p = at()
    t.play.put(host, p[0] - 1.4, p[1], p[2] + 0.3, 0.0)
    t.expect(grips(t, host, "x", 1300, True), "the host does not get hold of the coffin board")
    own = lambda: t.ask(host, "vehicles state").get("pulls") or {}
    t.expect(t.until(lambda: own().get("key") == board, 5), "the mod does not know that he pulls it: %s" % own())
    t.say("his line: %s" % [(c["type"], c["dist"], c["mine"]) for c in t.ask(host, "cargo carriers 12")["carriers"] if c["type"] == 4])
    t.expect(ph.ask("seat 1 " + board)["ok"], "the friend cannot ask for the board")
    t.play.pad(host, 0, 1, 2500)
    t.shot("board_pulled")
    t.expect(owner() == t.ask(host, "status")["self"] and pulls(t, host), "the friend got the board the host pulls: owner %s" % owner())
    t.expect(math.dist(p, at()) > 3, "the board went %.1f m only" % math.dist(p, at()))
    t.expect(grips(t, host, "x", 1300, False), "the host does not let go of the coffin board")
    t.expect(t.until(lambda: not own(), 5), "the mod still takes it for his: %s" % own())
    ph.ask("left 1 " + board)
    t.expect(t.until(lambda: ph.ask("seat 1 " + board) and time.sleep(0.5) or owner() == me, 10), "the friend does not get the free board: owner %s" % owner())
    ph.ask("left 1 " + board)
    settled(t, "the board")
