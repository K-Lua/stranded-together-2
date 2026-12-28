# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The crew of a bandits' truck: in the same vehicle in every game, also the one who has lost his seat in one of them."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npcs
from common import *

NEEDS = dict(games=2, spot="camp", minutes=4)
PLACE, BY_CONTENT = 0x140132740, 0x1401783C0


def crew(t, g):
    return {i: e for i, e in enemies(t, g, 250).items() if e.get("seat", 0) and e["defeat"] == -1}


def test(t):
    host, last = t.games[0], t.games[-1]
    for g in t.games:
        npcs.shield(t, g)
    try:
        t.together(lambda g: t.play.teleport(g, -1040 + 3 * t.games.index(g), 668, 130))
        t.need(everywhere(t, lambda g: len(crew(t, g)) >= 2, 40), "no crew: %s" % {g: len(crew(t, g)) for g in t.games})
        time.sleep(3)
        show = lambda: {g: [(i[-5:], e["owner"], e["seat"], e["sits"], round(e["off"], 2), e["ride_here"]) for i, e in crew(t, g).items()] for g in t.games}
        t.say("the crew: who leads him, 1 rides 2 drives, has a seat, metres off", show())
        t.shot("crew")
        away = {g: [i for i, e in crew(t, g).items() if e["frozen"] and e["seat"] == 1] for g in t.games}
        g = next((g for g in reversed(t.games) if away[g]), None)
        if not t.expect(g, "nobody rides here as a copy"):
            return
        key = away[g][0]
        m = t.play._scratch(g) + 0xA00
        t.ask(g, "write 0x%x %s" % (m, struct.pack("<Q", int(crew(t, g)[key]["cid"], 16)).hex()))
        e = npcs._call(t, g, BY_CONTENT, 0, m)
        t.need(e, "his entity is not found")
        npcs._call(t, g, PLACE, e, e + 0xE8, 0, 0)          # being placed throws him out of his seat
        time.sleep(1)
        t.say("%s has thrown %s out of his seat" % (g, key), show())
        off = []
        for _ in range(20):
            x = crew(t, g).get(key)
            if x:
                off.append(x["off"])
            time.sleep(0.25)
        t.shot("no_seat")
        t.expect(off and sorted(off)[len(off) // 2] < 1, "he is not where his seat is: %s" % off)
        t.expect(not crew(t, g)[key]["sits"], "he sits again: the picture shows nothing new")
        settled(t, "the crew")
    finally:
        for g in t.games:
            npcs.shield(t, g, False)
