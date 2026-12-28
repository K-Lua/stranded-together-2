# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A player asks for the world and the host's game cannot make a copy of it, four times: longer and longer pauses, then he gets it. In one game;
what a guest's own game does with a damaged copy is in net_pauses."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *
from net_pauses import gaps, times

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=4, errors_ok=True)       # each failure is an ERROR line, as it should be


def test(t):
    host = t.games[0]
    got = lambda: t.phantoms.all()[0]
    t.ask(host, "log mark-host")
    before = got()["worlds"]
    t.ask(host, "save spoil 4")
    t.need(t.phantoms.ask("world 1 0")["ok"], "he could not ask")
    t.expect(t.until(lambda: got()["worlds"] > before, 120), "he never got the world")
    t.ask(host, "save spoil 0")
    failed, done = times(t, host, "snapshot failed", "mark-host"), times(t, host, "transfer: packed to", "mark-host")
    g = gaps(failed)
    t.say("failed %d times, pauses %s; made %s s after the last; %d KB arrived" % (len(failed), g, [round(x - failed[-1], 1) for x in done[:1]] if failed else "-", got()["world_bytes"] // 1024))
    t.expect(len(failed) == 4 and 1.9 < g[0] < 4 and 3.9 < g[1] < 6 and 7.9 < g[2] < 10, "the pauses are not 2, 4, 8 s: %s" % g)
    t.expect(len(done) == 1 and 15.9 < done[0] - failed[-1] < 20, "the fifth try did not come after 16 s: %s" % done)
    settled(t, "copies that failed", 60)
