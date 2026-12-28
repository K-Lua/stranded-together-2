# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What a guest earned is still his after a load of the host's world; orders count once; and the host's difficulty reaches him at once."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=5)
ORDER = "0000010100000014"
SHARED = list(range(0x17, 0x1F))                # orders done, by kind: counted in every game


def test(t):
    host, guest = t.games[0], t.games[1]

    def state(g):
        s = t.ask(g, "progress state")
        s["clock"] = s["points"].pop(7)         # the seconds played: the game's own
        return s

    def counters(g):
        return t.ask(g, "status")["features"]["progress"]["counters"]

    def same(what, now, want, host_now):
        for k in EARNED:
            t.expect(now[k] == want[k], "%s: his %s are %s, not %s" % (what, k, now[k], want[k]))
        for k, slack in (("counts", 3), ("sums", 60)):            # steps and seconds go on
            for i, (a, b) in enumerate(zip(now[k], want[k])):
                if k == "counts" and i in SHARED + [0x76]:
                    continue
                t.expect(b <= a <= b + slack, "%s: his %s %d is %s, not %s" % (what, k, i, a, b))
        t.expect([now["counts"][i] for i in SHARED] == [host_now["counts"][i] for i in SHARED], "%s: the orders done differ: %s" % (what, {g: [s["counts"][i] for i in SHARED] for g, s in ((host, host_now), (guest, now))}))

    t.need(t.until(lambda: state(guest).get("own"), 20), "his progress is not looked after: %s" % state(guest))
    t.say("before", {g: {k: state(g)[k] for k in ("points", "active", "skills", "capacity", "training_bytes", "presets", "level", "brutal")} for g in t.games}, counters(guest))

    # An order that somebody ends counts once in every game, whoever's it was.
    before = {g: state(g)["counts"] for g in t.games}
    if t.expect(t.until(lambda: t.ask(guest, "campaign start " + ORDER)["ok"], 20), "the order does not start"):
        t.until(lambda: t.ask(host, "campaign mission " + ORDER)["mission"]["run"] in (20, 90, 100), 20)
        time.sleep(3)
        t.expect(t.until(lambda: t.ask(guest, "campaign success " + ORDER)["ok"], 15), "the order does not end")
        time.sleep(8)
        more = {g: {i: b - a for i, (a, b) in enumerate(zip(before[g], state(g)["counts"])) if a != b} for g in t.games}
        t.say("numbers that one order moved", more)
        t.expect([more[host].get(i, 0) for i in SHARED] == [more[guest].get(i, 0) for i in SHARED], "the order does not count alike")

    changed = earn(t, guest)
    t.shot("earned", [guest])
    time.sleep(2)
    own = state(guest)
    for k in changed:
        t.expect(own[k] != state(host)[k], "host and guest have the same %s: nothing would be proven" % k)
    was = state(host)
    time.sleep(12)                              # until it is in a file

    save_and_load(t)
    t.expect(t.until(lambda: state(guest)["own"], 20), "his own is not back")
    now = {g: state(g) for g in t.games}
    same("after the load", now[guest], own, now[host])
    for k in EARNED:
        t.expect(now[host][k] == was[k], "the host's %s changed: %s, before %s" % (k, now[host][k], was[k]))
    t.say("after the load", {k: now[guest][k] for k in ("points", "active", "capacity")}, counters(guest))
    t.shot("after_load")

    # How hard it is: the host's word, at once, and only his.
    first = state(host)
    for number, brutal in ((1, 0), (3, 1), (3, 0), (first["level"], int(first["brutal"]))):
        t.ask(host, "progress level %d %d" % (number, brutal))
        took = time.time()
        t.expect(t.until(lambda: (state(guest)["level"], state(guest)["brutal"]) == (number, bool(brutal)), 5), "the difficulty %d/%d does not reach the guest: %s" % (number, brutal, state(guest)["level"]))
        t.say("difficulty %d/%d after %.1f s" % (number, brutal, time.time() - took))
    t.ask(guest, "progress level 0 0")
    t.expect(t.until(lambda: state(guest)["level"] == first["level"], 5) and state(host)["level"] == first["level"], "a guest makes it another game")
    t.say("in the end", counters(guest))
    settled(t, "all of it")
