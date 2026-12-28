# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""In the yard: a truck a few metres north of the host, nobody in it; the guests stand well to the west."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import math, time

from common import *

FROM = "yard"


def make(t):
    host, x, y = t.games[0], YARD[0] + 4, YARD[1] + 10

    def aside(g):
        if g != host:
            t.play.teleport(g, YARD[0] - 4 * t.games.index(g), YARD[1], YARD[2])
    t.together(aside)
    t.play.teleport(host, x, y, YARD[2])
    t.play.put(host, x, y, YARD[2] + 0.5, math.pi / 2)
    time.sleep(1.5)
    key = spawn(t, host, "truck", 9)
    t.need(key, "there is no new truck in the host's table")
    t.need(everywhere(t, lambda g: rows(t, g).get(key, {}).get("here"), 25), "the truck is not everywhere")
    time.sleep(3)                           # until it stands still
