# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host stands in front of the desk of the terminal of The Metagenomicist, not opened; the guests are outside in the yard."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import math, time

from common import *

FROM = "yard"


def make(t):
    host = t.games[0]
    # In at the door and up to the desk, as longtest's open_terminal does, without pressing the button.
    t.play.put(host, -489, 141, 278, math.atan2(-6.4, -5.9))
    time.sleep(1.2)
    t.play.walk_to(host, -494.0, 135.4, 0.7, 10)
    t.play.walk_to(host, -496.0, 133.1, 0.45, 4)
    p = t.play.pos(host)
    t.play.put(host, *p, math.atan2(TERMINAL[1] - p[1], TERMINAL[0] - p[0]), exact=True)     # exact: not onto the roof
    time.sleep(1)
    t.need(math.dist(t.play.pos(host)[:2], TERMINAL) < 3, "the host is not at the terminal: %s" % t.play.pos(host))
