# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Two in a truck as one real game sees it, the other two players have none: engine sounds of a friend's truck against those of the own, riding beside him,
off at speed, on the roof, the driver's line cut, a full truck, and a truck that breaks, drowns or loses its driver to death with somebody beside him."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, re, struct, time

from common import *
from ride_ends import engine
from ride_more import POST, die, log_of
from truck_more import on_it, refused
from wheel_contact import PLACE

NEEDS = dict(games=1, phantoms=2, spot="truck", minutes=16)
LAMPS = False                                    # with kShareLamps of vehicle_rules.hpp
FLAT = (YARD[0] - 4.9, YARD[1] + 19.2, YARD[2] + 0.3)
RIVER = (1048, 672, 107.6)                       # as deep as to the chest


def sounds(t, g, during):
    """{event: the game objects that posted it} while during() goes on."""
    n = len(log_of(t, g))
    t.need(t.ask(g, "trace 0x%x 4000" % POST)["ok"], "the sounds cannot be traced")
    during()
    t.ask(g, "untrace 0x%x" % POST)
    out = {}
    for x in log_of(t, g)[n:]:
        m = re.search(r"trace %x #\d+ from \S+: (\S+) (\S+) " % POST, x)
        if m:
            out.setdefault(int(m[1], 16) & 0xFFFFFFFF, set()).add(m[2])
    return out


def going(t, g, key, seconds=1.0):
    """How fast it really goes in this game, whatever its speed field says."""
    a, s = axes(t, g, key)[0], time.time()
    time.sleep(seconds)
    return math.dist(a, axes(t, g, key)[0]) / (time.time() - s)


def place(t, g, key):
    """`on_it` while it goes: between where it was before and after he was asked."""
    (p, r), q, (p2, _) = axes(t, g, key), t.play.pos(g), axes(t, g, key)
    return [sum((q[i] - (p[i] + p2[i]) / 2) * r[3 * k + i] for i in range(3)) for k in range(3)]


def carried(t, g):
    return t.ask(g, "status")["features"]["vehicles"]["counters"].get("carried", 0)


def held_at(t, g, key, where, seconds, done):
    """The truck at that place for so long, whatever the ground or the water does with it."""
    v = int(t.play.vehicle(g, key, 300)["at"], 16)
    r = axes(t, g, key)[1]
    m = t.play._scratch(g) + 0x100
    end = time.time() + seconds
    while time.time() < end and not done():
        t.ask(g, "write 0x%x %s" % (m, (struct.pack("3d9f", *where, *r) + bytes(4)).hex()))
        t.ask(g, "call 0x%x 0x%x 0x%x 0 -1" % (PLACE, v, m))
        time.sleep(0.1)
    return bool(done())


def water(t, g, key):
    return struct.unpack("f", bytes.fromhex(t.ask(g, "read 0x%x 4" % (int(t.play.vehicle(g, key, 300)["at"], 16) + 0x594))["hex"]))[0]


def lamps(t, g, key):
    return t.play.vehicle(g, key, 300)["lamps"]


def free(t, g, key):
    """Nobody sits in it, the player without a game has let go, and it stands."""
    for n in (1, 2):
        t.phantoms.ask("unbeside %d %s" % (n, key))
        t.phantoms.ask("left %d %s" % (n, key))
    if t.play.seated(g):
        t.need(t.until(lambda: t.play.get_off(g), 12), "the player does not get off")
    t.phantoms.stand(True)
    return t.need(t.until(lambda: (rows(t, g)[key]["driver"], rows(t, g)[key]["rider"]) == (-1, -1) and abs(t.play.vehicle(g, key, 300)["speed"]) < 0.2, 20), "the truck is not free: %s" % rows(t, g)[key])


def friend_drives(t, g, key):
    t.phantoms.stand(True)
    t.phantoms.ask("seat 1 " + key)
    t.need(t.until(lambda: rows(t, g)[key]["driver"] not in (-1, number(t, g)), 8), "the friend does not get the wheel: %s" % rows(t, g)[key])


