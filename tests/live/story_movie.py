# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A scene with a full-screen movie in it, inside the running game: the host's game plays it, and it is shared as a scene until it is over."""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=5)
GROUP = "10f5b69a63d6433c914df6ae6ac4c543"               # the group of the game's data with the scene of sq02_005000
ACTOR = "352fd597c5e3415a88d1240459816dad"               # what carries its network, which begins by itself
NET, NODE = "ba92f1b5405b41a59a5dc007f1672d81", "a718d9633cac481986dd7377dc6b8740"


def test(t):
    g = t.games[0]
    line_up(t)
    scene = lambda: t.ask(g, "campaign")["scene"]
    r = t.ask(g, "campaign bring " + GROUP)
    t.need(r["ok"], "the scene's data does not come: %s" % r)
    t.need(t.until(lambda: t.ask(g, "campaign bring %s %s" % (GROUP, ACTOR))["ok"], 30), "the scene's actor is not loaded")
    since = time.time()
    here = lambda: [s for s in t.ask(g, "campaign scenes")["scenes"] if s["net"] == NET]
    t.need(t.until(here, 30), "the scene is not there")
    t.say("the network: %s" % here())
    states, seen, shared, asked = [], False, False, False
    while time.time() - since < 150:
        st, s = t.ask(g, "status")["game_state"], scene()
        what = (st["phase"], tuple(st["bits"]), s["on"], s["me"], s["cutscene"])
        if not states or states[-1][1] != what:
            states.append((round(time.time() - since, 1), what))
            t.say("%5.1f s: %s" % states[-1])
        if "b19" in st["bits"] and not seen:            # the game state Movie (docs/re/missions.md, 6.2)
            seen = True
            time.sleep(2)
            t.shot("movie")
        if not asked and not shared and time.time() - since > 15:
            asked = True
            t.say("it does not begin by itself: %s, %s" % (here(), t.ask(g, "campaign scene %s %s" % (NET, NODE))))
        shared |= any(x["net"] == NET for x in s["all"])
        if shared and not s["all"]:
            break
        time.sleep(0.5)
    t.shot("after")
    t.expect(shared, "it is not shared as a scene")
    t.expect(seen, "no movie was seen")
    t.expect(not scene()["all"], "the scene does not end")
    t.expect(t.until(lambda: t.ask(g, "campaign")["quiet"], 20), "the host's game does not go on")
