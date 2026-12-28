# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The ship lies at the same place in all games, whoever sails it, and after the host's save and load."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=8)


def test(t):
    ship = lambda g: t.ask(g, "ship state")
    lies = lambda: {g: (ship(g)["fact"], ship(g)["lies"]) for g in t.games}
    first = ship(t.games[0])
    t.say(first)
    t.need(first["ship"] and first["lies"] >= 0, "the ship is nowhere")
    t.expect(len(set(lies().values())) == 1, "it lies at different places from the start: %s" % lies())
    home = first["lies"]
    t.expect(first["fact"] == home, "it does not lie where the fact says: %s" % lies())
    here = t.play.state(t.games[0])["area"]
    others = [i for i, p in enumerate(first["places"]) if i != home and p["may"]]
    t.need(others, "it may sail nowhere else")
    others.sort(key=lambda i: first["places"][i]["area"] != here)
    for who, to in ((t.games[1], others[0]), (t.games[0], others[1] if len(others) > 1 else home), (t.games[1], home)):
        r = t.ask(who, "ship sail %d" % to)
        t.expect(r["ok"], "%s cannot sail to %d: %s" % (who, to, r))
        ok = t.until(lambda: all(v == (to, to) for v in lies().values()), 45)
        t.say("%s sails to %d" % (who, to), lies(), [t.play.in_world(g) for g in t.games])
        if t.expect(ok, "%s sailed to %d, and it lies elsewhere: %s" % (who, to, lies())) and first["places"][to]["area"] == here:
            p = first["places"][to]
            t.together(lambda g: t.play.teleport(g, p["x"] + 60 + 5 * t.games.index(g), p["y"] + 60, p["z"] + 5))
            time.sleep(8)
            t.shot("ship_%d" % to)
        time.sleep(2)
    # A place opened by the guest's game is open for all.
    shut = next((i for i, p in enumerate(first["places"]) if not p["may"]), None)
    if shut is not None:
        t.ask(t.games[1], "ship may %d 1" % shut)
        t.expect(everywhere(t, lambda g: ship(g)["places"][shut]["may"], 12), "the place opened by the guest is not open everywhere")
        t.ask(t.games[0], "ship may %d 0" % shut)
        t.expect(everywhere(t, lambda g: not ship(g)["places"][shut]["may"], 12), "the place shut by the host is not shut everywhere")
    t.ask(t.games[1], "ship sail %d" % others[0])
    t.expect(t.until(lambda: all(v == (others[0], others[0]) for v in lies().values()), 45), "the last journey: %s" % lies())
    save_and_load(t)
    t.expect(t.until(lambda: all(v == (others[0], others[0]) for v in lies().values()), 30), "after the host's save and load: %s" % lies())
    t.say("after the load", lies())
    settled(t, "the ship")
