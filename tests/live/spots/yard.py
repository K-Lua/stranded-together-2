# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Open ground in front of the terminal of The Metagenomicist: everybody stands side by side, 4 m apart."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import math

from common import *


def make(t):
    line_up(t)
    for i, g in enumerate(t.games):
        t.need(math.dist(t.play.pos(g)[:2], (YARD[0] + 4 * i, YARD[1])) < 6, "%s did not get to the yard: %s" % (g, t.play.pos(g)))
