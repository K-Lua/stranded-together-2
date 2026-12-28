# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Two in one truck, once with each of them at the wheel: on with one press, a drive, off when the driver leaves; and a save made with the host as passenger."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, struct, time

from common import *

NEEDS = dict(games=2, spot="truck", minutes=6)
LEFT = 2.1                                  # metres from the truck's middle to somebody who stands at its left door


def ride(t, g):
    return t.ask(g, "vehicles state").get("ride") or {}


def drives(t, g, key):
    return (t.ask(g, "vehicles state").get("seat") or {}).get("key") == key and not ride(t, g).get("passenger")


def at_the_door(t, g, key):
    v = t.play.vehicle(g, key, 200)
    b = bytes.fromhex(t.ask(g, "read %s 64" % hex(int(v["at"], 16) + 0xE8))["hex"])
    p, r = struct.unpack("3d", b[:24]), struct.unpack("9f", b[24:60])
    x, y, z = (p[i] - LEFT * r[i] + r[3 + i] for i in range(3))
    t.play.put(g, x, y, z + 0.5, math.atan2(r[1], r[0]))
    time.sleep(2.4)                         # a press right after the jump is lost


def gets_beside(t, g, key):
    at_the_door(t, g, key)
    t.play.pad(g, buttons="x", ms=200)
    return bool(t.until(lambda: ride(t, g).get("passenger") and ride(t, g)["beside"] < -0.79, 8))


def off(t, g):
    return not t.play.seated(g) or t.play.get_off(g)


def test(t):
    host = t.games[0]
    truck = t.until(lambda: next((k for k, r in rows(t, host).items() if r["kind"] == "truck" and r["here"] and t.play.vehicle(host, k, 60)), None), 5)
    t.need(truck, "no truck near the host")
    for driver, other in ((t.games[1], host), (host, t.games[1])):
        t.need(t.play.get_on(driver, truck) and drives(t, driver, truck), "%s is not at the wheel" % driver)
        time.sleep(2)
        t.need(gets_beside(t, other, truck), "%s does not get in beside %s" % (other, driver))
        t.expect(everywhere(t, lambda g: rows(t, g)[truck]["rider"] == number(t, other)), "not everybody knows that %s sits there" % other)
        time.sleep(1.5)
        t.shot("ride_%s_%s" % (driver, other))
        for g in t.games:
            t.ask(g, "players seats")       # begins to count
        p = t.play.pos(driver)
        t.play.pad(driver, 0.15, 0, 5000, rt=1.0)
        for g in t.games:
            for s in t.ask(g, "players seats")["seats"]:
                t.say("%s: a friend in his seat, %d frames, off by %.1f mm on the average, %.1f at most; before he is put right %.0f" % (g, s["frames"], s["mean_mm"], s["most_mm"], s["before_mean_mm"]))
        t.play.pad(driver, 0, 0, 2500, lt=1.0)
        t.expect(math.dist(p, t.play.pos(driver)) > 5, "the truck did not go")
        t.expect(ride(t, other).get("passenger"), "%s was lost on the way" % other)
        if other == host:                   # his own save must not put him at the wheel
            save_and_load(t)
            t.expect(not t.play.seated(host), "the host sits in the truck after the load")
            t.expect(everywhere(t, lambda g: rows(t, g).get(truck, {}).get("here"), 25), "the truck is not everywhere after the load")
            a, v = t.play.pos(host), t.play.vehicle(host, truck, 30)
            m = math.dist(a[:2], (v["x"], v["y"])) if v else 0
            t.expect(1.5 < m < 5, "the host is not beside the truck: %s, %s" % (a, v))      # on a slope one of them comes to rest lower down
            t.shot("ride_loaded")
        else:
            t.play.pad(driver, buttons="x", ms=900)
            t.expect(t.until(lambda: not t.play.seated(other), 12), "%s sits on without a driver" % other)
        t.need(all(off(t, g) for g in t.games), "somebody does not get off")
        time.sleep(2)
