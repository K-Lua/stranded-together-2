# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Every kind of weather there is (storms, sand, fire weather) and an earthquake, side by side in two games: the same state, the same strength, the same picture."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import struct, time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=9)
GIMMICKS = 0x14623F9B0


def quake(t, g):
    """(seconds it lasts, seconds it has run) of the earthquake in this game."""
    m = t.play._ptr(g, GIMMICKS)
    return tuple(round(v, 1) for v in struct.unpack("<2f", bytes.fromhex(t.ask(g, "read %d 8" % (m + 0x35C8))["hex"])))


def test(t):
    host, guest = t.games[0], t.games[1]
    region = t.ask(host, "weather state")["region"]

    def here(g):
        s = t.ask(g, "weather state")
        r = next(x for x in t.ask(g, "weather regions")["regions"] if x["i"] == region)
        return {"state": r["state"], "rain": r["rain"], "level": r["level"], "value": s["value_here"], "hash": s["hash"], "error": s["clock_error"]}
    t.expect(everywhere(t, lambda g: here(g)["hash"] == here(host)["hash"], 15), "the weather differs from the start")
    t.ask(host, "weather time 13")
    for kind in range(14):
        r = t.ask(host, "weather set %d" % kind)
        t.expect(r["ok"], "weather %d: %s" % (kind, r))
        same = t.until(lambda: len({(here(g)["state"], here(g)["hash"]) for g in t.games}) == 1, 12)
        time.sleep(9)
        both = {g: here(g) for g in t.games}
        t.say("weather %d" % kind, both)
        t.expect(same and both[host]["state"] == both[guest]["state"], "weather %d is not the same everywhere: %s" % (kind, both))
        t.expect(abs(both[host]["value"] - both[guest]["value"]) < 0.15, "weather %d is stronger in one game: %s" % (kind, both))
        t.shot("weather_%d" % kind)
    t.ask(host, "weather set 0")

    # An earthquake asked for by either: it shakes in both, once.
    for who in (guest, host):
        r = t.ask(who, "weather quake")
        if not t.expect(r["ok"], "no earthquake by %s: %s" % (who, r)):
            break
        t0 = time.time()
        got = t.until(lambda: all(0 < quake(t, g)[1] < quake(t, g)[0] for g in t.games), 8, 0.2)
        both = t.together(lambda g: quake(t, g))
        t.say("earthquake by %s" % who, both, "after %.1f s" % (time.time() - t0))
        t.expect(got and abs(both[host][1] - both[guest][1]) < 1.5, "the earthquake of %s is not in both games: %s" % (who, both))
        t.until(lambda: all(not 0 < quake(t, g)[1] < quake(t, g)[0] for g in t.games), 60, 1)
        time.sleep(3)
        t.say("over", t.together(lambda g: quake(t, g)))
    settled(t, "the weather")
