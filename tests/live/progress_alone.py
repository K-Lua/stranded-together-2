# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What a guest's load does with his progress, in one game: everything is kept, changed, and put back through the game's own readers; and the game goes on with it, also after a save and a load."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=1, spot="yard", minutes=5)


def test(t):
    g = t.games[0]

    def state():
        s = t.ask(g, "progress state")
        s["clock"] = s["points"].pop(7)         # the seconds played: the game's own
        return s

    def pages(name):
        """The pages of the wrist device, where the grade and the skills are."""
        t.play.pad(g, buttons="start", ms=120)
        time.sleep(2.5)
        for i in range(5):
            t.shot("%s_%d" % (name, i), [g])
            t.play.pad(g, buttons="rb", ms=120)
            time.sleep(1)
        for i in range(3):               # the map shows in no bit of the state
            t.play.pad(g, buttons="b", ms=120)
            time.sleep(1.2)

    def is_as(what, want):
        now = state()
        for k in EARNED:
            t.expect(now[k] == want[k], "%s: %s are %s, not %s" % (what, k, now[k], want[k]))
        t.expect(all(b <= a <= b + 3 for a, b in zip(now["counts"], want["counts"])), "%s: counts" % what)
        t.expect(all(b <= a <= b + 60 for a, b in zip(now["sums"], want["sums"])), "%s: sums" % what)

    first = t.need(state()["ok"], "no state") and state()
    t.say("the clock", first["clock"], "of the game:", struct.unpack("<d", bytes.fromhex(t.ask(g, "read %d 8" % (t.play._ptr(g, 0x14623E338) + 0x160))["hex"]))[0])
    t.say("first", {k: first[k] for k in ("points", "active", "skills", "capacity", "training_bytes", "presets", "level", "brutal")}, first["counts"])
    pages("first")
    changed = earn(t, g)
    earned = state()
    for k in changed:
        t.expect(earned[k] != first[k], "nothing changed in " + k)
    t.ask(g, "progress keep")
    save = t.ask(g, "status")["transfer"]["serial"]
    t.need(t.until(lambda: t.ask(g, "save")["ok"], 20) and t.until(lambda: t.ask(g, "status")["transfer"]["serial"] > save, 60), "no save")
    time.sleep(1)
    is_as("saved", earned)

    # Another one's progress comes over it, and his own goes back.
    earn(t, g)
    other = state()
    t.expect(all(other[k] != earned[k] for k in ("points", "likes", "music")), "the second round changed nothing")
    r = t.ask(g, "progress back")
    t.expect(r["ok"], "the game faults: %s" % r)
    is_as("put back", earned)
    pages("back")

    # What was put back is what the game itself saves and loads.
    save_and_load(t)
    is_as("saved and loaded by the game", earned)
    t.expect(t.ask(g, "progress back")["ok"], "the game faults the second time")
    is_as("put back after a load", earned)
    pages("loaded")
    t.expect(t.play.in_world(g), "not in the world any more")
