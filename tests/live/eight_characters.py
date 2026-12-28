# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Eight players as eight characters: each is drawn as his own, and the memory of those who are not wanted any more is given back."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=1, phantoms=7, spot="yard", minutes=9)
ROUNDS = (("tomorrow", "fragile", "rainy", "tarman", "die_hardman", "deadman", "heartman"), ("neil", "lucy", "higgs", "doctor", "lockne", "charlie", "president"),
          ("tomorrow_dress", "fragile_coat", "rainy_raincoat", "tarman_jacket", "deadman_coat", "neil_suit", "amelie"))


def test(t):
    import memwatch
    host, ph = t.games[0], t.phantoms
    t.need(ph, "no players without a game")
    t.need(t.until(lambda: len(ph.all()) == NEEDS["phantoms"] and not ph.wrong(), 40), "the phantoms are not all there: %s" % ph.wrong())
    ids = {x["n"]: str(x["id"]) for x in ph.all()}
    t.play.teleport(host, *YARD)
    t.ask(host, "weather time 12")
    drawn = lambda: {p["who"]: p for p in t.ask(host, "players list")["players"]}

    def memory(what):
        s = memwatch.sample(host)
        t.say("memory", what, {k: round(v) for k, v in s.items()})
        return s["private"]

    def all_are(models, what):
        for n, m in zip(ids, models):
            ph.ask("model %d %s" % (n, m))
        t.expect(t.until(lambda: all(drawn()[ids[n]]["model"] == m and drawn()[ids[n]]["body"].startswith("in the world") for n, m in zip(ids, models)), 60, 0.5),
                 "%s: not everybody is drawn as himself: %s" % (what, drawn()))
        time.sleep(3)
        for turn in range(2):               # half of them stand behind the camera
            t.shot("%s_%d" % (what, turn))
            t.play.pad(host, rx=1, ms=1260)

    t.expect(t.until(lambda: len(drawn()) == 7 and all(p["body"].startswith("in the world") for p in drawn().values()), 60, 0.5), "not all seven are drawn: %s" % drawn())
    ph.ask("stand 1")                       # a double takes the character of his number again with each step
    all_are(["sam"] * 7, "all_sam")
    time.sleep(65)                          # whoever was wanted before is given back after a minute
    first = memory("everybody as Sam")
    for k, models in enumerate(ROUNDS):
        all_are(models, "round%d" % (k + 1))
        time.sleep(65)
        memory("round %d" % (k + 1))
    all_are(["sam"] * 7, "all_sam_again")
    time.sleep(65)
    last = memory("everybody as Sam again")
    t.expect(last - first < 300, "%.0f MB more than before 21 other characters were shown" % (last - first))
