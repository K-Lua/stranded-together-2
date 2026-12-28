# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Enemies a game makes in the middle of play, without a spawn point's name: everybody has them, whoever's game made them; one that two games made is one."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, uuid

import npcs
from common import *

NEEDS = dict(games=2, spot="yard", minutes=5)
KIND = "mech_dog"


def made(t, g):
    return {m["id"]: m for m in t.ask(g, "enemies made").get("made", [])}


def here(t, g, metres=200):
    return {i: e for i, e in enemies(t, g, metres).items() if e["type"] == KIND and e["defeat"] == -1}


def fell(t, g, key):
    t.ask(g, "enemies kill %s" % key)
    s = down_everywhere(t, key)
    t.say("killed by %s, down everywhere after %s s" % (g, s))
    t.expect(s is not None, "killed by %s and not down everywhere" % g)


def test(t):
    x, y, z = YARD[0], YARD[1] + 25, YARD[2] + 1
    for g in t.games:
        npcs.shield(t, g)
    t.need(all(t.together(lambda g: npcs.ready(t, g, KIND)).values()), "the setup does not load")
    before = {g: set(here(t, g)) for g in t.games}
    try:
        for g in (t.games[0], t.games[-1]):                 # made in one game alone
            t0 = time.time()
            t.need(npcs.spawn(t, g, KIND, str(uuid.uuid4()), x, y, z), "%s could not make one" % g)
            new = lambda o: set(here(t, o)) - before[o]
            ok = everywhere(t, new, 15)
            t.say("made by %s: with everybody after %.1f s" % (g, time.time() - t0), {o: list(made(t, o).values()) for o in t.games})
            t.shot("made_by_" + g)
            if not t.expect(ok, "made by %s, and not in every game" % g):
                continue
            time.sleep(4)
            key = new(t.games[0]).pop()
            each = {o: here(t, o).get(key) for o in t.games}
            t.expect(None not in each.values(), "not the same one in every game: %s" % {o: list(new(o)) for o in t.games})
            t.say({o: e and {k: e.get(k) for k in ("owner", "frozen", "off", "life", "awake")} for o, e in each.items()})
            fell(t, next(o for o in t.games if o != g) if len(t.games) > 1 else g, key)
            t.expect(everywhere(t, lambda o: len(set(made(t, o))) == len(set(made(t, t.games[0]))), 8), "the lists differ")
        # An alarm rings in every game, and each sends its own: that is one.
        n = {g: len(here(t, g)) for g in t.games}
        t.need(all(t.together(lambda g: npcs.spawn(t, g, KIND, str(uuid.uuid4()), x + 6, y, z)).values()), "not made in every game")
        time.sleep(12)
        after = {g: len(here(t, g)) for g in t.games}
        t.say("made in every game: standing before %s, after %s; twins %s" % (n, after, t.ask(t.games[0], "status")["features"]["enemies"]["counters"].get("made_twins")))
        t.shot("twins")
        t.expect(all(after[g] == n[g] + 1 for g in t.games), "one alarm, and there are two of it")
        both = set.intersection(*[set(here(t, g)) for g in t.games])
        if t.expect(both, "two games made it, and it has two names"):
            fell(t, t.games[-1], both.pop())
        settled(t, "enemies made in play")
    finally:
        for g in t.games:
            npcs.shield(t, g, False)
