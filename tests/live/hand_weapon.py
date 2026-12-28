# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What a player holds is what the others see him hold: the weapon the world began with is put away, drawn and put away again, by host and guest."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=4)
HANDS = (27, 28, 29, 57, 58, 59)            # the attachment points of the hands


def own(t, g):
    """{resource: [joint, flags, field]} of the weapons on the player himself."""
    return {(p["resource"][:8], p["field"]): (p.get("joint"), p["flags"], p.get("why", "")) for p in t.ask(g, "gear list")["pieces"]
            if "Weapon" in p.get("type", "") and p["on"] < 0}


def seen(t, g, who):
    """The same as the game g has it on the body of the player `who`."""
    body = next((b for b in t.ask(g, "gear bodies")["bodies"] if b["player"] == who), {"pieces": []})
    return {p["field"]: (p.get("joint"), p.get("flags", ""), p["state"], p.get("why", ""), p.get("off_mm")) for p in body["pieces"] if p["name"] == "item" and not p["on"]}


def in_hand(t, g):
    return sorted(f for (r, f), (joint, flags, why) in own(t, g).items() if joint in HANDS and f)


def hand_seen(t, g, who):
    return sorted(f for f, (joint, flags, state, *_) in seen(t, g, who).items() if joint in HANDS)


def side(t, watcher, g):
    """The watcher stands 3 m in front of the other and looks at him."""
    p = t.play.pos(g)
    t.play.put(watcher, p[0], p[1] + 3, p[2] + 0.5, -math.pi / 2)


def look(t, g, watcher, name):
    me = number(t, g)
    same = t.until(lambda: in_hand(t, g) == hand_seen(t, watcher, me), 6)
    t.say("%s %s: own %s" % (g, name, own(t, g)))
    t.say("   seen by %s: %s" % (watcher, seen(t, watcher, me)))
    t.expect(same, "%s %s: holds %s, seen with %s" % (g, name, in_hand(t, g), hand_seen(t, watcher, me)))
    t.shot("%s_%s" % (g, name))


def test(t):
    for g in t.games:
        w = next(x for x in t.games if x != g)
        side(t, w, g)
        time.sleep(1.5)
        look(t, g, w, "0start")
        for n in range(1, 5):               # a press puts away what is held, or draws the last one
            t.play.pad(g, buttons="right", ms=120)
            time.sleep(2.5)
            look(t, g, w, "%dpress" % n)
