# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A floating carrier: folded, unfolded, loaded, its load tied down, pulled by a friend, pulled and ridden by the host, taken on a back; a save in between. The friend is a player without a game."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, statistics, time

from common import *

NEEDS = dict(games=1, phantoms=1, spot="yard", minutes=7)
GROUND, PLAYER, CARRIER, GONE = range(4)         # Where in cargo_rules.hpp
OPEN = 1 << 26                                   # of the record's +0xE8: docs/re/cargo.md, 16
UNFOLDED, TIED = 1, 2                            # CartPose
DISCONNECT = 0x140D95360                         # DisconnectCart()


def number_at(t, g, at, n=8):
    return int.from_bytes(bytes.fromhex(t.ask(g, "read %d %d" % (at, n))["hex"]), "little")


def kinds_of_cart(t, g):
    """The names of all kinds of case type 8 in the game's list."""
    items = number_at(t, g, 0x14623E540)
    n, at = number_at(t, g, items + 0x18, 4), number_at(t, g, items + 0x20)
    raw = b"".join(bytes.fromhex(t.ask(g, "read %d %d" % (at + i, min(2048, n * 8 - i)))["hex"]) for i in range(0, n * 8, 2048))
    for (p,) in struct.iter_unpack("<Q", raw):
        name, _, case = struct.unpack("<IBB", bytes.fromhex(t.ask(g, "read %d 6" % (p + 0x44))["hex"]))
        if case == 8:
            yield "%x" % name


def cart(t, g, key):
    return next((p for p in t.ask(g, "cargo local 40")["pieces"] if p["id"] == key), None)


def is_open(t, g, key):
    p = cart(t, g, key)
    return bool(p) and bool(int(p["e8"], 16) & OPEN)


def stands(t, g, key):
    """Where it really is in this game: its entity's own place."""
    p = cart(t, g, key)
    w = p and number_at(t, g, int(p["at"], 16) + 0xF8)
    return struct.unpack("<3d", bytes.fromhex(t.ask(g, "read %d 24" % (w - 0x20 + 0xE8))["hex"])) if w else None


def tied_at(t, g, load):
    """Where the game keeps whether this load is tied down."""
    p = cart(t, g, load)
    return number_at(t, g, int(p["at"], 16) + 0x98) + 0x3A


def beside(t, g, key):
    q = stands(t, g, key)
    t.play.put(g, q[0] - 1.6, q[1], q[2] + 0.3, 0.0)
    time.sleep(1.5)


def pulls(t, g):
    """How many carriers hang on this player's line; one he rides on counts."""
    return number_at(t, g, number_at(t, g, 0x14623EA48) + 0x24298, 4)


def grips(t, g, button, ms, on):
    """Takes hold with the game's own button, or lets go: once more when the press was lost, as it often is at the end of a walk. The button does not always let go; then as the game's scripts do it."""
    done = lambda: bool(pulls(t, g)) == on
    for i in range(3):
        time.sleep(1.5)
        if done():
            return True
        t.play.pad(g, buttons=button, ms=ms)
        if t.until(done, 3):
            t.say("%s %s with %s, try %d" % (g, "holds" if on else "lets go", button, i + 1))
            return True
    if not on:
        t.ask(g, "call %d" % DISCONNECT)
        t.say("%s lets go by DisconnectCart: %s" % (g, bool(t.until(done, 3))))
    return done()


