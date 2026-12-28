# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A load that nobody puts down: the host walks into deep water, loses his footing and with it his cargo. The friend, a player without a game, knows where every piece drifts and picks one up."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *
from cargo_river import PLAYER, RIVER, apart, heard

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=4)


def test(t):
    host = t.games[0]
    t.need(t.until(lambda: t.phantoms.all() and not t.phantoms.wrong(), 40), "the friend is not there")
    me = t.phantoms.all()[0]["id"]
    self_ = number(t, host)
    t.need(t.play.teleport(host, *RIVER), "the river is not to be reached")
    time.sleep(2)
    load = [k for k in (make(t, host, i) for i in range(6)) if k]
    t.need(len(load) >= 4, "no load")

    loose = lambda: [k for k in load if piece(t, host, k)["where"] == "ground"]
    at = t.play.pos(host)
    for i in range(12):
        t.play.pad(host, 0 if i % 4 < 3 else 1, 1, 2000)
        now = t.play.pos(host)
        t.say("after %d s: %.1f m away, %.1f m lower, %d of %d pieces lost, %s" % (2 * i + 2, math.dist(at[:2], now[:2]), at[2] - now[2], len(loose()), len(load), t.play.state(host)["phase"]))
        if i in (2, 5, 8) or loose():
            t.shot("swept_away")
        if loose():
            break
    fallen = loose()
    if t.expect(fallen, "the water took nothing off his back"):
        off = []
        for _ in range(12):                      # they drift while this is asked: nothing is off for longer than a word on the line takes
            off.append(round(max(apart(t, host, k) for k in fallen), 2))
            time.sleep(0.5)
        t.say("%d pieces adrift, the friend's table off by %s at most" % (len(fallen), off))
        t.expect(sorted(off)[len(off) // 2] < 1, "the friend does not follow what drifts: %s" % off)
        fallen = loose()
        t.expect(t.until(lambda: all(apart(t, host, k) < 0.6 for k in loose()), 90), "where the load came to lie: %s" % [(k, apart(t, host, k)) for k in fallen])
        t.expect(all(heard(t, k)["where"] == PLAYER and heard(t, k)["holder"] == self_ for k in load if piece(t, host, k)["where"] == "player"), "what stayed on his back is not there for the friend")
        t.expect(t.phantoms.ask("take 1 " + fallen[0])["ok"] and held_by(t, fallen[0], me), "the friend cannot pick up a lost piece")
        t.phantoms.ask("drop 1 " + fallen[0])
    t.shot("in_the_end")
    t.need(t.until(lambda: t.play.in_world(host), 60) and t.play.teleport(host, *YARD), "the host does not get out of the river")
    delete(t, [k for k in load if piece(t, host, k)["where"] not in ("gone", "none")])
    settled(t, "the river")
