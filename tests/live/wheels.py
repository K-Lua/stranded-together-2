# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A friend stands at the wheels of a truck and gets on and off, again and again: his body is solid while he stands and lets everybody through
while he sits, and the game of the one who looks on does not crash. A wheel remembers what it touched (docs/re/world.md, 5.5)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, struct, time

from common import *

NEEDS = dict(games=2, spot="truck", minutes=6)
ROUNDS = 16


def body(t, g):
    """What the other player's body is in this game."""
    return next((p["body"] for p in t.ask(g, "players list")["players"] if p["who"] != "echo" and p["frames"]), "")


def test(t):
    host = t.games[0]
    truck = t.until(lambda: next((k for k, r in rows(t, host).items() if r["kind"] == "truck" and r["here"] and t.play.vehicle(host, k, 60)), None), 5)
    t.need(truck, "no truck near the host")
    good = 0
    for n in range(ROUNDS):
        friend, watcher = (t.games[1], host) if n % 2 else (host, t.games[1])
        side = -1 if n % 4 < 2 else 1
        v = t.play.vehicle(friend, truck, 200)
        b = bytes.fromhex(t.ask(friend, "read %s 64" % hex(int(v["at"], 16) + 0xE8))["hex"])
        p, r = struct.unpack("3d", b[:24]), struct.unpack("9f", b[24:60])

        def stand(g, right, ahead):
            x, y, z = (p[i] + right * r[i] + ahead * r[3 + i] for i in range(3))
            t.play.put(g, x, y, z + 0.5, math.atan2(p[1] - y, p[0] - x))
        stand(watcher, -3.5 * side, 5)
        stand(friend, 1.6 * side, 1.9 if n % 8 < 4 else 1.4)
        t.until(lambda: body(t, watcher).endswith(", solid"), 5, 0.1)
        time.sleep(0.4)
        t.play.pad(friend, buttons="x", ms=200)
        on = t.until(lambda: t.play.seated(friend), 2.5, 0.2) or t.play.get_on(friend, truck)
        through = t.until(lambda: body(t, watcher).endswith(", let through"), 3, 0.1)
        time.sleep(1.8)                     # a press while he still climbs in is lost
        off = t.play.get_off(friend) or t.play.get_off(friend)
        solid = t.until(lambda: body(t, watcher).endswith(", solid"), 8, 0.1)
        good += t.expect(on and through and off and solid, "round %d, %s at the wheels: on %s, through %s, off %s, solid again %s" % (n, friend, bool(on), bool(through), bool(off), bool(solid)))
    t.say("%d of %d rounds" % (good, ROUNDS))
