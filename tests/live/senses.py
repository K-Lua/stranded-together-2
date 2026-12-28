# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Two games: the host sees and hears the guest step, sees his dirt, his hits and his speaking face, and one who comes later sees the dirt too."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *
from senses_alone import BLOOD, MUD, body, counters, senses

NEEDS = dict(games=2, spot="yard", minutes=6)


def near(t, g, who):
    return {x["who"]: x["others"] for x in t.ask(g, "voice posts 1").get("near", [])}.get(who, 0)


def test(t):
    host, guest = t.games[:2]
    me = {g: t.ask(g, "status")["self"] for g in (host, guest)}
    line_up(t)
    for a, b in ((host, guest), (guest, host)):
        t.need(t.until(lambda: body(t, a, me[b]), 30), "%s does not see the other" % a)
    t.shot("start")

    before = {g: counters(t, g) for g in t.games}
    t.ask(host, "voice trace on")
    t.play.pad(guest, ly=1.0, ms=4000, wait=False)
    time.sleep(2.5)
    t.shot("walks", [host])
    time.sleep(3)
    after = counters(t, host)
    steps = after.get("steps", 0) - before[host].get("steps", 0)
    t.expect(4 <= steps <= 20, "the host saw %d steps of the guest in 4 s" % steps)
    t.expect(near(t, host, me[guest]) >= 4, "the host heard %d sounds near the guest" % near(t, host, me[guest]))
    t.say("the guest's steps at the host: %s" % (body(t, host, me[guest]) or {}).get("steps"))
    line_up(t)

    for name, kind in (("mud", MUD), ("blood", BLOOD)):
        senses(t, guest, "dirt %d 255" % kind)
        t.expect(t.until(lambda: (body(t, host, me[guest]) or {"dirt": [0] * 11})["dirt"][kind] == 255, 10), "the host does not see his %s: %s" % (name, body(t, host, me[guest])))
        time.sleep(1)
        t.shot("%s" % name, [host])
        senses(t, guest, "dirt off")
        t.expect(t.until(lambda: (body(t, host, me[guest]) or {"dirt": [255] * 11})["dirt"][kind] < 100, 10), "he is not washed at the host")

    x, y, z = t.play.pos(guest)
    told = counters(t, guest).get("effects_told", 0)
    shown = counters(t, host).get("effects", 0)
    t.play.put(guest, x, y, z + 7, exact=True)
    time.sleep(1.4)
    t.shot("fall", [host])
    time.sleep(2)
    t.say("a fall of the guest: %d effects told, %d shown at the host; %s" % (counters(t, guest).get("effects_told", 0) - told, counters(t, host).get("effects", 0) - shown, senses(t, guest, "effects")["effects"]))
    heal(t, guest)

    t.play.pad(host, rx=1.0, ms=1500)
    for n in range(12):                             # whether he speaks when asked is the game's choice
        t.ask(guest, "voice say spoken %d" % n)
        if t.until(lambda: (body(t, host, me[guest]) or {}).get("mouth"), 2):
            break
    t.expect((body(t, host, me[guest]) or {}).get("mouth"), "the guest's mouth stays shut at the host: %s" % t.ask(host, "voice state").get("speaking"))
    for i in range(6):
        t.shot("speaks_%d" % i, [host])
        time.sleep(0.2)
    settled(t, "steps, dirt and hits")
    for g in t.games:
        t.say("%s: %s" % (g, counters(t, g)))