def test(t):
    host, ph = t.games[0], t.phantoms
    t.need(t.until(lambda: ph.all() and not ph.wrong(), 40), "the friend is not there")
    me = ph.all()[0]["id"]
    row = lambda k: ph.ask("row 1 " + k)
    t.play.teleport(host, *YARD)
    old = {p["local"] for p in t.ask(host, "cargo local 40")["pieces"]}
    kind = next((k for k in kinds_of_cart(t, host) if t.ask(host, "cargo place " + k)["ok"]), None)
    t.need(kind, "no kind of cart can be made here")
    key = t.until(lambda: next((p["id"] for p in t.ask(host, "cargo local 40")["pieces"] if p["local"] not in old and p["case_type"] == 8 and p["id"] != "0"), None), 12)
    t.need(key, "the cart is no piece of the table")
    t.need(t.until(lambda: row(key)["ok"] and stands(t, host, key), 12), "the friend has not heard of the cart")

    # Whatever a friend says, one that lies loose unfolds by itself.
    for word in ("unfold", "fold"):
        t.expect(ph.ask("%s 1 %s" % (word, key))["ok"], "the friend cannot %s it" % word)
        time.sleep(3)
        t.expect(t.until(lambda: is_open(t, host, key) and row(key)["open"] == UNFOLDED and stands(t, host, key), 12), "%s: %s, the friend heard %s" % (word, cart(t, host, key), row(key)))
        t.shot("cart_" + word)

    # A load on it, told by the cart's own name.
    on = t.until(lambda: next((c for c in t.ask(host, "cargo carriers 12")["carriers"] if c["type"] == 4), None), 8)
    load = make(t, host, 2)
    if t.expect(on and load, "nothing to load, or nowhere: %s" % on):
        slot = next((s for s in on["slots"] if t.ask(host, "cargo load %s %s %s" % (load, on["id"], s))["ok"]), None)
        t.expect(slot and t.until(lambda: row(load)["where"] == CARRIER and row(load)["carrier"] == key, 10), "the load, slot %s: %s" % (slot, row(load)))

        # Tied down by the friend, untied and tied again here.
        tied = lambda: number_at(t, host, tied_at(t, host, load), 1)
        t.expect(ph.ask("tie 1 " + key)["ok"] and t.until(tied, 8), "the friend's strand does not hold the load here")
        t.shot("cart_tied")
        for on_ in (0, 1):
            t.ask(host, "write %d %02x" % (tied_at(t, host, load), on_))
            t.expect(t.until(lambda: row(key)["open"] == UNFOLDED | TIED * on_, 8), "tied %d is not told: %s" % (on_, row(key)))

    # Pulled: it goes the friend's way, with its load.
    start = stands(t, host, key)
    t.expect(ph.ask("tow 1 " + key)["ok"], "the friend cannot pull it")
    time.sleep(1.5)
    off, way, was = [], 0.0, None
    for i in range(16):
        p = stands(t, host, key)
        if p:
            off.append(abs(math.dist(p[:2], (start[0], start[1] + 6)) - 6))      # he goes round in a circle of 6 m
            way += math.dist(was, p) if was else 0
            was = p
        if i == 6:
            t.shot("cart_pulled")
        time.sleep(0.4)
    t.say("pulled %.1f m, %.2f m beside his way at most" % (way, max(off or [99])))
    t.expect(way > 5 and statistics.median(off) < 0.5, "pulled %.1f m, beside the way by %s" % (way, [round(o, 2) for o in off]))
    if load:
        t.expect(piece(t, host, load)["here"] == "carrier" and tied(), "its load fell off or is loose: %s" % piece(t, host, load))
    ph.ask("untow 1 " + key)
    t.expect(t.until(lambda: row(key)["ok"] and stands(t, host, key) and math.dist(stands(t, host, key)[:2], row(key)["pos"][:2]) < 0.6, 12), "left at %s, the friend says %s" % (stands(t, host, key), row(key)))
    t.expect(is_open(t, host, key), "it folded up when he let go")

    # The host attaches it to himself, walks, lets go; then he rides on it. All with the game's own buttons.
    for word, button, ms, go in (("pulled by the host", "x", 1300, lambda: t.play.pad(host, 0, 1, 2500)),
                                 ("ridden by the host", "a", 120, lambda: [(t.play.pad(host, 0, 1, 350, buttons="b"), time.sleep(0.6)) for _ in range(4)])):
        beside(t, host, key)
        t.expect(not pulls(t, host), "%s: something hangs on his line before it begins" % word)
        a = stands(t, host, key)
        t.expect(grips(t, host, button, ms, True), "%s: he does not get hold of it" % word)
        go()
        t.shot("cart_" + word.split()[0])
        b = stands(t, host, key)
        t.expect(math.dist(a, b) > 3, "%s it went %.1f m only" % (word, math.dist(a, b)))
        t.expect(grips(t, host, button, ms, False), "%s: he does not let go" % word)
        t.expect(t.until(lambda: math.dist(stands(t, host, key)[:2], row(key)["pos"][:2]) < 0.6, 15), "%s: here it is at %s, for the friend at %s" % (word, stands(t, host, key), row(key)["pos"]))
        t.say("%s: %.1f m" % (word, math.dist(a, b)))
        t.play.teleport(host, *YARD)
        time.sleep(2)

    save_and_load(t)
    t.expect(t.until(lambda: is_open(t, host, key) and row(key)["ok"] and row(key)["where"] == GROUND, 40), "after a load of the save: %s, %s" % (cart(t, host, key), row(key)))
    if load:
        t.expect(t.until(lambda: piece(t, host, load)["here"] == "carrier" and row(load)["carrier"] == key, 30), "after a load of the save its load: %s, %s" % (piece(t, host, load), row(load)))
        t.say("after the load tied here %s, for the friend %s" % (tied(), row(key)["open"]))
        t.ask(host, "cargo take " + load)

    t.expect(ph.ask("take 1 " + key)["ok"] and held_by(t, key, me), "the friend cannot take it on his back: %s" % piece(t, host, key))
    time.sleep(3)
    t.shot("cart_carried")
    ph.ask("drop 1 " + key)
    t.expect(t.until(lambda: piece(t, host, key)["here"] == "ground", 10), "what he put down does not lie there")
    delete(t, [k for k in (load, key) if k])
    settled(t, "the cart")
