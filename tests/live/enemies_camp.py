# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A bandit camp: the same bandits in every game, felled by every player whoever leads them, and one that is led elsewhere turns to the player who comes up to it."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, statistics

from common import *

NEEDS = dict(games=2, spot="camp", minutes=6)


def test(t):
    host, me = t.games[0], {g: number(t, g) for g in t.games}
    t.need(t.until(lambda: all(len(standing(enemies(t, g))) >= 8 for g in t.games), 40), "no bandits awake: %s" % {g: len(enemies(t, g)) for g in t.games})
    time.sleep(3)
    t.expect(same_enemies(t), "the tables differ")
    off = [e["off"] for g in t.games for e in standing(enemies(t, g)).values() if e.get("off") is not None and e["frozen"]]
    if off:
        off.sort()
        t.say("copies: %d, off by median %.2f, worst %.2f m" % (len(off), statistics.median(off), off[-1]))
        t.expect(statistics.median(off) < 0.5, "copies stand elsewhere")
    t.say("states", {g: {k: t.ask(g, "enemies state").get(k) for k in ("here", "mine", "frozen", "foreign", "zombies", "ambiguous", "kinds")} for g in t.games})

    # Every player fells one he leads and one he does not; then one is knocked out by the one and killed by the other.
    used = set()

    def pick(g, own):
        v = [e for i, e in standing(enemies(t, g)).items() if i not in used and (e["owner"] == me[g]) == own]
        v.sort(key=lambda e: -e["dist"])                    # not the near ones: the camp is to stay calm
        return v[0]["id"] if v else None
    for g in t.games:
        for own in (True, False):
            key = pick(g, own)
            if not key:
                t.say("%s: none that he %s" % (g, "leads" if own else "does not lead"))
                continue
            used.add(key)
            t.ask(g, "enemies kill %s" % key)
            s = down_everywhere(t, key)
            t.say("%s kills %s (%s): down everywhere after %s s" % (g, key, "his" if own else "another's", s))
            t.expect(s is not None, "killed by %s, and not down everywhere" % g)
    for a, b in ((t.games[0], t.games[-1]), (t.games[-1], t.games[0])):
        key = pick(a, True) or pick(a, False)
        if not key:
            continue
        used.add(key)
        t.ask(a, "enemies kill %s faint" % key)
        t.expect(down_everywhere(t, key) is not None, "knocked out by %s, and not down everywhere" % a)
        t.ask(b, "enemies kill %s" % key)
        t.expect(everywhere(t, lambda g: (enemies(t, g, 250).get(key) or {"defeat": 0})["defeat"] == 0, 6), "knocked out by %s, killed by %s, and not dead everywhere" % (a, b))
    t.expect(same_enemies(t), "the tables differ after the kills")
    t.shot("camp")

    # One player alone comes up to a bandit whom somebody else's game leads. From then on: whose is he, and when does he hurt the player?
    for g in reversed(t.games):
        others = [o for o in t.games if o != g]
        heal(t, g)
        led = [e for e in standing(enemies(t, g)).values() if e["owner"] != me[g] and e.get("seat", 0) == 0]
        if not led:
            t.say("%s: nobody here is led by another game" % g)
            continue
        e = min(led, key=lambda e: e["dist"])
        fx, fy = math.cos(e["yaw"]), math.sin(e["yaw"])
        t.play.teleport(g, e["x"] + 12 * fx, e["y"] + 12 * fy, e["z"] + 1, math.atan2(-fy, -fx))
        begin, full = time.time(), health(t, g)[0]
        got = hurt = None
        while time.time() - begin < 45 and not (got and hurt):
            now = enemies(t, g).get(e["id"])
            if now and not got and now["owner"] == me[g]:
                got = time.time() - begin
            if not hurt and health(t, g)[0] < full - 1:
                hurt = time.time() - begin
            time.sleep(0.1)
        near = sorted(standing(enemies(t, g, 40)).values(), key=lambda e: e["dist"])
        t.say("%s in front of %s: his after %s s, hurt after %s s; near him %s" % (g, e["id"], got and round(got, 1), hurt and round(hurt, 1), [(round(x["dist"]), x["owner"]) for x in near[:8]]))
        t.expect(got, "%s stands before a bandit of another game and it stays there" % g)
        t.expect(hurt, "%s is not attacked in 45 s" % g)
        t.shot("before_" + g, [g])
        for o in others:                                    # everybody away again, and calm
            t.play.teleport(o, -960, 470, 200)
        if t.play.state(g)["phase"] == "world":
            t.play.teleport(g, -960, 470, 200)
        elif t.play.state(g)["phase"] == "dead":
            t.expect(t.play.repatriate(g), "%s does not come back" % g)
            t.play.teleport(g, -960, 470, 200)
    worst = {g: t.ask(g, "status")["features"]["enemies"]["counters"] for g in t.games}
    t.say("counters", {g: {k: c.get(k) for k in ("frame_us", "handovers", "taken_over", "snapbacks", "placed", "defeat_failed", "nameless", "dup", "hits_lost")} for g, c in worst.items()})
    settled(t, "the camp")