def headlights(t, g, key):
    """A friend's switch in this game, and this player's in the table."""
    free(t, g, key)
    friend_drives(t, g, key)
    seen = []
    for off in (1, 0, 1, 0):
        t.phantoms.ask("dark 1 %d" % off)
        seen.append(bool(t.until(lambda: lamps(t, g, key) == 1 - off and rows(t, g)[key]["dark"] == bool(off), 4, 0.1)))
        t.shot("friend_%s" % ("dark" if off else "lit"))
    t.say("his headlights off, on, off, on: %s" % seen)
    t.expect(all(seen), "a friend's switch does not reach his lamps here")
    t.need(gets_beside(t, g, key), "no seat beside the friend")
    before = lamps(t, g, key)
    t.play.pad(g, buttons="left", ms=120)
    time.sleep(0.6)
    t.expect(before == lamps(t, g, key) == 1, "a passenger switches the driver's headlights: %s, %s" % (before, lamps(t, g, key)))
    free(t, g, key)
    t.need(t.play.get_on(g, key), "not at the wheel")
    time.sleep(2)
    own_ = [(lamps(t, g, key), rows(t, g)[key]["dark"])]
    for _ in range(2):
        t.play.pad(g, buttons="left", ms=120)
        time.sleep(1.5)
        own_.append((lamps(t, g, key), rows(t, g)[key]["dark"]))
    t.say("own headlights and what the others are told, at first and after each press: %s" % own_)
    t.expect(all((lit == 0) == dark for lit, dark in own_) and own_[0] != own_[1] and own_[0] == own_[2], "the others are not told of the headlights")
    t.play.get_off(g)


