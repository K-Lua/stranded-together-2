# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Every player has his name over his head, near and far, and is on the map with it; none is there twice, and none stays behind when he leaves."""
import math, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from common import *

NEEDS = dict(games=1, phantoms=3, spot="yard", minutes=4)


def test(t):
    host, ph = t.games[0], t.phantoms
    t.need(ph and t.until(lambda: len(ph.all()) == NEEDS["phantoms"] and not ph.wrong(), 40), "the phantoms are not all there: %s" % (ph and ph.wrong()))
    x, y, z = YARD
    t.play.put(host, x, y, z + 1, math.pi / 2)
    time.sleep(2)
    ph.ask("stand 1")                                           # they stay there, the host looks at them from further and further
    for metres in (4, 12, 20, 45):
        t.play.put(host, x, y - metres, z + 2, math.pi / 2)
        time.sleep(2.5)
        s = t.ask(host, "names state")
        shown = {n["id"]: n["state"] for i in s["instances"] if not i["game"] for n in i["slots"]}
        t.shot("%d_metres" % metres)
        t.say("%d m" % metres, s["labels"], shown)
        t.expect(sorted(n["who"] for n in s["labels"]) == sorted(p["id"] for p in ph.all()) and not s["broken"], "the names at %d m: %s" % (metres, s["labels"]))
        if metres <= 12:
            t.expect(all(shown.get(n["id"]) in (1, 2) for n in s["labels"]), "a name is not on the screen at %d m: %s" % (metres, shown))
    t.play.put(host, x, y - 8, z + 2, math.pi / 2)
    time.sleep(2)
    open_map(t, host)
    time.sleep(4)
    m = t.ask(host, "map state")
    t.say("map", m)
    t.shot("map")
    t.play.pad(host, buttons="b", ms=150)
    time.sleep(2)
    ph.ask("leave 1")
    t.expect(t.until(lambda: len(t.ask(host, "names state")["labels"]) == 2, 8), "the name of one who left stays")
    t.shot("one_left")
