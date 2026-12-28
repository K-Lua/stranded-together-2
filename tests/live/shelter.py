# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""An animal that one player brings to the shelter, or sets free, is there for everybody, once, also at one moment, at a full shelter and after the host's load."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=5)
MANAGER = 0x14623E5C8


def test(t):
    host, guest = t.games[0], t.games[1]
    state = lambda g: t.ask(g, "shelter state")
    animals = lambda g: {(a["list"], a["species"], a["variant"]): a["n"] for a in state(g)["animals"]}
    alike = lambda s=12: everywhere(t, lambda g: t.ask(g, "shelter hash")["hash"] == t.ask(host, "shelter hash")["hash"] and not t.ask(g, "shelter hash")["unconfirmed"], s)
    total = lambda g: sum(n for (where, _, _), n in animals(g).items() if not where)

    def now(what, **more):
        t.expect(alike(), "%s: not alike: %s" % (what, {g: state(g) for g in t.games}))
        time.sleep(2)
        t.expect(alike(1), "%s: it did not stay alike" % what)
        t.say(what, {g: (total(g), state(g)["ever"]) for g in t.games}, animals(host))

    t.expect(alike(20), "the shelters differ from the start")
    first = state(host)
    t.say("at the start", first, "places alike:", first["places"] == state(guest)["places"])
    t.expect(first["places"] == state(guest)["places"], "the places are in another order")
    before, ever = animals(host), first["ever"]
    kind, other = (0x12, 1), (0x13, 0)
    count = lambda k: animals(host).get((0, *k), 0) - before.get((0, *k), 0)

    t.ask(guest, "shelter bring %d %d" % kind)
    now("a guest brings one")
    t.expect(count(kind) == 1 and state(guest)["ever"] == ever + 1, "it does not count once: %d" % count(kind))
    t.ask(host, "shelter bring %d %d" % other)
    now("the host brings one")
    t.expect(count(other) == 1, "the host's does not count once: %d" % count(other))
    t.together(lambda g: [t.ask(g, "shelter bring %d %d" % kind) for _ in range(3)])
    now("both bring three at one moment")
    t.expect(count(kind) == 7 and state(host)["ever"] == ever + 8, "seven were brought, %d are there, %d ever" % (count(kind), state(host)["ever"] - ever))

    # ---- set free. The game's data has no places for them, so they are only gone.
    t.expect(t.ask(guest, "shelter free %d %d" % kind)["ok"], "the guest cannot set one free")
    now("the guest sets one free")
    t.expect(count(kind) == 6, "one set free: %d" % count(kind))
    t.together(lambda g: t.ask(g, "shelter free %d %d" % kind))
    now("both set one free")
    t.expect(count(kind) == 4, "three set free: %d" % count(kind))

    # ---- full
    room = 50 - total(host)
    for i in range(room + 4):
        t.ask(t.games[i % 2], "shelter bring %d %d" % (0x14 + i % 4, i % 3))
    now("filled by both, %d more than there is room" % (4,))
    t.expect(total(host) == total(guest) == 50, "a full shelter holds %d and %d" % (total(host), total(guest)))

    # ---- what stands there, where the shelter is
    for g in t.games:
        m = t.play._ptr(g, MANAGER)
        spots = struct.unpack("<i", bytes.fromhex(t.ask(g, "read %d 4" % (m + 0x20))["hex"]))[0]
        t.say(g, "places inside the shelter that are loaded here:", spots)
        for i in range(min(spots, 2)):
            at = t.play._ptr(g, t.play._ptr(g, m + 0x28) + 8 * i)
            t.say("place", i, t.ask(g, "read %d 288" % at)["hex"])
    t.shot("full")

    want = {g: state(g) for g in t.games}
    save_and_load(t)
    now("after the host's save and load")
    same = lambda s: {k: s[k] for k in ("animals", "ever", "kinds")}
    t.expect(same(state(host)) == same(want[host]), "the load changed it: %s, before %s" % (state(host), want[host]))
    t.say({g: t.ask(g, "status")["features"]["shelter"]["counters"] for g in t.games})
    settled(t, "the shelter")