def test(t):
    g = t.games[0]
    key = the_truck(t)
    # whose engine sounds how
    t.need(t.play.get_on(g, key), "not on the truck")

    def own():
        t.play.pad(g, 0.3, 0, 3500, rt=0.6)
        t.play.pad(g, 0, 0, 2000, lt=0.8)
        t.play.get_off(g)
        time.sleep(2)
    others = set().union(*sounds(t, g, lambda: walks(t, g)).values())             # who sounds when nobody drives: the players
    mine = sounds(t, g, own)
    free(t, g, key)
    beside_it(t, g, key, -7, 3)

    def his():
        friend_drives(t, g, key)
        time.sleep(1.5)
        t.phantoms.stand(False)
        time.sleep(3)
        v = going(t, g, key)
        t.say("the friend drives: engine %s, %.1f m/s" % (engine(t, g, key), v))
        t.expect(engine(t, g, key) == 2 and v > 3, "the friend's truck does not go")
        t.shot("friend_drives")
        t.phantoms.stand(True)
        time.sleep(2)
        t.phantoms.ask("left 1 " + key)
        time.sleep(3)
    theirs = sounds(t, g, his)
    truck = set().union(*mine.values()) - others
    of = lambda heard: {"%08x" % e: sorted(o & truck) for e, o in sorted(heard.items()) if o & truck}
    t.say("by the truck, own drive", of(mine))
    t.say("by the truck, friend's drive", of(theirs))
    both = sorted(set(of(mine)) & set(of(theirs)))
    t.say("in both", both)
    t.expect(len(both) > 2, "a friend's truck does not sound like one's own")
    t.expect(engine(t, g, key) in (0, 3), "the engine runs on without the friend")

    if LAMPS:
        headlights(t, g, key)

    # beside him, at speed, and off
    free(t, g, key)
    friend_drives(t, g, key)
    t.need(gets_beside(t, g, key), "no seat beside the friend")
    n = refused(t, g)
    t.phantoms.ask("beside 2 " + key)
    t.expect(t.until(lambda: refused(t, g) > n, 5) and rows(t, g)[key]["rider"] == number(t, g), "a third player at a full truck was not turned away")
    a = on_it(t, g, key)
    t.phantoms.stand(False)
    time.sleep(2)
    way = []
    for _ in range(12):
        time.sleep(0.3)
        way.append(math.dist(place(t, g, key), a))
    v = going(t, g, key)
    t.shot("beside")
    t.say("beside him at %.1f m/s: %.2f m at most from his place" % (v, max(way)))
    t.expect(v > 3 and max(way) < 1 and ride(t, g).get("passenger"), "he does not ride along")
    life = health(t, g)
    t.play.pad(g, buttons="x", ms=900)
    t.expect(t.until(lambda: not t.play.seated(g), 6), "he does not get off at speed")
    time.sleep(1)
    t.shot("off_at_speed")
    on = going(t, g, key)
    t.say("off at %.1f m/s, life %s then %s; the truck goes on at %.1f, engine %s" % (v, life, health(t, g), on, engine(t, g, key)))
    t.expect(on > 3 and rows(t, g)[key]["rider"] == -1 and engine(t, g, key) == 2, "the truck did not go on without him")
    time.sleep(2)
    t.expect(walks(t, g), "he does not walk after that")

    # on the roof, from level ground
    free(t, g, key)
    v, m = int(t.play.vehicle(g, key, 300)["at"], 16), t.play._scratch(g) + 0x100
    t.ask(g, "write 0x%x %s" % (m, (struct.pack("3d9f", FLAT[0], FLAT[1], FLAT[2] + 0.5, 1, 0, 0, 0, 1, 0, 0, 0, 1) + bytes(4)).hex()))
    t.ask(g, "call 0x%x 0x%x 0x%x 0 -1" % (PLACE, v, m))
    time.sleep(3)
    friend_drives(t, g, key)
    time.sleep(1)
    at = [0, 0, 0]
    for ahead in (-1.0, -1.6, -0.4, -2.2, 0.2):
        p, r = axes(t, g, key)
        t.play.put(g, *(p[i] + ahead * r[3 + i] + 3.2 * r[6 + i] for i in range(3)), exact=True)
        time.sleep(2.5)
        at = on_it(t, g, key)
        t.say("put on the roof %.1f m ahead of the middle, up %.2f: he is at %s" % (ahead, r[8], [round(x, 2) for x in at]))
        if at[2] > 1.2:
            break
    if t.expect(at[2] > 1.2, "he does not stand on the roof: %s" % at):
        n, from_, begin, way = carried(t, g), axes(t, g, key)[0], time.time(), []
        t.phantoms.stand(False)
        while time.time() < begin + 6:
            way.append((time.time() - begin, math.dist(from_, axes(t, g, key)[0]), *place(t, g, key)))
        t.shot("roof")
        t.say("on the roof, at first", [round(x, 2) for x in at], "; seconds, metres driven, right, ahead, up:", "".join("\n      %.1f %.1f | %.2f %.2f %.2f" % x for x in way[::max(1, len(way) // 24)]))
        slip = max(math.dist(x[2:4], at[:2]) for x in way)
        t.say("on the roof: slipped %.2f m at most, height %.2f to %.2f, %.1f m away, carried in %d frames" % (slip, min(x[4] for x in way), max(x[4] for x in way), max(x[1] for x in way), carried(t, g) - n))
        t.expect(slip < 0.8 and min(x[4] for x in way) > 1 and max(x[1] for x in way) > 5, "the truck left him behind")
        t.phantoms.stand(True)
    beside_it(t, g, key, -5, 0)

    # a full truck, and a driver who disappears
    t.phantoms.ask("beside 2 " + key)
    t.need(t.until(lambda: rows(t, g)[key]["rider"] not in (-1, number(t, g)), 8), "the second friend does not get in")
    beside_it(t, g, key, -LEFT, 1)
    time.sleep(2.4)
    t.play.pad(g, buttons="x", ms=200)
    time.sleep(2)
    q = t.ask(g, "vehicles state").get("asked")
    t.expect(not t.play.seated(g) and q and not q["yes"] and q["taken"], "the full truck lets him in: %s" % q)
    t.phantoms.ask("unbeside 2 " + key)
    t.need(t.until(lambda: rows(t, g)[key]["rider"] == -1, 8) and gets_beside(t, g, key), "he does not get the free seat")
    t.phantoms.stand(False)
    time.sleep(2)
    begin = time.time()
    t.phantoms.ask("crash 1")
    t.expect(t.until(lambda: not t.play.seated(g), 30), "he sits on in a truck whose driver is gone")
    t.say("the driver's line was cut: off %.1f s after it, engine %s" % (time.time() - begin, engine(t, g, key)))
    t.shot("driver_gone")
    t.expect(t.until(lambda: engine(t, g, key) == 0, 8), "the engine runs on without a driver: %s" % engine(t, g, key))
    t.expect(walks(t, g), "he does not walk after his driver was gone")
    t.phantoms.ask("join 1")
    t.need(t.until(lambda: not t.phantoms.wrong(), 30), "the friend does not come back")

    # a passenger who disappears
    free(t, g, key)
    t.need(t.play.get_on(g, key), "not at the wheel")
    time.sleep(1.5)
    t.phantoms.ask("beside 2 " + key)
    t.need(t.until(lambda: rows(t, g)[key]["rider"] != -1, 8), "the friend does not get in")
    begin = time.time()
    t.phantoms.ask("crash 2")
    t.expect(t.until(lambda: rows(t, g)[key]["rider"] == -1, 30), "the seat of a passenger who is gone is not free")
    t.say("the passenger's line was cut: his seat is free %.1f s after it" % (time.time() - begin))
    t.expect(drives(t, g, key) and engine(t, g, key) == 2, "the driver lost his truck with his passenger")
    t.phantoms.ask("join 2")
    t.need(t.until(lambda: not t.phantoms.wrong(), 30), "the friend does not come back")

    # the truck of the one who drives ends, or he does
    for what in ("he dies", "broken", "drowned"):
        if what == "drowned":                       # another truck, in the river: the broken one is of no use any more
            t.need(t.play.teleport(g, *RIVER), "the river is not to be reached")
            bank = []
            for dx, dy in ((0, 0), (14, 0), (-14, 0), (0, 14), (0, -14)):
                t.play.put(g, RIVER[0] + dx, RIVER[1] + dy, RIVER[2] + 3)
                time.sleep(1.5)
                bank.append((t.play.pos(g)[2], RIVER[0] + dx, RIVER[1] + dy))
            t.say("heights round the river", [round(b[0], 1) for b in bank])
            t.play.put(g, max(bank)[1], max(bank)[2], max(bank)[0] + 0.5)
            time.sleep(1.5)
            key = t.need(spawn(t, g, "truck", 5), "no truck in the river")
            t.need(t.until(lambda: rows(t, g).get(key, {}).get("here"), 20), "no truck in the river")
            time.sleep(3)
        free(t, g, key)
        t.need(t.play.get_on(g, key), "%s: not at the wheel" % what)
        time.sleep(1.5)
        t.phantoms.ask("beside 1 " + key)
        t.need(t.until(lambda: rows(t, g)[key]["rider"] != -1, 8), "%s: the friend does not get in" % what)
        if what == "broken":
            t.ask(g, "write 0x%x 00000000" % (int(t.play.vehicle(g, key, 300)["at"], 16) + 0x910))
        elif what == "he dies":
            die(t, g)
        if what == "drowned":
            deep = (RIVER[0], RIVER[1], RIVER[2] - 3)
            t.expect(held_at(t, g, key, deep, 12, lambda: engine(t, g, key) == 6), "it does not drown: water %s" % water(t, g, key))
            seen = 6
            held_at(t, g, key, deep, 6, lambda: not t.play.seated(g))
        else:
            seen = engine(t, g, key)
        off = t.until(lambda: not t.play.seated(g), 15)
        gone = t.until(lambda: rows(t, g)[key]["rider"] == -1, 12)
        time.sleep(1.5)
        t.shot(what.replace(" ", "_"))
        t.say("%s: engine %s, off %s, friend's seat free %s, %s" % (what, seen, bool(off), bool(gone), t.play.state(g)["phase"]))
        t.expect(off and gone, "%s: somebody sits on" % what)
        if what == "he dies":
            t.need(t.play.repatriate(g, 90), "he does not come back")
            time.sleep(4)
            t.need(t.until(lambda: rows(t, g).get(key, {}).get("here"), 40), "the truck is not there after his death")
            t.expect(rows(t, g)[key]["driver"] == -1, "a dead player is still at the wheel")
        if what == "drowned":                       # the place was made up, under the bed of the river
            t.play.put(g, max(bank)[1], max(bank)[2], max(bank)[0] + 0.5)
            time.sleep(2)
        t.expect(walks(t, g), "%s: he does not walk" % what)
    t.expect(t.until(lambda: not t.phantoms.wrong(), 30), "the others have another table: %s" % t.phantoms.wrong())
