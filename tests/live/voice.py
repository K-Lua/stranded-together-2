# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Two games: each hears the other's Sam from where he stands, and nobody hears who plays Tomorrow. Counted by what Wwise was given and how loud it came out."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=7)
OWN = -2


def voice(t, g, line):
    return t.ask(g, "voice " + line)


def counters(t, g):
    return t.ask(g, "status")["features"]["voice"]["counters"]


def posts(t, g, who):
    return [p for p in voice(t, g, "posts 200").get("posts", []) if p["who"] == who and p["speech"]]


def brief(ps):
    return [(p["sentence"][:8], p["event"], "silent" if p["silent"] else "loud", round(p["loudest"], 4), round(p["mixed"], 4), p["frames"], "%d of %d ms" % (p["ms"], p["length"]), "%.1f m" % p["metres"]) for p in ps]


def lines_of(t, g, kinds=("breath", "spoken"), enough=3, seconds=40):
    """What this player's own Sam says when asked again and again: [(line, its post)]. Whether he speaks, and what, is the game's choice, so the asking
    goes round all situations until `enough` lines were begun and have ended."""
    voice(t, g, "trace on")
    start = voice(t, g, "lines")["now"]
    end, n = time.time() + seconds, 0
    while time.time() < end:
        for k in kinds:
            voice(t, g, "say %s %d" % (k, n))
        n += 1
        time.sleep(1)
        t.until(lambda: all(p["ms"] >= 0 for p in posts(t, g, OWN)), 12)        # he is not interrupted
        said = [x for x in voice(t, g, "lines")["lines"] if x["t"] >= start and x["who"] == OWN and x["started"] and x["sams"]]
        if len(said) >= enough:
            break
    mine = posts(t, g, OWN)
    return [(x, next((p for p in mine if p["sentence"] == x["sentence"] and abs(p["t"] - x["t"]) < 1500), None)) for x in said]


def became(t, g, who):
    t.ask(g, "self as " + who)
    t.expect(t.until(lambda: voice(t, g, "state")["silent"] == who.startswith("tomorrow"), 20), "%s is not %s for the voice" % (g, who))
    time.sleep(3)


def check_own(t, what, g, said, silent):
    """Heard, or silent for as long as the line should run."""
    t.say("%s, %s says: %s" % (what, g, [(x["sentence"][:8], "M" * x["mute"] + "H" * x["hide"] + "T" * x["tell"], brief([p]) if p else "no post") for x, p in said]))
    t.expect(said, "%s: %s says nothing at all" % (what, g))
    for x, p in said:
        if not t.expect(p, "%s: a line of %s has no post" % (what, g)):
            continue
        t.expect(x["mute"] == silent and p["silent"] == silent and (p["loudest"] == 0 and p["mixed"] == 0) == silent and p["frames"] > 8, "%s: %s: a line is %s" % (what, g, brief([p])))
        t.expect(p["ms"] >= 0 and p["ms"] > p["length"] - 400, "%s: %s: a line ends early: %s" % (what, g, brief([p])))


def check_heard(t, what, g, said, silent):
    time.sleep(1.5)
    for w in t.games:
        if w == g:
            continue
        his = posts(t, w, number(t, g))
        t.say("   %s hears of him: %s" % (w, brief(his)))
        for x, p in said:
            n = [q for q in his if q["sentence"] == x["sentence"]]
            if silent:
                t.expect(not n, "%s: %s hears %s" % (what, w, g))
            else:
                t.expect(n and all(q["loudest"] > 0 for q in n) and len(n) == sum(y["sentence"] == x["sentence"] for y, _ in said), "%s: %s does not hear %s once: %s" % (what, w, g, brief(n)))


def test(t):
    host, guest = t.games[0], t.games[1]
    line_up(t)
    time.sleep(3)
    for g in t.games:
        t.need(voice(t, g, "state")["lines"] > 1000, "%s: the voice is not ready" % g)
        t.need(voice(t, g, "state")["friends"], "%s: friends are not heard: [voice] friends=1 is missing in st2.ini" % g)

    def one(what, g, silent):
        for w in t.games:
            voice(t, w, "trace on")
        said = lines_of(t, g)
        check_own(t, what, g, said, silent)
        check_heard(t, what, g, said, silent)

    # As 0.4.0 was: nobody hears the other.
    for g in t.games:
        voice(t, g, "off")
    for g, w in ((host, guest), (guest, host)):
        for x in t.games:
            voice(t, x, "trace on")
        lines_of(t, g)
        t.expect(not posts(t, w, number(t, g)), "before: %s heard %s" % (w, g))
    for g in t.games:
        voice(t, g, "on")

    for g in t.games:
        one("both Sam", g, False)
    for g, w in ((guest, host), (host, guest)):
        became(t, g, "tomorrow")
        one("one Tomorrow", g, True)
        one("one Tomorrow", w, False)
        became(t, g, "sam")
    became(t, guest, "tomorrow")
    save_and_load(t)
    line_up(t)
    time.sleep(3)
    one("after a load", guest, True)
    one("after a load", host, False)
    for g in t.games:
        voice(t, g, "trace off")
        t.say("%s: %s" % (g, counters(t, g)))
        t.ask(g, "self as picked")
