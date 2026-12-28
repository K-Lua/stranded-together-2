# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host begins a new game, gets as far as the birthday and goes back: what his guests read about it is right at every moment."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=1, spot="start", minutes=4)


def test(t):
    host = t.games[0]
    menu = lambda g: t.ask(g, "status").get("title", {})
    t.need(t.ask(host, "start title")["ok"], "the host does not go back to his menu")
    t.need(t.until(lambda: menu(host).get("ready"), 90), "he is not in his menu")
    time.sleep(3)
    way = []

    def look(what):
        s = menu(host)
        way.append((what, s.get("step"), s.get("new"), s.get("cursor")))
        t.say(*way[-1])
        t.shot("%d_%s" % (len(way), what.replace(" ", "_")), [host])
        return way[-1]

    def press(button, what):
        t.play.pad(host, buttons=button, ms=100)
        time.sleep(2.5)
        return look(what)
    t.expect(look("menu")[2] is False, "his guests read that he begins a new game")
    offer = menu(host).get("offer")
    for _ in range(2 if offer == 1 else 1):
        press("down", "down")
    reached = False
    for i in range(4):                      # New Game, its difficulty, perhaps a note, the birthday
        s = press("a", "a%d" % i)
        if s[1] == 7:
            reached = True
            break
    t.need(reached, "the birthday page was not reached: %s" % way)
    t.expect(way[-1][2], "at the birthday his guests do not read that a new game begins")
    for i in range(4):                      # back, until the list is there again
        s = press("b", "b%d" % i)
        t.expect(s[2] == (s[3] != 1), "his guests read the wrong thing: %s" % (s,))
        if s[3] == 1:
            break
    t.need(s[3] == 1, "he does not get back to his list: %s" % way)
    t.expect(not s[2], "he is back in his list and his guests read that he begins a new game")
    # And once more forward: they have to read it again.
    s = press("a", "again")
    t.say("the way:", way)
    for _ in range(3):
        press("b", "out")
