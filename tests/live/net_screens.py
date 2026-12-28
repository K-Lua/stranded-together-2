# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host loads while the guest looks at a page of the ring terminal or is in photo mode: the guest's game shuts it and follows within seconds."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="yard", minutes=9)


def test(t):
    host, guest = t.games[:2]

    def press(b, wait=0.6, ms=120):
        t.play.pad(guest, buttons=b, ms=ms)
        time.sleep(wait)

    def ring(down):
        """A page of the ring terminal: so many below the orders."""
        press("start", 2.5)
        press("left", 1.2)
        for _ in range(down):
            press("down", 0.35)
        press("a", 3)

    screens = [("map", lambda: press("start", 2.5)), ("orders", lambda: ring(0)), ("cargo", lambda: ring(2)), ("system", lambda: ring(8)),
               ("photo", lambda: press("lb+start", 3, 300))]
    n = t.ask(host, "status")["transfer"]["serial"]
    t.need(t.until(lambda: t.ask(host, "save")["ok"], 20) and t.until(lambda: t.ask(host, "status")["transfer"]["serial"] > n, 60), "the host cannot save")
    for name, go in screens:
        take = lambda: t.ask(guest, "status")["transfer"]["take"]
        before = t.play.state(guest)["serial"]
        go()
        t.shot(name, [guest])
        t.need(t.until(lambda: t.ask(host, "save load")["ok"], 20), "the host cannot load")
        t.need(t.until(lambda: take() in ("queued", "loading"), 90, 0.05), "%s: the guest never got the world" % name)
        t0 = time.time()
        t.expect(t.until(lambda: take() == "loading", 10, 0.05), "%s: the load does not begin" % name)
        t.say("%s: the load begins %.1f s after the world is here" % (name, time.time() - t0))
        t.need(t.until(lambda: t.play.state(guest)["serial"] > before and t.play.in_world(guest), 90), "%s: the guest does not come back" % name)
        t.need(t.until(lambda: t.play.in_world(host), 60), "the host does not come back")
        time.sleep(2.5)
        x = t.play.pos(guest)
        t.play.pad(guest, ly=1, ms=1500)          # nothing holds him: no page, no pause
        y = t.play.pos(guest)
        t.expect(abs(x[0] - y[0]) + abs(x[1] - y[1]) > 0.5, "%s: he cannot walk afterwards" % name)
    settled(t, "loads from every screen", 60)
