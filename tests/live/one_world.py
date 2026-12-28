# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What the stores, the crystals and the trains need of the engine, in one game: every call does what it should, and a load has it."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=1, spot="yard", minutes=6)


def stores(t, g):
    s = t.ask(g, "stocks state")
    all = {x["id"]: x["n"] for x in s["stores"]}
    t.expect(300 in all, "the ship has no store")
    t.say({k: v for k, v in s.items() if k != "stores"}, "ship:", all.get(300))
    i = next(i for i, n in all.items() if n[1] >= 400)
    n = all[i]

    def do(what, want):
        r = t.ask(g, what)
        t.expect(r["ok"] and r["n"] == want, "%s: %s wanted, %s" % (what, want, r))
        time.sleep(1.2)
        t.expect(t.ask(g, "stocks show %d" % i)["row"] == want, "%s: the row is not %s" % (what, want))
    b = lambda n, k: [v + (k if j == 1 else 0) for j, v in enumerate(n)]
    do("stocks take %d 0 30" % i, b(n, -30))
    do("stocks put %d 0 10" % i, b(n, -20))
    do("stocks swap %d 0 60" % i, b(n, -80))
    do("stocks take %d 0 5" % i, b(n, -85))
    do("stocks swap %d" % i, b(n, -25))                 # the 5 stay taken
    do("stocks take %d 0 100000" % i, b(n, -n[1]))
    do("stocks put %d 0 33" % i, b(n, 33 - n[1]))
    return i, b(n, 33 - n[1])


def crystals(t, g):
    has = lambda: t.ask(g, "stocks state")["crystals"]
    t.ask(g, "stocks crystals -1000")                   # the save is at the most one can have
    n = has()
    t.ask(g, "stocks crystals 300")
    more = has()
    t.ask(g, "stocks crystals -120")
    less = has()
    t.say("crystals", n, more, less)
    t.expect(more == n + 300 and less == more - 120, "the crystals do not count: %d, %d, %d" % (n, more, less))
    t.ask(g, "stocks crystals -100000")
    t.expect(has() == 0, "not below nothing: %d" % has())
    t.ask(g, "stocks crystals %d" % less)
    return True


def trains(t, g):
    a = t.ask(g, "trains state")
    time.sleep(5)
    b = t.ask(g, "trains state")
    t.say("%d trains" % len(a["trains"]), a["trains"][:3])
    t.expect(a["trains"], "no trains")
    ran = sum(math.dist((x["x"], x["y"]), (y["x"], y["y"])) > 5 for x, y in zip(a["trains"], b["trains"]))
    t.expect(ran, "none of them runs")
    t.say("%d of them ran" % ran)


def test(t):
    g = t.games[0]

    def part(f):
        """One that stumbles does not keep the others from being seen."""
        try:
            return f(t, g)
        except (KeyError, TypeError, ValueError, StopIteration) as e:
            t.expect(False, "%s stopped: %r" % (f.__name__, e))
    store, c, _ = part(stores), part(crystals), part(trains)
    had = t.ask(g, "stocks state")["crystals"]          # he may have picked some up on the way
    save_and_load(t)
    if store:
        t.expect(t.ask(g, "stocks show %d" % store[0])["n"] == store[1], "the store after the load: %s, before %s" % (t.ask(g, "stocks show %d" % store[0]), store[1]))
    if c:
        has = t.ask(g, "stocks state")["crystals"]
        t.expect(has == had, "the crystals after the load: %s, before %d" % (has, had))
