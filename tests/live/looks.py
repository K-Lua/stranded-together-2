# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The hologram and the music that one player gives a structure are the same for all, also of one built just now, and after the host's load."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=6)


def test(t):
    host, guest = t.games[0], t.games[1]
    state = lambda g: t.ask(g, "looks state")
    alike = lambda s=12: everywhere(t, lambda g: t.ask(g, "looks hash")["hash"] == t.ask(host, "looks hash")["hash"] and not t.ask(g, "looks hash")["unconfirmed"], s)
    show = lambda g, i: t.ask(g, "looks show %d" % i)["looks"]["is"]

    def now(what, i=None):
        t.expect(alike(), "%s: not alike: %s" % (what, {g: [x for x in state(g)["looks"] if x not in state(host)["looks"]][:5] for g in t.games}))
        time.sleep(2)
        t.expect(alike(1), "%s: it did not stay alike" % what)
        t.say(what, {g: show(g, i) for g in t.games} if i else {g: t.ask(g, "looks hash") for g in t.games})

    t.expect(alike(20), "the structures look different from the start")
    now("at the start")
    looks = state(host)["looks"]
    values = {k: sorted({x["is"][k] for x in looks if x["is"][k] is not None}) for k in range(6)}
    t.say("in use", values)
    made = t.need(t.ask(guest, "structures build postbox 9").get("id"), "the guest cannot build")
    t.need(everywhere(t, lambda g: t.ask(g, "looks show %d" % made)["ok"], 30), "his postbox is not everywhere")
    now("a postbox the guest built", made)
    time.sleep(5)
    t.shot("as_built")
    for k in (0, 1):
        v = values[k]
        if not t.expect(len(v) >= 2, "only %d values of kind %d are known" % (len(v), k)):
            continue
        t.ask(guest, "looks set %d %d %d" % (made, k, v[0]))
        now("the guest chose kind %d" % k, made)
        t.expect(show(host, made)[k] == v[0], "the host has %s, chosen was %d" % (show(host, made), v[0]))
        t.ask(host, "looks set %d %d %d" % (made, k, v[1]))
        now("the host chose kind %d" % k, made)
        t.expect(show(guest, made)[k] == v[1], "the guest has %s, chosen was %d" % (show(guest, made), v[1]))
        time.sleep(3)
        t.shot("kind_%d" % k)
        t.together(lambda g: t.ask(g, "looks set %d %d %d" % (made, k, v[t.games.index(g) % 2])))
        now("both chose kind %d at one moment" % k, made)
    want = show(host, made)
    save_and_load(t)
    now("after the host's save and load", made)
    t.expect(show(host, made) == want, "the load changed it: %s, before %s" % (show(host, made), want))
    t.ask(guest, "looks clear %d 0" % made)
    now("the guest took the hologram away", made)
    t.expect(show(host, made)[0] is None, "it is still there")
    time.sleep(2)
    t.shot("no_hologram")
    t.say({g: t.ask(g, "status")["features"]["looks"]["counters"] for g in t.games})
    settled(t, "the looks")
