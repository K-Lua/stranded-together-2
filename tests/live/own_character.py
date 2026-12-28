# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Who plays as somebody else is that one again after every moment of darkness, and Sam is whole again when he is chosen: nobody is ever without a body."""
import math, time

from common import *

NEEDS = dict(games=1, spot="yard", minutes=6)


def test(t):
    g = t.games[0]
    me = lambda: t.ask(g, "self state")

    def is_there(what, seconds=25):
        ok = t.until(lambda: me()["shown"] and me()["sam_hidden"], seconds, 0.3)
        t.shot(what)
        t.expect(ok, "%s: the character is not on the player: %s" % (what, me()))

    t.ask(g, "self as tomorrow")
    is_there("start")
    p = t.play.pos(g)
    t.play.put(g, p[0], p[1], p[2] + 60, exact=True)       # a deadly fall
    t.need(t.until(lambda: t.play.state(g)["phase"] == "dead", 20, 0.3), "the player lives after a fall of 60 m")
    t.shot("dead")
    t.expect(t.play.repatriate(g), "the player does not come back")
    is_there("back_from_the_dead")
    save_and_load(t)
    is_there("after_a_load")
    t.ask(g, "self as sam")
    t.expect(t.until(lambda: not me()["shown"] and not me()["sam_hidden"], 10, 0.3), "Sam is still hidden: %s" % me())
    time.sleep(1)
    t.shot("sam")
    t.ask(g, "self as picked")
