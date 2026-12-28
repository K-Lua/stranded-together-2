# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What a real guest does with cargo, held against the host's game: a floating carrier pulled, ridden, tied and grabbed by both; the coffin board pulled; a body carried; a piece of an order that both
want; a throw into the river. carts, cargo_river and cargo_alone show the same with the host's own hands and a friend without a game."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *
from carts import OPEN, beside, cart, grips, kinds_of_cart, number_at, pulls, stands, tied_at
from cargo_river import RIVER, throw

NEEDS = dict(games=2, spot="yard", minutes=9)
BODY = "037f93b2"                                # "Body Bag"


def new_piece(t, g, kind):
    """Puts one of this kind on the ground beside him: its name in the table, or None."""
    known = {p["local"] for p in t.ask(g, "cargo local 40")["pieces"]}
    if not t.ask(g, "cargo place " + kind)["ok"]:
        return None
    return t.until(lambda: next((p["id"] for p in t.ask(g, "cargo local 40")["pieces"] if p["local"] not in known and p["name"] == kind.lstrip("0") and p["id"] != "0"), None), 12)


def same_place(t, key, far=0.6):
    def close():
        a, b = (stands(t, g, key) for g in t.games)
        return a and b and math.dist(a, b) < far
    return t.expect(t.until(close, 15), "%s stands elsewhere: %s" % (key, {g: stands(t, g, key) for g in t.games}))


def moves(t, g, key, what, button, ms, go):
    """He takes hold with the game's own button, goes, and lets go: how far it lagged behind him in the other game."""
    o = next(x for x in t.games if x != g)
    a = stands(t, g, key)
    t.play.put(o, a[0] + 8, a[1] - 5, a[2] + 0.5)    # near enough to have it, and not in the way
    beside(t, g, key)
    a = stands(t, g, key)
    t.expect(grips(t, g, button, ms, True), "%s: he does not get hold of it" % what)
    off = []
    for _ in range(4):
        go()
        p, q = stands(t, g, key), stands(t, o, key)
        off.append(round(math.dist(p, q), 2) if p and q else None)
    t.shot("guest_" + what)
    b = stands(t, g, key)
    t.say("%s: %.1f m, in the other game off by %s" % (what, math.dist(a, b), off))
    t.expect(math.dist(a, b) > 3, "%s: it went %.1f m only" % (what, math.dist(a, b)))
    t.expect(all(x is not None and x < 3 for x in off), "%s: the other game does not follow: %s" % (what, off))
    t.expect(grips(t, g, button, ms, False), "%s: he does not let go" % what)
    same_place(t, key)


