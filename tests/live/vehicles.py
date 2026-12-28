# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Everybody rides a bike of his own at the same time, the others see it where he has it, and it parks in one place for all."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, random, time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=4)


def test(t):
    t.together(lambda g: t.play.teleport(g, YARD[0] + 16 * t.games.index(g), YARD[1] - 6 + 30 * (t.games.index(g) % 2), YARD[2]))
    time.sleep(4)                           # what stands there 3 s after a load counts as the save's: a guest tells of it only once it moves
    mine = {}
    for g in t.games:
        key = spawn(t, g, "bike", 6)
        if t.expect(key, "the bike of %s is not in the host's table" % g):
            mine[g] = key
    t.need(mine, "no bike")
    t.expect(everywhere(t, lambda g: all(rows(t, g).get(k, {}).get("here") for k in mine.values()), 25), "a bike is missing somewhere")
    on = {g: False for g in mine}

    def get_on(g):
        if g in mine:
            on[g] = t.expect(t.play.get_on(g, mine[g]), "%s cannot get on his bike" % g)
    t.together(get_on)

    def place(g, key):
        x = next((x for x in t.ask(g, "vehicles near 60")["near"] if x.get("key") == key), None)
        return x and (x["x"], x["y"], x["z"])
    off = {g: [] for g in mine}
    way = {g: 0.0 for g in mine}

    def ride(g):
        if not on.get(g):
            return
        r = random.Random(g)
        end = time.time() + 20
        stuck = False
        while time.time() < end:
            p = t.play.pos(g)
            if stuck:
                t.play.pad(g, -.9, 0, 1300, lt=.9)
            else:
                t.play.pad(g, r.uniform(-.5, .5), 0, 1500, rt=.7)
            m = math.dist(p, t.play.pos(g))
            way[g] += m
            stuck = m < 1 and not stuck
            a = place(g, mine[g])
            for o in t.games:
                b = place(o, mine[g])
                if a and b and o != g:
                    off[g].append(math.dist(a, b))
    t.together(ride)
    t.shot("vehicles_ride")
    for g in mine:
        if on[g]:
            s = sorted(off[g])
            t.say("%s rode %d m" % (g, way[g]))
            t.expect(way[g] > 5, "%s did not get anywhere" % g)
            t.expect(len(t.games) == 1 or s and s[len(s) // 2] < 4, "the bike of %s is seen elsewhere: %s" % (g, s[len(s) // 2:][:1]))

    def get_off(g):
        if on.get(g):
            t.expect(t.play.get_off(g), "%s cannot get off" % g)
    t.together(get_off)
    time.sleep(3)
    for g, key in mine.items():
        a = place(g, key)
        d = {o: round(math.dist(a, place(o, key)), 1) for o in t.games if a and place(o, key)}
        t.expect(len(d) == len(t.games) and max(d.values()) < 1, "the parked bike of %s stands elsewhere: %s" % (g, d))
    for g, key in mine.items():
        t.expect(t.ask(t.games[0], "vehicles remove " + key)["ok"], "the bike of %s cannot be taken away" % g)
    t.expect(everywhere(t, lambda g: all(x["gone"] or not x["here"] for k, x in rows(t, g).items() if k in mine.values()), 25), "a bike taken away is left somewhere")
    settled(t, "the vehicles")
