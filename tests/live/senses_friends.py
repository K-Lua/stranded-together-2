# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One game and seven friends without one, who do what the host does: all are heard to step, dirty when he is, hit when he is, and move the mouth when they speak."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *
from senses_alone import BLOOD, MUD, counters, senses
from voice import lines_of

NEEDS = dict(games=1, phantoms=7, spot="yard", minutes=4)


def friends(t, g, ids):
    return {o["player"]: o for o in senses(t, g)["others"] if o["player"] in ids}


def gained(t, g, before):
    now = counters(t, g)
    return {k: now[k] - before.get(k, 0) for k in now if now[k] != before.get(k, 0)}


def pace(t, g):
    s = t.ask(g, "status")["game_state"]
    return {k: s.get(k) for k in ("fps", "tick_ms", "tick_max_ms")}


def test(t):
    g, ph = t.games[0], t.phantoms
    t.need(ph and t.until(lambda: len(ph.all()) == NEEDS["phantoms"] and not ph.wrong(), 40), "the friends are not all there")
    ids = {x["id"]: x["n"] for x in ph.all()}
    ph.stand(True)
    t.need(t.until(lambda: len(friends(t, g, ids)) == len(ids), 40), "not all have a body: %s" % sorted(friends(t, g, ids)))
    time.sleep(3)
    t.ask(g, "weather time 12")

    # Steps, with the feature and without: what they cost.
    for name in ("off", "on"):
        senses(t, g, name)
        before = counters(t, g)
        t.play.pad(g, ly=1.0 if name == "off" else -1.0, ms=5000, wait=False)
        time.sleep(4)
        t.say("feature %s: %s" % (name, pace(t, g)))
        t.shot("walk_" + name)
        time.sleep(2.5)
        made = gained(t, g, before)
        t.say("   %s" % made)
    t.expect(made.get("steps", 0) >= 6 * len(ids), "seven friends made %d steps in 5 s" % made.get("steps", 0))
    for i, o in friends(t, g, ids).items():
        t.expect(len(o["steps"]) >= 6, "p%d made only %d steps" % (ids[i], len(o["steps"])))

    for name, kind in (("mud", MUD), ("blood", BLOOD)):
        senses(t, g, "dirt %d 255" % kind)
        t.expect(t.until(lambda: all(o["dirt"][kind] == 255 for o in friends(t, g, ids).values()), 15), "%s: %s" % (name, {i: o["dirt"] for i, o in friends(t, g, ids).items()}))
        time.sleep(0.5)
        t.shot(name)
        senses(t, g, "dirt off")
        t.expect(t.until(lambda: all(o["dirt"][kind] < 100 for o in friends(t, g, ids).values()), 15), "not washed of %s" % name)

    # A real fall of the host: what comes over him is told, and comes over them.
    before = counters(t, g)
    x, y, z = t.play.pos(g)
    t.play.put(g, x, y, z + 7, exact=True)
    time.sleep(1.5)
    t.shot("fall")
    time.sleep(4)
    made = gained(t, g, before)
    t.say("a fall: %s; %s" % (made, [e for e in senses(t, g, "effects")["effects"] if not e["now"]]))
    if made.get("effects_told"):
        t.expect(made.get("effects", 0) > 0, "nothing of it came over the friends")
    heal(t, g)

    # A line of Sam's from everybody: it is known who speaks.
    line = next((x["sentence"] for x, p in lines_of(t, g, ("spoken",), 1, 20) if p), None)
    if t.expect(line, "no line of his"):
        for n in ids.values():
            ph.ask("say %d %s" % (n, line))
        most = 0
        for _ in range(20):
            most = max(most, sum(o["mouth"] for o in friends(t, g, ids).values()))
            time.sleep(0.05)
        t.shot("speaking")
        t.say("%d of %d moved the mouth" % (most, len(ids)))
        t.expect(most >= 1, "nobody moved the mouth")
    ph.stand(False)
    t.say("counters: %s" % counters(t, g))
