# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One game and the test body beside Sam on the soft ground of the yard: two lines of footprints behind them with the feature, one without."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *
from senses_alone import counters, in_view, senses, show

NEEDS = dict(games=1, spot="yard", minutes=3)


def test(t):
    g = t.games[0]
    for name, aside in (("off", -4), ("on", 4)):        # each on ground of its own
        t.need(t.play.teleport(g, YARD[0] + aside, YARD[1], YARD[2]), "the yard is not to be reached")
        in_view(t, g)
        senses(t, g, name)
        t.need(show(t, g, "sam", "-2"), "the test body is not there")
        before = counters(t, g).get("steps", 0)
        t.play.pad(g, ly=-1.0, ms=3500)
        time.sleep(1.5)
        t.shot("behind_" + name)
        t.play.pad(g, ry=-1.0, ms=500)                  # from above
        time.sleep(0.5)
        t.shot("above_" + name)
        made = counters(t, g).get("steps", 0) - before
        t.say("%s: %d steps" % (name, made))
        t.expect(made == 0 if name == "off" else made >= 6, "%s: %d steps" % (name, made))
    t.ask(g, "players echo off")
