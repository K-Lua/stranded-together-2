# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A truck and more players than seats: a third one is turned away, a player who joins while two ride sees both, one who disappears frees the seat; one who
stands on the roof goes along; hits by a friend count once and in both games; a copy asked for twice comes once."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, struct, time

from common import *

NEEDS = dict(games=2, phantoms=2, spot="truck", minutes=9)


def rider(t, key):
    return {g: rows(t, g)[key]["rider"] for g in t.games}


def refused(t, host):
    return t.ask(host, "status")["features"]["vehicles"]["counters"].get("seats_refused", 0)


def on_it(t, g, key):
    """Where this player is in the vehicle's own frame, in his own game: right, ahead, up."""
    p, r = axes(t, g, key)
    q = t.play.pos(g)
    return [sum((q[i] - p[i]) * r[3 * k + i] for i in range(3)) for k in range(3)]


def life(t, g, key):
    return t.play.vehicle(g, key, 300)["life"]


def test(t):
    host, guest = t.games[:2]
    truck = the_truck(t)
    ghosts = {p["n"]: p for p in t.phantoms.all()}
    t.say("phantoms %s" % {n: {k: v for k, v in p.items() if k != "types"} for n, p in ghosts.items()})
    t.phantoms.stand(True)
    # two real ones in it, a third asks
    both_in(t, truck, host, guest)
    n = refused(t, host)
    t.expect(t.phantoms.ask("beside 1 " + truck)["ok"], "the phantom cannot ask")
    t.expect(t.until(lambda: refused(t, host) > n, 5), "the third player was not refused")
    time.sleep(1)
    t.expect(set(rider(t, truck).values()) == {number(t, guest)}, "the seat changed hands: %s" % rider(t, truck))
    # somebody joins while they ride
    t.phantoms.ask("crash 2")
    time.sleep(1)
    t.play.pad(host, 0.1, 0, 3000, rt=0.6, wait=False)
    t.phantoms.ask("join 2")
    t.expect(t.until(lambda: not t.phantoms.wrong(), 40), "who joined while they ride has another table: %s" % t.phantoms.wrong())
    t.play.pad(host, 0, 0, 2000, lt=1.0)
    t.expect(ride(t, guest).get("passenger") and drives(t, host, truck), "somebody lost his seat when a player joined")
    t.need(t.play.get_off(guest), "the guest does not get off")
    t.expect(everywhere(t, lambda g: rows(t, g)[truck]["rider"] == -1), "the seat is not free")
    # a phantom has the seat: no prompt for the guest; it disappears: there is one
    time.sleep(2)
    t.phantoms.ask("beside 1 " + truck)
    t.need(everywhere(t, lambda g: rows(t, g)[truck]["rider"] not in (-1, number(t, guest))), "the phantom did not get the seat: %s" % rider(t, truck))
    beside_it(t, guest, truck, -LEFT, 1)
    time.sleep(2.4)
    t.play.pad(guest, buttons="x", ms=200)
    time.sleep(2)
    q = t.ask(guest, "vehicles state").get("asked")
    t.expect(not t.play.seated(guest) and q and not q["yes"] and q["taken"], "the full truck lets the guest in: %s" % q)
    t.shot("full")
    t.phantoms.ask("crash 1")
    s = time.time()
    t.expect(t.until(lambda: rider(t, truck)[host] == -1, 30, 0.2), "the seat of a player who disappeared is not free")
    t.say("free %.1f s after he disappeared" % (time.time() - s))
    t.need(gets_beside(t, guest, truck), "the guest does not get the free seat")
    t.need(t.play.get_off(guest), "the guest does not get off again")
    # on the roof
    for driver, up in ((host, guest), (guest, host)):
        if not drives(t, driver, truck):
            t.need(t.until(lambda: not t.play.seated(up) or t.play.get_off(up), 10) and t.play.get_on(driver, truck), "%s is not at the wheel" % driver)
        time.sleep(1.5)
        p, r = axes(t, up, truck)
        t.play.put(up, *(p[i] - 0.5 * r[3 + i] + 3.6 * r[6 + i] for i in range(3)), exact=True)
        time.sleep(1.8)
        at = on_it(t, up, truck)
        t.say("%s on the roof at %s" % (up, [round(x, 2) for x in at]))
        if not t.expect(at[2] > 1.2, "%s does not stand on the roof" % up):
            continue
        from_ = t.play.pos(driver)
        t.play.pad(driver, 0.15, 0, 4500, rt=0.55, wait=False)
        way = []
        for _ in range(16):
            time.sleep(0.28)
            way.append(on_it(t, up, truck))
        t.shot("roof_%s" % up)
        t.play.pad(driver, 0, 0, 1800, lt=0.7)
        m = math.dist(from_, t.play.pos(driver))
        slip = max(math.dist(x[:2], at[:2]) for x in way)
        t.say("%.0f m driven, he slipped %.2f m at most; up %.2f to %.2f; carried %s" % (m, slip, min(x[2] for x in way), max(x[2] for x in way), t.ask(up, "status")["features"]["vehicles"]["counters"].get("carried")))
        t.expect(m > 6 and slip < 0.8 and min(x[2] for x in way) > 1.0, "%s was left behind by the truck" % up)
        beside_it(t, up, truck, -4, 0)
        t.need(t.play.get_off(driver), "%s does not get off" % driver)
    # asked for once more
    for g in t.games:
        n = len([x for x in t.ask(g, "vehicles near 40")["near"] if x["kind"] == "truck" and x["m"] < 60])
        t.expect(t.ask(g, "vehicles again " + truck)["ok"], "%s does not ask again" % g)
        gone = t.until(lambda: t.ask(g, "status")["features"]["vehicles"]["counters"].get("second_removed", 0) > 0, 30)
        time.sleep(1.5)
        m = len([x for x in t.ask(g, "vehicles near 40")["near"] if x["kind"] == "truck" and x["m"] < 60])
        t.expect(gone and m == n, "%s: %d trucks before the second request, %d after it" % (g, n, m))
        t.expect(rows(t, g)[truck]["here"], "%s lost its own" % g)
    # a friend shoots at it: parked it is the host's
    t.need(everywhere(t, lambda g: rows(t, g)[truck]["owner"] == 0), "the truck is not the host's")
    before = {g: life(t, g, truck) for g in t.games}
    p, r = axes(t, guest, truck)
    beside_it(t, guest, truck, -6, 0)
    beside_it(t, host, truck, 0, -9)
    time.sleep(1.5)
    for tries in range(4):
        t.play.pad(guest, buttons="right", ms=120)
        time.sleep(2.2)
        for _ in range(4):
            t.play.pad(guest, lt=1, ms=500, wait=False)
            time.sleep(0.45)
            t.play.pad(guest, lt=1, rt=1, ms=300)
        time.sleep(1.2)
        after = {g: life(t, g, truck) for g in t.games}
        c = {g: {k: v for k, v in t.ask(g, "status")["features"]["vehicles"]["counters"].items() if "hit" in k} for g in t.games}
        t.say("life %s then %s, %s" % (before, after, c))
        if after[host] < before[host]:
            break
    t.shot("shot_at")
    t.expect(after[host] < before[host] and abs(after[host] - after[guest]) < 2, "the guest's hits do not count alike in both games: %s" % after)
    settled(t, "all of it")
