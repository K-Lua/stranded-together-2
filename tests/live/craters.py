# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Who joins while a crater is still held closed has it closed, too, with what stands in it; and who joins later has the hole."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=2, spot="start", minutes=10, errors_ok=True)       # a game that is killed says so in the other's log
MIDDLE, OUTSIDE = (-754, 1010, 128), (-690, 960, 143)      # of the crater that `craters make` gives there, 90 m in radius; and beside it


def test(t):
    host, guest = t.games[0], t.games[1]
    crater = lambda g: (lambda s: {"here": [(c["open"], c["angle"], c["dist"]) for c in s["here"] if c["place"] == place and not c["gone"]],
                                   "table": [c["open"] for c in s["table"] if c["place"] == place]})(t.ask(g, "craters state"))

    def again():
        """The guest's game ends like in a power cut, and joins anew."""
        t.need(t.play.run_step({"kill": guest}), "the guest's game was not ended")
        time.sleep(5)
        t.need(t.play.run_step({"start": guest}), "the guest's game did not start")
        t.need(t.until(lambda: t.play.in_world(guest) and t.ask(guest, "status")["players"], 150), "the guest is not back")
        time.sleep(12)

    def go(to, yaw=None):
        t.expect(all(t.together(lambda g: t.play.teleport(g, to[0] + 5 * t.games.index(g), to[1], to[2], yaw)).values()), "not everybody got there")

    go(MIDDLE)
    built = t.ask(host, "structures build generator 7")["id"]
    t.need(everywhere(t, lambda g: shown(t, g, built), 25), "the generator is not everywhere")
    time.sleep(3)
    save_and_load(t)                                    # now the generator is from the save, and the table says nothing about it
    old = t.ask(host, "craters make")
    t.need(old["ok"], "no crater was made: %s" % old)
    place = old["crater"]["place"]
    t.say(old["crater"])
    t.expect(everywhere(t, lambda g: crater(g)["here"], 20), "the crater is not everywhere")
    time.sleep(12)                                      # the host stands in it the whole time
    t.say("held closed", {g: crater(g) for g in t.games})
    t.expect(crater(host)["here"] and not crater(host)["here"][0][0], "the crater opened under the host")
    t.shot("held")

    again()
    t.say("joined while it is closed", {g: crater(g) for g in t.games}, {g: shown(t, g, built) for g in t.games}, {g: t.play.pos(g) for g in t.games})
    t.expect(crater(host)["here"] and not crater(host)["here"][0][0], "it opened meanwhile")
    t.expect(everywhere(t, lambda g: crater(g)["here"] and not crater(g)["here"][0][0], 20), "who joined has it open")
    t.expect(everywhere(t, lambda g: shown(t, g, built), 20), "who joined misses the generator in it")
    t.shot("joined_closed")

    look = math.atan2(MIDDLE[1] - OUTSIDE[1], MIDDLE[0] - OUTSIDE[0])
    go(OUTSIDE, look)
    t.expect(everywhere(t, lambda g: crater(g)["here"] and crater(g)["here"][0][0], 40), "it did not open everywhere when all had left")
    t.expect(everywhere(t, lambda g: not shown(t, g, built) or shown(t, g, built)[2], 30), "the generator still stands somewhere")
    time.sleep(5)
    t.say("open", {g: crater(g) for g in t.games})
    t.shot("open")
    again()
    t.say("joined when it was open", {g: crater(g) for g in t.games}, {g: shown(t, g, built) for g in t.games})
    t.expect(everywhere(t, lambda g: crater(g)["here"] and crater(g)["here"][0][0], 10), "who joined later has no hole")
    t.expect(everywhere(t, lambda g: not shown(t, g, built), 10), "the generator is back")
    t.together(lambda g: t.play.put(g, OUTSIDE[0] + 5 * t.games.index(g), OUTSIDE[1], OUTSIDE[2] + 2, look))
    time.sleep(3)
    t.shot("joined_open")
    settled(t, "the craters")
