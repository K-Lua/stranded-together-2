# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A friend can be liked with the game's own button, he hears of it, and nothing of it counts for a porter grade."""
import math, struct, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=5)
LIKES = 0x14623F9B8


def sums(t, g):
    """What the game counts of likes: received, given, and by kind."""
    b = bytes.fromhex(t.ask(g, "read %d 464" % (t.play._ptr(g, LIKES) + 0x20))["hex"])
    return {0x20 + 8 * i: v for i, v in enumerate(struct.unpack("<58q", b)) if v}


def more(now, before):
    return {hex(k): now.get(k, 0) - before.get(k, 0) for k in now.keys() | before.keys() if now.get(k, 0) != before.get(k, 0)}


def test(t):
    host, ph = t.games[0], t.phantoms
    t.need(ph and t.until(lambda: len(ph.all()) == 1 and not ph.wrong(), 40), "the phantom is not there: %s" % (ph and ph.wrong()))
    him = ph.all()[0]["id"]
    x, y, z = YARD
    t.play.put(host, x, y, z + 1, math.pi / 2)
    time.sleep(2)
    ph.ask("stand 1")
    a = 0.9
    t.play.put(host, x + 2.5 * math.cos(a), y + 2.5 * math.sin(a) - 3, z + 1, math.pi / 2)       # he stands three metres ahead
    time.sleep(2)
    state = lambda: t.ask(host, "likes state")
    t.need(t.until(lambda: state()["there"], 10), "nobody can be liked: %s" % state())
    t.shot("prompt")
    t.say("before", state())
    start = sums(t, host)
    time.sleep(12)
    t.say("standing there for 12 s, without a like, raised", more(sums(t, host), start))
    given = lambda: state()["given"]
    for button in ("back", "up", "left", "right", "down", "l3", "r3"):       # which one it is, is the pad layout's business
        t.play.pad(host, buttons=button, ms=80)
        if t.until(given, 1.2, 0.2):
            break
        if t.play.state(host)["phase"] != "world" or "PauseMenu" in t.play.state(host)["bits"]:
            t.play.pad(host, buttons="b", ms=100)
    t.need(given(), "no button gives a like: %s" % state())
    t.say("the button is", button)
    for _ in range(4):
        t.play.pad(host, buttons=button, ms=80)
    t.shot("liking")
    time.sleep(1)
    t.say("while", state())
    t.expect(t.until(lambda: ph.all()[0]["likes"][0] > 0, 15, 0.5), "he hears of no like: %s, %s" % (ph.all()[0]["likes"], state()))
    t.say("he heard", ph.all()[0]["likes"], state())
    t.say("one go raised", more(sums(t, host), start))
    for go in (2, 3):                                           # as often as a player could: whoever answers him in the game must not do it every time
        t.need(t.until(lambda: state()["there"], 40, 0.5), "he cannot be liked again: %s" % state())
        time.sleep(1)
        now, heard = sums(t, host), ph.all()[0]["likes"][0]
        for _ in range(4):
            t.play.pad(host, buttons=button, ms=80)
        t.expect(t.until(lambda: ph.all()[0]["likes"][0] > heard, 15, 0.5), "he hears nothing of go %d" % go)
        time.sleep(2)
        t.say("go %d raised" % go, more(sums(t, host), now))
        t.expect(not more(sums(t, host), now), "liking a friend again is counted: %s" % more(sums(t, host), now))
    before = sums(t, host)
    ph.ask("like 1 %x 7 6" % number(t, host))
    t.expect(t.until(lambda: "7 from %d" % him in state()["last"], 5), "a like of his does not come in: %s" % state())
    time.sleep(1)
    t.shot("heard")
    ph.ask("like 1 %x 500 6" % number(t, host))
    time.sleep(1)
    t.expect("7 from" in state()["last"], "likes come in without a pause: %s" % state())
    t.expect(sums(t, host) == before, "the game counts what he heard: %s" % more(sums(t, host), before))
    log = t.play._ptr(host, t.play._ptr(host, 0x14A1DED00) + 0x10)
    t.say("notice", t.ask(host, "read %d 64" % (log + 0x30)))
