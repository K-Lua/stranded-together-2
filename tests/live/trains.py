# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The monorail's trains are at the same places in all games: after a while, after the guest's stood still, and beside a player who watches one."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collections, math, time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=7)


def trains(t, g):
    return t.ask(g, "trains state")["trains"]


def apart(t):
    """For each line and direction the metres between the same train in the two games, both read at one moment; or None where the numbers differ."""
    both = t.together(lambda g: trains(t, g))
    out = {}
    lines = [collections.defaultdict(list) for _ in t.games]
    for v, g in zip(lines, t.games):
        for x in both[g]:
            v[x["line"], x["backwards"]].append(x)
    for k in set(lines[0]) | set(lines[1]):
        a, b = lines[0].get(k, []), lines[1].get(k, [])
        out[k] = [round(min(math.dist((x["x"], x["y"], x["z"]), (y["x"], y["y"], y["z"])) for y in b), 1) for x in a] if len(a) == len(b) and b else None
    return out


def test(t):
    host, guest = t.games[0], t.games[1]
    t.need(t.until(lambda: trains(t, host) and trains(t, guest), 30), "no train runs in one of the games")
    for g in t.games:
        s = t.ask(g, "trains state")
        t.say("%s: %d trains, counts: player %s, follows %s" % (g, len(s["trains"]), s["by"], s["follows"]), s["trains"][:12])
    for _ in range(4):
        t.say("metres apart", apart(t))
        time.sleep(5)

    def close():
        a = apart(t)
        return a and all(v is not None and max(v) < 25 for v in a.values())
    t.expect(t.until(close, 90, 3), "the trains are not together: %s" % apart(t))
    t.say("together", apart(t), {g: t.ask(g, "status")["features"]["trains"]["counters"] for g in t.games})

    # Where a player watches: both stand beside the line, and the same train comes by in both pictures.
    pick = max((x for x in trains(t, host) if not x["special"]), key=lambda x: x["speed"], default=None)
    if t.expect(pick, "no train to look at"):
        me = {g: t.games.index(g) for g in t.games}
        t.together(lambda g: t.play.teleport(g, pick["x"] + 25 + 4 * me[g], pick["y"] + 25, pick["z"]))
        time.sleep(6)
        t.say("beside the line", {g: t.play.pos(g) for g in t.games}, apart(t))
        same = lambda g, x: min(trains(t, g), key=lambda y: math.dist((x["x"], x["y"]), (y["x"], y["y"])))

        def near():
            here = t.play.pos(host)
            return min(math.dist(here[:2], (x["x"], x["y"])) for x in trains(t, host)) < 90
        if t.until(near, 100, 0.5):
            here = t.play.pos(host)
            x = min(trains(t, host), key=lambda y: math.dist(here[:2], (y["x"], y["y"])))
            look = math.atan2(x["y"] - here[1], x["x"] - here[0])
            t.together(lambda g: t.play.put(g, here[0] + 3 * me[g], here[1], here[2] + 0.5, look))
            t.shot("train")
            y = same(guest, x)
            t.say("the train they see", x, y)
        t.expect(close(), "beside the line they are not together: %s" % apart(t))
    # The guest's world stands for a while: his trains fall behind and come after.
    t.ask(guest, "trains hold 12")
    time.sleep(14)
    t.say("after the guest's stood for 12 s", apart(t))
    t.expect(t.until(close, 60, 2), "they did not catch up: %s" % apart(t))
    t.say("caught up", apart(t), {g: t.ask(g, "status")["features"]["trains"]["counters"] for g in t.games})
    settled(t, "the trains")
