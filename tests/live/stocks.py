# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The materials in store at facilities and postboxes are one stock for all: whoever puts in or takes out, it counts once, also when it is taken back, done at one moment, or done with a lost line."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=7)


def stores(t, g):
    return {s["id"]: s["n"] for s in t.ask(g, "stocks state")["stores"]}


def test(t):
    host, guest = t.games[0], t.games[1]
    show = lambda g, i: t.ask(g, "stocks show %d" % i)["n"]

    def is_now(i, want, what, seconds=8):
        ok = everywhere(t, lambda g: show(g, i) == want, seconds)
        t.expect(ok, "%s: %s wanted, %s" % (what, want, {g: show(g, i) for g in t.games}))
        time.sleep(2.5)                                 # and it stays so
        t.expect(all(show(g, i) == want for g in t.games), "%s: it did not stay: %s" % (what, {g: show(g, i) for g in t.games}))
        t.say(what, {g: show(g, i) for g in t.games})
    six = lambda **k: " ".join(str(k.get(n, 0)) for n in "abcdef")

    same = lambda: stores(t, host) == stores(t, guest)
    t.expect(t.until(same, 20), "the stores differ from the start: %s" % [(i, n, stores(t, guest).get(i)) for i, n in stores(t, host).items() if stores(t, guest).get(i) != n][:8])
    for g in t.games:
        t.say(g, {k: v for k, v in t.ask(g, "stocks state").items() if k != "stores"})
    s = stores(t, host)
    i = next((i for i, n in s.items() if n[1] >= 400 and n[2] >= 200), None)
    t.need(i, "no store with enough in it: %s" % list(s.items())[:12])
    n = s[i]
    t.say("store %d" % i, n)
    less = lambda n, **k: [v - k.get("abcdef"[j], 0) for j, v in enumerate(n)]

    t.ask(host, "stocks take %d %s" % (i, six(b=30)))
    n = less(n, b=30)
    is_now(i, n, "the host takes 30")
    t.ask(guest, "stocks take %d %s" % (i, six(b=40, c=10)))
    n = less(n, b=40, c=10)
    is_now(i, n, "the guest takes 40 and 10")
    t.together(lambda g: t.ask(g, "stocks take %d %s" % (i, six(b=25))))
    n = less(n, b=50)
    is_now(i, n, "both take 25 at one moment")
    t.together(lambda g: [t.ask(g, "stocks take %d %s" % (i, six(b=1))) for _ in range(20)])
    n = less(n, b=40)
    is_now(i, n, "both take 1, twenty times")
    t.ask(guest, "stocks put %d %s" % (i, six(b=15)))
    n = less(n, b=-15)
    is_now(i, n, "the guest puts 15 in")

    # Taken, and taken back at the terminal: what the other did meanwhile stays.
    for who, other in ((guest, host), (host, guest)):
        t.ask(who, "stocks swap %d %s" % (i, six(b=60)))
        is_now(i, less(n, b=60), "%s takes 60 at the terminal" % who)
        t.ask(other, "stocks take %d %s" % (i, six(b=5)))
        n = less(n, b=5)
        is_now(i, less(n, b=60), "%s takes 5 meanwhile" % other)
        t.ask(who, "stocks swap %d" % i)
        is_now(i, n, "%s takes the 60 back" % who)

    # Two empty it at once: never below nothing.
    j = next((j for j, v in s.items() if j != i and 0 < v[3] < 5000), None)
    if j:
        have = show(host, j)[3]
        got = t.together(lambda g: t.ask(g, "stocks take %d %s" % (j, six(d=have))))
        got = sum(r["was"][3] - r["n"][3] for r in (got.values() if isinstance(got, dict) else got))
        want = show(host, j)
        t.expect(want[3] == 0, "not empty")
        is_now(j, want, "both take all there is, %d of %d were given out" % (got, have))
        # What was given out too much is paid for by the next that comes in.
        t.ask(guest, "stocks put %d %s" % (j, six(d=got - have + 7)))
        want = list(want); want[3] = 7
        is_now(j, want, "%d put in" % (got - have + 7))

    # A postbox the guest builds has a store of its own.
    made = t.ask(guest, "structures build postbox 8").get("id")
    if t.expect(made and everywhere(t, lambda g: shown(t, g, made), 30), "his postbox is not everywhere"):
        r = {g: t.ask(g, "stocks show %d" % made) for g in t.games}
        t.say("his postbox", r)
        if all(x["ok"] for x in r.values()):
            t.ask(guest, "stocks put %d %s" % (made, six(b=20)))
            time.sleep(3)
            t.say("20 put in", {g: show(g, made) for g in t.games})
            t.expect(show(host, made) == show(guest, made), "the postbox holds different amounts")

    # Crystals: the host's world has the host's on the guest's Sam. Nobody may pay with them twice.
    mine = lambda g: t.ask(g, "stocks state")["crystals"]
    t.ask(host, "stocks crystals 700")
    t.ask(guest, "stocks crystals 45")
    time.sleep(2)
    own = {g: mine(g) for g in t.games}
    t.say("crystals", own)
    t.expect(own[host] != own[guest], "host and guest carry the same crystals")

    before = {k: v for k, v in stores(t, host).items()}
    save_and_load(t)
    t.expect(t.until(lambda: all(mine(g) == own[g] for g in t.games), 20), "crystals after the load: %s, before %s" % ({g: mine(g) for g in t.games}, own))
    # The host goes back to that save: what was taken out since is in the store again, so the guest does not have it any more.
    store = show(host, i)
    t.ask(guest, "stocks take %d 0 9" % i)
    t.ask(guest, "stocks crystals 60")
    time.sleep(4)
    t.expect(mine(guest) == own[guest] + 60, "the guest did not get 60 crystals: %d" % mine(guest))
    n = {g: t.play.state(g)["serial"] for g in t.games}
    t.need(t.until(lambda: t.ask(host, "save load")["ok"], 20), "the host cannot load")
    t.need(t.until(lambda: all(t.play.state(g)["serial"] > n[g] and t.play.in_world(g) for g in t.games), 150), "not everybody is back after the second load")
    t.expect(t.until(lambda: mine(guest) == own[guest] and show(guest, i) == store, 25), "back at the save: %d crystals, %d wanted, the store %s, %s wanted" % (mine(guest), own[guest], show(guest, i), store))
    t.say("back at the save", {g: (mine(g), show(g, i)) for g in t.games})
    t.expect(t.until(same, 20), "after the load the stores differ")
    after = stores(t, host)
    t.expect(after.get(i) == before[i], "after the host's save and load: %s, before %s" % (after.get(i), before[i]))
    for g in t.games:
        t.say(g, {k: v for k, v in t.ask(g, "stocks state").items() if k != "stores"}, t.ask(g, "status")["features"]["stocks"]["counters"])
    settled(t, "the stores")
