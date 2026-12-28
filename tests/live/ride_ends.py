# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""How a ride of two ends, once with each of them at the wheel: the passenger gets off at speed, the truck breaks, it drowns, one of them dies, a scene
begins. Whoever sat in it stands on the ground beside it and can walk, nobody is beside the driver in any table, and no engine runs on without a driver."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, struct, time

from common import *

NEEDS = dict(games=2, spot="truck", minutes=14)


def engine(t, g, key):
    v = t.play.vehicle(g, key, 300)
    return v["state"] if v else None


def flags(t, g, key, off, bits):
    at = int(t.play.vehicle(g, key, 300)["at"], 16) + off
    old = int.from_bytes(bytes.fromhex(t.ask(g, "read 0x%x 4" % at)["hex"]), "little")
    t.ask(g, "write 0x%x %s" % (at, (old | bits).to_bytes(4, "little").hex()))


def out(t, key, who, what, seconds=20):
    ok = t.expect(t.until(lambda: not any(t.play.seated(g) for g in who), seconds), "%s: %s" % (what, ", ".join("%s sits on" % g for g in who if t.play.seated(g))))
    t.expect(everywhere(t, lambda g: rows(t, g)[key]["rider"] == -1), "%s: somebody is still beside the driver in a table" % what)
    time.sleep(2)
    for g in who:
        s, v = t.play.state(g), t.play.vehicle(g, key, 300)
        m = math.dist(s["pos"][:2], (v["x"], v["y"])) if v else -1
        t.say("%s: %s is %.1f m from it, %+.1f m high, %s" % (what, g, m, s["pos"][2] - (v["z"] if v else 0), s["phase"]))
        t.expect(s["phase"] == "world" and walks(t, g), "%s: %s does not walk" % (what, g))
    return ok


def test(t):
    host, guest = t.games[:2]
    for driver, rider in ((host, guest), (guest, host)):
        t.say("---- %s drives, %s beside" % (driver, rider))
        truck = the_truck(t)
        both_in(t, truck, driver, rider)
        time.sleep(1)
        # at speed
        t.play.pad(driver, 0.1, 0, 3500, rt=1.0, wait=False)
        time.sleep(2.6)
        v = t.play.vehicle(rider, truck, 300)
        life = health(t, rider)
        t.play.pad(rider, buttons="x", ms=900)
        gone = t.until(lambda: not t.play.seated(rider), 6)
        t.say("got off at %.1f m/s: %s, life %s then %s" % (v["speed"], bool(gone), life, health(t, rider)))
        t.shot("speed_%s" % rider)
        t.play.pad(driver, 0, 0, 2500, lt=1.0)
        out(t, truck, [rider], "off at speed")
        t.expect(drives(t, driver, truck), "the driver lost his seat when %s got off" % rider)
        t.expect(engine(t, driver, truck) == 2 and engine(t, rider, truck) == 2, "the engine does not run on: %s" % {g: engine(t, g, truck) for g in t.games})
        # a new place, level ground, and in again
        t.need(gets_beside(t, rider, truck), "%s does not get in again" % rider)
        # breaks
        t.ask(driver, "write 0x%x 00000000" % (int(t.play.vehicle(driver, truck, 300)["at"], 16) + 0x910))
        out(t, truck, [driver, rider], "broken")
        t.say("engines %s" % {g: engine(t, g, truck) for g in t.games})
        t.expect(everywhere(t, lambda g: engine(t, g, truck) == 5), "the truck is not broken everywhere")
        t.shot("broken_%s" % driver)
        t.ask(host, "vehicles remove " + truck)
        t.expect(everywhere(t, lambda g: not t.play.vehicle(g, truck, 300), 20), "the broken truck is left")
        # drowns
        beside = lambda g, d: t.play.put(g, YARD[0] + 4 + d, YARD[1] + 10, YARD[2] + 0.5, math.pi / 2)
        beside(host, 0); beside(guest, -6)
        time.sleep(2)
        truck = t.need(spawn(t, host, "truck", 9), "no second truck")
        t.need(everywhere(t, lambda g: rows(t, g).get(truck, {}).get("here"), 25), "the second truck is not everywhere")
        time.sleep(3)
        both_in(t, truck, driver, rider)
        flags(t, driver, truck, 0x4F4, 1 << 14)
        out(t, truck, [driver, rider], "drowned")
        t.say("engines %s" % {g: engine(t, g, truck) for g in t.games})
        t.ask(host, "vehicles remove " + truck)
        t.expect(everywhere(t, lambda g: not t.play.vehicle(g, truck, 300), 20), "the drowned truck is left")
        beside(host, 0); beside(guest, -6)
        time.sleep(2)
        truck = t.need(spawn(t, host, "truck", 9), "no third truck")
        t.need(everywhere(t, lambda g: rows(t, g).get(truck, {}).get("here"), 25), "the third truck is not everywhere")
        time.sleep(3)
        # a scene for all
        both_in(t, truck, driver, rider)
        t.ask(host, "campaign scene 00745a3081214157bbc65ee802819b35 fb4e77bb9ccf4d70a8eba1601f3b9433")
        t.say("scene: %s" % t.until(lambda: {g: t.play.state(g)["phase"] for g in t.games} if any(t.play.state(g)["phase"] != "world" for g in t.games) else None, 12))
        time.sleep(4)
        t.shot("scene_%s" % driver)
        t.until(lambda: all(t.play.state(w)["phase"] == "world" or not t.ask(w, "campaign skip") for w in t.games), 60, 1)
        time.sleep(3)
        t.say("after it: %s" % {g: (t.play.state(g)["phase"], t.play.seated(g), ride(t, g).get("passenger"), rows(t, g)[truck]["driver"], rows(t, g)[truck]["rider"], [round(x) for x in t.play.pos(g)]) for g in t.games})
        t.shot("after_scene_%s" % driver)
        for g in (driver, rider):
            t.expect(not t.play.seated(g) or t.play.get_off(g), "%s cannot get off after the scene" % g)
        out(t, truck, [driver, rider], "after the scene")
    settled(t, "all of it")
