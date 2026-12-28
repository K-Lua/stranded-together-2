# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Near the bandit camp, not inside: on the cliff about 90 m from its middle, where the bandits notice nobody."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import math

from common import *

QUIET = (-960.0, 470.0)                     # docs/re/enemies.md, "How to get to enemies in a test"


def make(t):
    line_up(t, *QUIET, step=(0, 2))
    for i, g in enumerate(t.games):
        t.need(math.dist(t.play.pos(g)[:2], (QUIET[0], QUIET[1] + 2 * i)) < 10, "%s did not get near the camp: %s" % (g, t.play.pos(g)))
