# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One real host, players without a game: a step that the host's script begins again after others began and ended it comes back by itself, one that is only
late does not; two scenes at once, each ends by itself; an order for lost cargo that a guest's game made up is made at the host and shared."""
import os, struct, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=2, spot="yard", minutes=6)
ORDER = "0000010100000014"
SCENE = "00745a3081214157bbc65ee802819b35 fb4e77bb9ccf4d70a8eba1601f3b9433"
ASK_FACT, ASK_SCENE, ASK_LOST = 2, 6, 10                 # AskKind, campaign.hpp


def steps(t, g):
    return {s["section"]: s for s in t.ask(g, "campaign steps " + ORDER)["sections"]}


def count(t, g, name):
    return t.ask(g, "status")["features"]["campaign"]["counters"].get(name, 0)


def ask(t, n, kind, data):
    return t.phantoms.ask("ask %d %s" % (n, (bytes([kind]) + data).hex()))["ok"]


def step_by(t, n, fact, on, knew=0):
    """A player's script switched the step: the question his game sends."""
    v = bytes([on]) + bytes(15)
    return ask(t, n, ASK_FACT, bytes([0, 0]) + bytes.fromhex(fact) + bytes([3, 1]) + v + bytes([1 - on]) + bytes(15) + struct.pack("<I", knew))


def begun_again(t, g):
    t.need(t.ask(g, "campaign start " + ORDER)["ok"], "the order does not start")
    t.need(t.until(lambda: any(s["under_way"] for s in steps(t, g).values()), 30), "the order has no step under way")
    time.sleep(8)
    for s in steps(t, g).values():
        t.say("%(order)d %(section)s in %(within)s first %(first)s on %(under_way)s" % s)
    free = [s for s in sorted(steps(t, g).values(), key=lambda s: s["order"]) if not s["under_way"] and not s["within"] and not s["first"]]
    t.need(len(free) > 1, "no steps to play with")
    step, other = free[0]["section"], free[1]
    fact = free[0]["fact"]
    is_on = lambda s: steps(t, g)[s]["under_way"]
    step_by(t, 1, fact, 1)
    t.need(t.until(lambda: is_on(step), 15), "a step begun by a player is not under way at the host")
    step_by(t, 1, fact, 0)
    t.need(t.until(lambda: not is_on(step), 15), "a step ended by a player is not over at the host")
    # Late: the others are at the next step already.
    step_by(t, 1, other["fact"], 1)
    t.need(t.until(lambda: is_on(other["section"]), 15), "the next step does not begin")
    late = count(t, g, "steps_late")
    t.ask(g, "campaign step %s 1" % step)
    t.expect(count(t, g, "steps_late") == late + 1 and not is_on(step), "the host's late begin is not refused")
    t.expect(not t.until(lambda: is_on(step), 20), "a late begin starts the step once more")
    # The next one is over as well and nothing follows: now it was meant.
    begun = time.time()
    step_by(t, 1, other["fact"], 0)
    t.expect(t.until(lambda: is_on(step), 40), "the order stands still for good: %s" % steps(t, g))
    t.say("the refused step came back %.0f s after the last one ended; made up: %d" % (time.time() - begun, count(t, g, "steps_made_up")))
    t.shot("step")


def two_scenes(t, g):
    here = t.ask(g, "status")["game_state"]
    scene = lambda: t.ask(g, "campaign")["scene"]
    t.need(t.ask(g, "campaign scene " + SCENE)["ok"], "the scene does not start")
    t.need(t.until(lambda: scene()["on"] and scene()["me"] == "watching", 15), "the host does not watch his scene: %s" % scene())
    mine = scene()["serial"]
    ask(t, 1, ASK_SCENE, bytes(range(1, 17)) + bytes(range(17, 33)) + struct.pack("<3dHB", *here["pos"], here["area"], 0))
    t.expect(t.until(lambda: len(scene()["all"]) == 2, 5), "a second scene is not shared: %s" % scene())
    t.phantoms.ask("watch 1 %x" % (1 << 8 | 2 << 4))
    s = scene()
    t.say("two scenes: %s" % s)
    t.expect(s["serial"] == mine and s["me"] == "watching", "the host is torn out of his own")
    t.shot("scenes")
    t.expect(t.until(lambda: mine not in [x["serial"] for x in scene()["all"]], 90), "the host's scene does not end")
    t.expect(len(scene()["all"]) == 1, "the other scene ended with it")
    t.phantoms.ask("watch 1 %x" % (1 << 8 | 3 << 4))
    t.expect(t.until(lambda: not scene()["all"], 15), "the second scene does not end")


