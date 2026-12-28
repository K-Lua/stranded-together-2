# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""An order for lost cargo stands in every game under one number: made at the host, made after him at a guest, ended by the guest, over for all. Every
guest's game counts in a range of its own."""
import os, struct, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, phantoms=1, spot="yard", minutes=4)
ASK_LOST = 10                                            # AskKind, campaign.hpp


def lost(t, g):
    return t.ask(g, "campaign lost")


def one(t, g, order):
    return next((o for o in lost(t, g)["orders"] if o["id"] == "%016x" % order), None)


def runs(t, g, order):
    o = one(t, g, order)
    return bool(o) and o["run"] in (20, 90, 100)


def test(t):
    host, guest = t.games[0], t.games[-1]
    line_up(t)
    time.sleep(4)
    for g in t.games:
        r = lost(t, g)
        t.say("%s: counter %s, orders %s" % (g, r["counter"], r["orders"]))
        t.expect(int(r["counter"], 16) >> 24 == number(t, g), "%s counts in the wrong range" % g)
    t.expect({o["id"] for o in lost(t, host)["orders"] if o["run"] == 20} == {o["id"] for o in lost(t, guest)["orders"] if o["run"] == 20}, "other orders run at the guest than at the host")
    key = make(t, host)
    name, home = int(piece(t, host, key)["name"], 16), t.ask(host, "campaign facilities")["households"][0]["id"]
    home -= home >> 31 << 32
    me = t.phantoms.all()[0]["id"]
    order = 0x710000000 | me << 24 | 7
    record = struct.pack("<QH2xiiI8xQ8x4f16x", order | 1 << 52, t.ask(host, "status")["game_state"]["area"], home, 0, name, 0, YARD[0], YARD[1], YARD[2], 1.0)
    t.phantoms.ask("ask 1 " + (bytes([ASK_LOST]) + record).hex())
    t.need(everywhere(t, lambda g: runs(t, g, order), 25), "the order does not run everywhere: %s" % {g: one(t, g, order) for g in t.games})
    t.say("%s" % {g: one(t, g, order) for g in t.games})
    time.sleep(6)
    t.expect(everywhere(t, lambda g: runs(t, g, order), 2), "the order does not stay: %s" % {g: one(t, g, order) for g in t.games})
    t.shot("runs")
    t.need(t.ask(guest, "campaign success %x" % order)["ok"], "the guest cannot end it")
    t.expect(everywhere(t, lambda g: not runs(t, g, order), 20), "the order the guest ended runs on")
    time.sleep(20)
    t.expect(everywhere(t, lambda g: not runs(t, g, order), 2), "it began once more")
    delete(t, [key])
    t.settled(30)
