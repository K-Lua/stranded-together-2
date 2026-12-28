# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A camp of ghost mechs with the big one: the same in every game, calm and alarmed for all alike, and what was felled lies there for everybody."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npcs
from common import *

NEEDS = dict(games=2, spot="yard", minutes=6)
CAMP, ASLEEP = (1546, 1102, 148), "c8abd344a2d449d28d3cd5d47cc4c96b"
KINDS = ("deng", "mech_soldier")


def bodies(t, g):
    return {b["id"]: b for b in t.ask(g, "enemies bodies 300").get("bodies", []) if b["type"] in KINDS}


def mood(t, g):
    return max((c["phase"] for c in t.ask(g, "enemies camps").get("camps", []) if c["dist"] < 300), default=-1)


def test(t):
    host, last = t.games[0], t.games[-1]
    for g in t.games:
        npcs.shield(t, g)
    try:
        t.together(lambda g: t.play.teleport(g, 1330, 1130 + 4 * t.games.index(g), 150))
        t.ask(host, "campaign fact global %s bool 0" % ASLEEP)
        t.need(everywhere(t, lambda g: len(standing(enemies(t, g, 300), KINDS)) >= 4, 30), "the mechs do not get up: %s" % {g: len(bodies(t, g)) for g in t.games})
        time.sleep(3)
        t.expect(same_enemies(t), "the tables differ")
        t.say("mood while nobody is near", {g: mood(t, g) for g in t.games})
        # One player alone is seen there: the alarm is everybody's.
        t.play.teleport(last, *in_front(min(standing(enemies(t, last, 300), KINDS).values(), key=lambda e: e["dist"]), 15))
        t0 = time.time()
        rang = t.until(lambda: mood(t, last) == 4, 40)
        t.say("%s is noticed after %.1f s" % (last, time.time() - t0) if rang else "nobody notices %s" % last)
        if rang:
            t.expect(everywhere(t, lambda g: mood(t, g) == 4, 5), "an alarm by %s, and not in every game: %s" % (last, {g: mood(t, g) for g in t.games}))
        t.shot("alarm")
        t.say("led by", {i: e["owner"] for i, e in standing(enemies(t, last, 300), KINDS).items()})
        t.play.teleport(host, CAMP[0] - 40, CAMP[1] + 4, CAMP[2] + 1)
        time.sleep(3)
        for kind in KINDS:
            key = next((i for i, e in standing(enemies(t, host, 300), (kind,)).items()), None)
            if not t.expect(key, "no %s stands" % kind):
                continue
            for i, g in enumerate(t.games):                 # everybody looks at it
                t.play.teleport(g, *in_front(enemies(t, g, 300)[key], 12 + 3 * i))
            t.shot(kind)
            t.ask(host, "enemies kill %s" % key)
            t0 = time.time()
            t.expect(down_everywhere(t, key, 400) is not None, "the %s is not down everywhere" % kind)
            was = None
            while time.time() - t0 < 25:
                now = {g: (lambda b: b and (b["flags"], b["awake"], round(b["x"]), round(b["y"]), round(b["z"])))(bodies(t, g).get(key)) for g in t.games}
                if now != was:
                    t.say("%s %.1f s after the kill: %s" % (kind, time.time() - t0, now))
                    was = now
                time.sleep(0.5)
            for g in t.games:                               # and at what is left of it
                b = bodies(t, g).get(key)
                if b:
                    t.play.teleport(g, *seen_from(t, g, b, 9))
            time.sleep(2)
            t.shot(kind + "_dead")
            t.expect(len({bool(b) for b in was.values()}) == 1, "the dead %s lies there in one game and not in the other" % kind)
        settled(t, "the mechs")
    finally:
        t.ask(host, "campaign fact global %s bool 1" % ASLEEP)
        for g in t.games:
            npcs.shield(t, g, False)