def same(t, g, after):
    """What this game has is what the table says. A hash alone would only say that something is not."""
    last = {}

    def equal():
        last.update(t.ask(g, "campaign hash"))
        return last["here"] == last["table"]
    if not t.until(equal, 20):
        t.expect(False, "after %s the game is not the table in %s: %s" % (after, [k for k in last["here"] if last["here"][k] != last["table"][k]], str(t.ask(g, "campaign missions differ"))[:800]))


def order_by(t, g, n):
    """An order for lost cargo, made up by the game of player 2: its number, once it runs at the host."""
    me = [p for p in t.phantoms.all() if p["n"] == 2][0]["id"]
    name = int(KINDS[0], 16)
    homes = lambda: t.ask(g, "campaign facilities")["households"]
    t.need(t.until(homes, 20), "the facilities are not read")          # some seconds after the world began
    home = homes()[0]["id"]
    home -= home >> 31 << 32
    order = 0x710000000 | me << 24 | n
    ask(t, 2, ASK_LOST, struct.pack("<QH2xiiI8xQ8x4f16x", order | 1 << 52, t.ask(g, "status")["game_state"]["area"], home, 0, name, 0, YARD[0], YARD[1], YARD[2], 1.0))
    here = lambda: next((o for o in t.ask(g, "campaign lost")["orders"] if o["id"] == "%016x" % order), None)
    t.need(t.until(lambda: here() and here()["run"] in (20, 90, 100) and here()["shared"], 20), "the host does not make the order: %s, %s" % (here(), t.ask(g, "campaign lost")))
    t.say("made: %s" % here())
    return order


def forgotten(t, g):
    """A load takes an order along that is newer than the save. It must not run on in the table."""
    made = lambda: t.ask(g, "status")["transfer"]
    n = made()["serial"]
    t.need(t.until(lambda: t.ask(g, "save")["ok"], 20) and t.until(lambda: made()["serial"] > n and made()["make"] == "idle", 60), "the host cannot save")
    order = order_by(t, g, 9)
    before = t.play.state(g)["serial"]
    t.need(t.ask(g, "save load")["ok"], "the save cannot be loaded")
    t.need(t.until(lambda: t.play.state(g)["serial"] > before and t.play.in_world(g), 120), "the host is not back")
    time.sleep(6)
    t.expect("%016x" % order not in [o["id"] for o in t.ask(g, "campaign lost")["orders"]], "the order is still there after the load")
    t.say("gone: %d" % count(t, g, "lost_orders_gone"))


def lost_cargo(t, g):
    order = order_by(t, g, 5)
    here = lambda: next((o for o in t.ask(g, "campaign lost")["orders"] if o["id"] == "%016x" % order), None)
    t.expect(t.until(lambda: t.phantoms.ask("object 1 %x" % (75 << 56 | order))["data"], 10), "the other players do not hear what it is made of")
    t.shot("lost")
    t.ask(g, "campaign cancel %x" % order)
    t.expect(t.until(lambda: not here() or here()["run"] not in (20, 90, 100), 15), "it does not end")
    t.expect(t.until(lambda: not t.phantoms.ask("object 1 %x" % (75 << 56 | order))["data"], 15), "it stays in the table")


def test(t):
    g = t.games[0]
    line_up(t)
    t.say("lost orders gone with the loads before: %d" % count(t, g, "lost_orders_gone"))
    same(t, g, "the start")
    for part in (lost_cargo, two_scenes, begun_again, forgotten):
        t.say("---- " + part.__name__)
        part(t, g)
        same(t, g, part.__name__)
