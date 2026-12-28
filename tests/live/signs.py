# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A sign that one player puts up stands for everybody, any player can take it away, and the host's save keeps it. Nobody's own work is counted wrong."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=6)


def test(t):
    host, guest = t.games[0], t.games[1]
    state = lambda g: t.ask(g, "signs state")
    kinds = lambda g: sorted((x["type"], x["area"], round(x["at"][0]), round(x["at"][1])) for x in state(g)["signs"])
    alike = lambda s=12: everywhere(t, lambda g: kinds(g) == kinds(host) and not state(g)["unconfirmed"], s)

    def now(what, n):
        t.expect(alike(), "%s: not alike: %s" % (what, {g: kinds(g) for g in t.games}))
        time.sleep(3)
        t.expect(alike(1), "%s: it did not stay alike" % what)
        t.say(what, {g: (state(g)["whose"], kinds(g)) for g in t.games})
        t.expect(all(state(g)["n"] == n for g in t.games), "%s: %s signs, not %d" % (what, {g: state(g)["n"] for g in t.games}, n))

    first = state(host)
    n = first["n"]
    counted = {g: state(g)["put_up"] for g in t.games}
    t.say("the level has the types", first["level_types"], "counted before", counted)
    now("at the start", n)
    kind = [k for k in first["level_types"] if k >= 0x29] or [0x29, 0x2A, 0x2B, 0x2C]
    a, b, c = (kind[i % len(kind)] for i in range(3))
    t.ask(guest, "signs put %d 4 -1" % a)
    now("the guest put one up", n + 1)
    time.sleep(2)
    t.shot("by_guest")
    t.ask(host, "signs put %d 4 1.5" % b)
    now("and the host", n + 2)
    t.expect({g: state(g)["put_up"] - counted[g] for g in t.games} == {host: 1, guest: 1}, "counted as their own work: %s, before %s" % ({g: state(g)["put_up"] for g in t.games}, counted))
    time.sleep(2)
    t.shot("both")
    t.together(lambda g: t.ask(g, "signs put %d 7 %d" % (c, 2 * t.games.index(g))))
    now("both put one up at one moment", n + 4)
    before = kinds(host)
    save_and_load(t)
    now("after the host's save and load", n + 4)
    t.expect(kinds(host) == before, "the load changed them: %s, before %s" % (kinds(host), before))
    time.sleep(2)
    t.shot("after_load")
    t.ask(host, "signs take %d" % a)
    now("the host took the guest's away", n + 3)
    t.ask(guest, "signs take %d" % b)
    now("the guest took the host's away", n + 2)
    time.sleep(2)
    t.shot("taken_away")
    t.say({g: t.ask(g, "status")["features"]["signs"]["counters"] for g in t.games})
    settled(t, "the signs")
