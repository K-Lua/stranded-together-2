# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Everybody is in the world, sees all the others, and the tables of all games are equal."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="start", touches=False, minutes=2)


def test(t):
    t.need(everywhere(t, t.play.in_world, 120), "not everybody is in the world")
    numbers = {g: number(t, g) for g in t.games}
    t.need(len(set(numbers.values())) == len(t.games), "two games have the same player number: %s" % numbers)

    def sees(g):
        s = t.ask(g, "status")
        here = {p["id"] for p in s["players"] if p["state"] == "here"}
        return {n for o, n in numbers.items() if o != g} <= here and s["features"]["players"]["counters"].get("drawn", 0) >= len(t.games) - 1
    t.expect(everywhere(t, sees, 30), "somebody does not see the others: %s" % {g: t.ask(g, "status")["players"] for g in t.games})
    settled(t, "the start", 60)
    t.shot("smoke")
