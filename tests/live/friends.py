# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Two real players: each sees at the other's name how he is and what he is doing, and each hears of the other's likes. With players without a game: status.py, likes.py."""
import math, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from common import *

NEEDS = dict(games=2, spot="yard", minutes=5)


def test(t):
    host, guest = t.games
    n = {g: number(t, g) for g in t.games}
    x, y, z = YARD
    t.play.put(host, x, y, z + 1, math.pi / 2)
    t.play.put(guest, x + 1, y + 3, z + 1, -math.pi / 2)            # they look at each other
    time.sleep(3)

    def seen(by, of):
        return next((f for f in t.ask(by, "friends state")["friends"] if f["who"] == n[of]), {"says": "not there", "line": 0, "red": False})

    def says(what, by, of, want, seconds=6):
        ok = t.until(lambda: seen(by, of)["says"] == want, seconds)
        t.shot(what)
        t.expect(ok, "%s: %s reads '%s', not '%s'" % (what, by, seen(by, of)["says"], want))

    for by, of in ((host, guest), (guest, host)):
        says("well_" + of, by, of, "")
        p = t.play._ptr
        entity = p(of, p(of, p(of, p(of, 0x14623DF40) + 0x40)) + 0x48)
        t.ask(of, "write %d %s" % (p(of, entity + 0x56E8) + 0xD8, struct.pack("<f", health(t, of)[1] * 0.5).hex()))
        hurt = t.until(lambda: seen(by, of)["red"] and 0.4 < seen(by, of)["line"] < 0.65, 4)
        t.shot("hurt_" + of)
        t.expect(hurt, "%s does not see that %s is hurt: %s" % (by, of, seen(by, of)))
        heal(t, of)
        t.expect(t.until(lambda: not seen(by, of)["red"], 4), "%s is well again, and %s does not see it: %s" % (of, by, seen(by, of)))
        open_map(t, of)
        says("terminal_" + of, by, of, "Ring Terminal")
        t.play.pad(of, buttons="b", ms=150)
        says("back_" + of, by, of, "")

    for by, of in ((host, guest), (guest, host)):
        state = lambda: t.ask(by, "likes state")
        if not t.expect(t.until(lambda: state()["there"] and state()["who"] == n[of], 10), "%s cannot like %s: %s" % (by, of, state())):
            continue
        t.play.pad(by, buttons="back", ms=80)
        t.shot("liking_" + of)
        t.expect(t.until(lambda: " from %d," % n[by] in t.ask(of, "likes state")["last"], 15, 0.5), "%s hears of no like: %s, %s" % (of, state(), t.ask(of, "likes state")))
        t.shot("liked_" + of)
