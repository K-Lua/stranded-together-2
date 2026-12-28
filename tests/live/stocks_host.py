# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host's stores against two guests without a game: what a guest does counts once, also when it is said twice, and nobody gets anything twice."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import struct, time

from common import *

NEEDS = dict(games=1, phantoms=2, spot="yard", minutes=5)
STORE = 61 << 56


def test(t):
    host, ph = t.games[0], t.phantoms
    a, b = [x["n"] for x in ph.all()]
    show = lambda i: t.ask(host, "stocks show %d" % i)["n"]
    heard = lambda n, i: list(struct.unpack("<6I", bytes.fromhex(ph.ask("object %d %x" % (n, STORE | i))["data"]) or bytes(24)))
    s = {x["id"]: x["n"] for x in t.ask(host, "stocks state")["stores"]}
    i = next(i for i, n in s.items() if n[1] >= 400 and n[2] >= 100)
    n = list(s[i])
    t.say("store %d" % i, n, "%d stores" % len(s))
    counts = lambda: t.ask(host, "status")["features"]["stocks"]["counters"]

    def says(who, *change):
        t.expect(ph.ask("store %d %x %s" % (who, i, " ".join(str(c) for c in (list(change) + [0] * 6)[:6])))["ok"], "p%d cannot say it" % who)

    def is_now(what):
        ok = t.until(lambda: show(i) == n and heard(a, i) == n and heard(b, i) == n, 8)
        time.sleep(1.5)
        t.expect(ok and show(i) == n, "%s: %s wanted, the host has %s, they heard %s and %s" % (what, n, show(i), heard(a, i), heard(b, i)))
        t.say(what, show(i))
    is_now("from the start")
    says(a, 0, -30, -5)
    n[1] -= 30; n[2] -= 5
    is_now("a guest takes 30 and 5")
    for _ in range(4):
        ph.ask("again %d 0" % a)
    is_now("and says it four times more")
    says(b, 0, 12)
    n[1] += 12
    is_now("another puts 12 in")
    for _ in range(20):
        says(a, 0, -1); says(b, 0, -2)
    t.ask(host, "stocks take %d 0 7" % i)
    n[1] -= 67
    is_now("three take at once")

    # Both take all there is before they hear of each other: what was given out too much is owed.
    have = n[2]
    says(a, 0, 0, -have); says(b, 0, 0, -have)
    n[2] = 0
    is_now("both take all %d" % have)
    says(a, 0, 0, have - 10)
    is_now("%d come back: all owed" % (have - 10))
    t.ask(host, "stocks put %d 0 0 25" % i)
    n[2] = 15
    is_now("25 more, 10 of them owed")

    # Materials paid into a structure, said twice.
    made = t.ask(host, "structures build generator 9").get("id")
    if t.expect(made, "no generator"):
        time.sleep(4)
        was = shown(t, host, made)
        ph.ask("pay %d %x 6 40" % (a, made))
        for _ in range(3):
            ph.ask("again %d 0" % a)
        time.sleep(4)
        t.say("paid 40, said four times", was, shown(t, host, made))
        t.expect(shown(t, host, made)[1][1] == was[1][1] + 40, "40 were paid: %s, before %s" % (shown(t, host, made), was))
    t.say(counts())
    save_and_load(t)
    t.expect(show(i) == n, "after the load: %s, before %s" % (show(i), n))
