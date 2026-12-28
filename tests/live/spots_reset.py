# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A stored spot brings the world back: place, buildings, every game; several times in a row, also from the title, and no save file changes."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hashlib, math, time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=6)


def saves(t):
    """The sums of the hosts' and guests' save files; profile.dat may change."""
    out = {}
    for g in t.games:
        for d, _, files in os.walk(os.path.join(t.play.run_dir(), g)):
            for f in files:
                if (f.endswith(".dat") and f != "profile.dat") or f.startswith("session"):
                    with open(os.path.join(d, f), "rb") as h:
                        out[os.path.relpath(os.path.join(d, f), t.play.run_dir())] = hashlib.md5(h.read()).hexdigest()
    return out


def test(t):
    host = t.games[0]
    transfer = lambda: t.ask(host, "status")["transfer"]
    file = os.path.join(t.play.run_dir(), "spots reset.st2").replace("\\", "/")
    before, home = saves(t), t.play.pos(host)
    n = transfer()["serial"]
    t.need(t.ask(host, "save")["ok"], "the host does not save")
    t.need(t.until(lambda: transfer()["serial"] > n and transfer()["make"] == "idle", 25), "no snapshot: %s" % transfer())
    r = t.ask(host, "save keep " + file)
    t.need(r["ok"] and os.path.exists(file), "it was not kept: %s" % r)

    def back(how, begin):
        serial = {g: t.play.state(g)["serial"] for g in t.games}
        begin()
        t0 = time.time()
        r = {}
        t.need(t.until(lambda: r.update(t.ask(host, "save from " + file)) or r["ok"], 40), "%s: refused: %s" % (how, r))
        t.need(everywhere(t, lambda g: t.play.state(g)["serial"] > serial[g] and t.play.in_world(g), 120), "%s: not all are back: %s" % (how, {g: t.play.state(g) for g in t.games}))
        t.say("%s: all back after %.1f s" % (how, time.time() - t0))
        t.expect(transfer()["spot"] == "played", "%s: the host does not say that he plays a spot: %s" % (how, transfer()))
        for g in t.games:
            t.expect(math.dist(t.play.pos(g)[:2], home[:2]) < (3 if g == host else 8), "%s: %s stands at %s, not at %s" % (how, g, t.play.pos(g), home))

    for i in range(4):
        def change():
            if i % 2 == 0:                  # every second time straight on, with nothing changed
                house = t.ask(host, "structures build postbox 7").get("id")
                t.expect(house and everywhere(t, lambda g: shown(t, g, house), 25), "the building is not everywhere")
                t.play.teleport(host, home[0], home[1] + 45, home[2])
                change.house = house
        change.house = None
        back("time %d" % (i + 1), change)
        if change.house:
            t.expect(everywhere(t, lambda g: shown(t, g, change.house) is None, 20), "time %d: the building is still there" % (i + 1))
        settled(t, "time %d" % (i + 1), 45)
    t.shot("again")

    def title():
        t.ask(host, "start title")
        t.need(t.until(lambda: t.play.state(host)["phase"] == "title", 40), "the host does not get to the title")
        time.sleep(3)
    back("from the title", title)
    settled(t, "the title", 45)
    t.shot("from_title")
    r = t.ask(host, "save from C:/nothing/there.st2")
    t.expect(not r["ok"], "a file that is not there is loaded")
    after = saves(t)
    t.expect(after == before, "save files changed: %s" % sorted(k for k in set(after) | set(before) if after.get(k) != before.get(k)))
    os.remove(file)