def test(t):
    host, g = t.games
    line_up(t, step=(5, 0))

    # The guest's cart, with a load that he ties down.
    kind = next((k for k in kinds_of_cart(t, g) if t.ask(g, "cargo place " + k)["ok"]), None)
    t.need(kind, "no kind of cart can be made here")
    key = t.until(lambda: next((p["id"] for p in t.ask(g, "cargo local 40")["pieces"] if p["case_type"] == 8 and p["where"] == "ground" and p["id"] != "0"), None), 12)
    t.need(key and everywhere(t, lambda x: cart(t, x, key) and int(cart(t, x, key)["e8"], 16) & OPEN and stands(t, x, key)), "the guest's cart does not stand open everywhere: %s" % key)
    t.play.teleport(g, *YARD)
    beside(t, g, key)
    on = t.until(lambda: next((c for c in t.ask(g, "cargo carriers 12")["carriers"] if c["type"] == 4), None), 8)
    load = make(t, g, 2)
    t.need(on and load and any(t.ask(g, "cargo load %s %s %s" % (load, on["id"], s))["ok"] for s in on["slots"]), "nothing to load, or nowhere: %s" % on)
    t.expect(everywhere(t, lambda x: piece(t, x, load)["where"] == "carrier" == piece(t, x, load)["here"]), "the load is not on the cart everywhere")
    tied = lambda x: number_at(t, x, tied_at(t, x, load), 1)
    t.ask(g, "write %d 01" % tied_at(t, g, load))
    t.expect(t.until(lambda: tied(host), 8), "the load the guest tied is loose in the host's game")
    moves(t, g, key, "pulled", "x", 1300, lambda: t.play.pad(g, 0, 1, 1200))
    moves(t, g, key, "ridden", "a", 120, lambda: (t.play.pad(g, 0, 1, 350, buttons="b"), time.sleep(0.6)))
    t.expect(everywhere(t, lambda x: piece(t, x, load)["here"] == "carrier" and tied(x)), "the load fell off on the way, or is loose")

    # Both take hold of it in the same moment: one keeps it.
    q = stands(t, host, key)
    for x, side in ((host, -1.6), (g, 1.6)):
        t.play.put(x, q[0] + side, q[1], q[2] + 0.3, 0.0 if side < 0 else math.pi)
    time.sleep(2)
    t.together(lambda x: t.play.pad(x, buttons="x", ms=1300))
    time.sleep(4)
    has = {x: pulls(t, x) for x in t.games}
    t.say("both took hold, carriers in tow: %s" % has)
    t.shot("guest_both")
    t.expect(sum(1 for n in has.values() if n) == 1, "not one of them pulls it: %s" % has)
    for x in t.games:
        t.expect(grips(t, x, "x", 1300, False), "%s does not let go" % x)
    same_place(t, key)
    delete(t, [load, key])

    # The coffin board: attached it has no driver, so nobody but the one who pulls it may lead it.
    t.play.teleport(host, YARD[0] + 8, YARD[1] + 5, YARD[2])
    t.play.teleport(g, YARD[0] + 4, YARD[1] + 12, YARD[2])
    time.sleep(1.5)
    board = spawn(t, g, "coffin", 3)
    if t.expect(board, "no coffin board"):
        at = lambda x: (lambda v: v and (v["x"], v["y"], v["z"]))(t.play.vehicle(x, board, 300))
        t.expect(t.until(lambda: at(g) and at(host), 15), "the board is not in both games")
        p = at(g)
        t.play.put(g, p[0] - 1.4, p[1], p[2] + 0.3, 0.0)
        time.sleep(1.5)
        t.play.pad(g, buttons="x", ms=1200)
        time.sleep(2)
        off = []
        for _ in range(4):
            t.play.pad(g, 0, 1, 1200)
            off.append(round(math.dist(at(g), at(host)), 2))
        t.shot("guest_board")
        t.say("the board went %.1f m, in the host's game off by %s" % (math.dist(p, at(g)), off))
        t.expect(math.dist(p, at(g)) > 3, "the board is held back: %.1f m" % math.dist(p, at(g)))
        t.expect(max(off) < 3, "the host's board does not follow: %s" % off)
        time.sleep(1.5)
        t.play.pad(g, buttons="x", ms=1200)
        t.expect(t.until(lambda: math.dist(at(g), at(host)) < 0.6, 15), "the board was left at %s, for the host at %s" % (at(g), at(host)))

    # A body on the guest's back, then on the host's.
    t.play.teleport(g, YARD[0] + 14, YARD[1], YARD[2])
    time.sleep(1.5)
    body = new_piece(t, g, BODY)
    if t.expect(body and on_ground(t, body), "the body does not lie in both games: %s" % body):
        for x in (g, host):
            t.expect(take(t, x, body), "%s cannot carry the body: %s" % (x, piece(t, x, body)))
            q = t.play.pos(x)
            o = next(y for y in t.games if y != x)
            t.play.put(o, q[0] - 4, q[1], q[2] + 0.3, 0.0)
            time.sleep(3)
            t.shot("guest_body_" + x)
            t.expect(t.ask(x, "cargo drop " + body)["ok"] and on_ground(t, body), "the body %s put down does not lie in both games" % x)
        delete(t, [body])

    # A piece of an order that both take at once: the order's number is the same in both games, also for the one who was refused.
    m = order_with_cargo(t)
    key = m and next((p["id"] for p in t.ask(host, "cargo order " + m)["pieces"]), None)
    if t.expect(key, "no order with pieces of its own"):
        t.need(take(t, host, key) and t.ask(host, "cargo drop " + key)["ok"] and on_ground(t, key), "the piece of the order does not lie there")
        for i in range(6):
            t.together(lambda x: t.ask(x, "cargo take " + key))
            time.sleep(3)
            one = next((x for x in t.games if piece(t, x, key)["here"] == "player"), None)
            if not t.expect(one and held_by(t, key, one), "race %d: %s" % (i, {x: piece(t, x, key) for x in t.games})):
                break
            numbers = lambda: {x: piece(t, x, key)["mission"] for x in t.games}
            t.expect(len(set(numbers().values())) == 1, "race %d, the number of its order: %s" % (i, numbers()))
            t.expect(t.ask(one, "cargo drop " + key)["ok"] and on_ground(t, key), "race %d: it does not lie there" % i)
        t.expect(everywhere(t, lambda x: key in {p["id"] for p in t.ask(x, "cargo order " + m)["pieces"]}), "the piece belongs to no order any more in one game")

    # What the guest throws into the river goes the same way in both games.
    t.together(lambda x: t.play.teleport(x, RIVER[0] + 3 * t.games.index(x), RIVER[1], RIVER[2]))
    time.sleep(2)
    key = make(t, g, 2)
    t.need(key, "no new piece for the river")
    if not t.expect(throw(t, g, key), "the piece did not leave the guest's hand"):
        t.ask(g, "cargo drop %s 3" % key)
    first, off = None, []
    for i in range(20):
        a, b = piece(t, g, key), piece(t, host, key)
        if a["here"] == b["here"] == "ground":
            first = first or a["pos"]
            off.append(round(math.dist(a["pos"], b["pos"]), 2))
        if i == 4:
            t.shot("guest_river")
        time.sleep(0.5)
    t.say("the river took it %.1f m, the games were apart by %s" % (math.dist(first, piece(t, g, key)["pos"]) if first and "pos" in piece(t, g, key) else 0, off))
    t.expect(t.until(lambda: [piece(t, x, key)["where"] for x in t.games] in (["gone"] * 2, ["none"] * 2) or
                     all(piece(t, x, key)["here"] == "ground" for x in t.games) and math.dist(piece(t, g, key)["pos"], piece(t, host, key)["pos"]) < 0.6, 90), "it ended elsewhere: %s" % {x: piece(t, x, key) for x in t.games})
    if piece(t, host, key)["where"] == "ground":
        delete(t, [key])
    settled(t, "the guest's cargo", 45)
