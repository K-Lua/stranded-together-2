# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A player starts his game while the host is in a BT area: he comes into the same fight, with the same boss, and can end it."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npcs
from common import *
from enemies_area import EDGE, active, boss, look

NEEDS = dict(games=2, spot="yard", minutes=8)


def test(t):
    host, last = t.games[0], t.games[-1]
    npcs.shield(t, host)
    try:
        t.need(t.play.run_step({"quit": last}), "%s does not quit" % last)
        t.play.teleport(host, *EDGE)
        t.need(t.ask(host, "enemies boss near").get("ok"), "the area does not start")
        t.need(t.until(lambda: boss(t, host), 30), "no boss with the host")
        t0 = time.time()
        t.need(t.play.run_step({"start": last}), "%s does not start again" % last)
        t.need(t.until(lambda: t.play.state(last)["phase"] == "world", 180), "%s does not come into the world" % last)
        t.say("%s is in the world after %.0f s, the area %s with the host" % (last, time.time() - t0, "goes on" if active(t, host) else "is over"))
        npcs.shield(t, last)                                # his game is a new one
        p, q = t.play.pos(host), t.play.pos(last)
        if math.dist(p[:2], q[:2]) > 60:
            t.play.teleport(last, EDGE[0], EDGE[1] - 4, EDGE[2])
        t.expect(t.until(lambda: active(t, last) and boss(t, last), 45), "%s joined and has no such fight" % last)
        time.sleep(6)
        look(t, "both")
        t.shot("joined")
        a, b = boss(t, host), boss(t, last)
        if t.expect(a and b and a["id"] == b["id"], "not the same boss"):
            t.expect(math.dist([float(a[k]) for k in "xyz"], [float(b[k]) for k in "xyz"]) < 5, "the boss stands elsewhere: %s %s" % (a, b))
            t.ask(last, "enemies kill %s" % b["id"])
            t.expect(down_everywhere(t, b["id"], 500, 10) is not None, "killed by who joined, and not dead everywhere")
        t.expect(everywhere(t, lambda g: not active(t, g), 60), "the area goes on in some game")
        settled(t, "the area with who joined", 60)
    finally:
        for g in t.games:
            npcs.shield(t, g, False)
