# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One garage for everybody: a guest stores the host's bike and it survives a load, of two who take it at one moment one gets it, and a recycled one is gone for all."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=9)


def garage(t, g, line=""):
    return t.ask(g, ("garage " + line).strip())


def kept(t, g):
    """What is in the garages, by its number in the session."""
    return {x["id"]: x for x in garage(t, g, "list")["list"] if x["state"] in ("stored", "on the train", "sent", "of others")}


def equal(t, what, n=None, seconds=20):
    """The same vehicles in the garages of every game, in the host's table, and nothing left open."""
    def ok():
        s = [garage(t, g) for g in t.games]
        return len({(x["hash"], x["rows_hash"], x["kept"]) for x in s}) == 1 and all(x["kept"] == x["rows"] and not x["unanswered"] and not x["leaving"] for x in s) and (n is None or s[0]["kept"] == n)
    if t.until(ok, seconds):
        return True
    t.say("%s: %s" % (what, [{k: v for k, v in garage(t, g).items() if k != "list"} for g in t.games]))
    return t.expect(False, "the garages differ after %s (%s vehicles expected)" % (what, n))


def go(t, metres=9):
    """Everybody to a garage: where its elevator is."""
    host = t.games[0]
    places = garage(t, host, "places")["places"]
    t.say("garages: %s" % places[:12])
    at = garage(t, host, "where")
    for p in places[:4]:
        if at["ok"]:
            break
        t.together(lambda g: t.play.teleport(g, p["x"] + 6 + 4 * t.games.index(g), p["y"] + 6, p["z"] + 1))
        time.sleep(8)
        at = t.until(lambda: (lambda r: r if r["ok"] else None)(garage(t, host, "where")), 20) or at
    t.need(at["ok"], "no garage found: %s" % at)
    t.say("the garage: %s" % at)

    t.together(lambda g: t.play.put(g, *seen_from(t, g, at, metres + 3 * t.games.index(g))))      # the elevator in every picture
    time.sleep(5)
    t.need(everywhere(t, lambda g: garage(t, g, "where").get("place") == at["place"], 20), "not everybody knows this garage")
    return at


def on_lift(t, g, kind="bike"):
    """A new vehicle of this player on the elevator: its key."""
    key = t.need(spawn(t, g, kind, 9), "no %s" % kind)
    time.sleep(4)
    return key


def menu(t, g, *deeds, place=""):
    """The garage's menu in this game: opened, the deeds done with the record each one picks, and closed. False: one was not possible."""
    if not t.expect(garage(t, g, "begin %s" % place)["ok"], "%s cannot open the garage" % g):
        return False
    time.sleep(1)
    ok = True
    for what, pick in deeds:
        x = next((x for x in garage(t, g, "list")["list"] if pick(x)), None)
        ok = t.expect(x and garage(t, g, "%s %d" % (what, x["n"]))["ok"], "%s cannot %s: %s" % (g, what, garage(t, g, "list")["list"])) and ok
        time.sleep(2)
    t.shot("garage_menu_" + g)
    ok = t.expect(t.until(lambda: garage(t, g, "close").get("closed"), 15), "the garage of %s does not close" % g) and ok
    return ok


def alive(t, g):
    return {k for k, x in rows(t, g).items() if not x["gone"]}


def at_lift(t, g, at, kind="bike"):
    return [x for x in t.ask(g, "vehicles near 60")["near"] if x["kind"] == kind and math.dist((x["x"], x["y"]), (at["x"], at["y"])) < 25]


def test(t):
    host, guest = t.games[0], t.games[1]
    t.expect(everywhere(t, lambda g: garage(t, g)["settled"], 30), "a garage was never compared")
    n = garage(t, host)["kept"]
    equal(t, "the load", n)
    at = go(t)

    # The host's bike, stored by a guest.
    key = on_lift(t, host)
    t.expect(everywhere(t, lambda g: rows(t, g).get(key, {}).get("here"), 20), "the guest has no copy of the bike")
    t.shot("garage_before")
    old = set(kept(t, host))
    menu(t, guest, ("store", lambda x: x["state"] == "out" and x["kind"] == 2))
    equal(t, "the guest stored the host's bike", n + 1)
    t.expect(everywhere(t, lambda g: rows(t, g)[key]["gone"] and not rows(t, g)[key]["here"], 20), "the stored bike still stands in the world: %s" % [rows(t, g).get(key) for g in t.games])
    mine = t.need(next(iter(set(kept(t, host)) - old), None), "the bike is nowhere")
    t.shot("garage_stored")

    save_and_load(t)
    equal(t, "the load with it", n + 1, 40)
    t.expect(everywhere(t, lambda g: not at_lift(t, g, at), 10), "the stored bike is in the world after the load")
    now = {k for k, x in kept(t, host).items() if x["place"] == at["place"] and x["kind"] == 2}
    t.need(now, "it is not in the garage after the load")
    pick = sorted(now)[-1]

    # Both take the same one at one moment.
    go(t)
    before = alive(t, host)
    t.together(lambda g: garage(t, g, "begin"))
    time.sleep(1)
    t.together(lambda g: garage(t, g, "leave %d" % next(x["n"] for x in garage(t, g, "list")["list"] if x["id"] == pick)))
    time.sleep(3)
    t.shot("garage_both_take")
    t.together(lambda g: t.expect(t.until(lambda: garage(t, g, "close").get("closed"), 15), "the garage of %s does not close" % g))
    equal(t, "both took it", n)
    new = t.until(lambda: alive(t, host) - before, 25)
    t.expect(new and len(new) == 1, "%s vehicles came out" % (new and len(new)))
    t.expect(everywhere(t, lambda g: len(at_lift(t, g, at)) == 1, 30), "bikes at the elevator: %s" % [at_lift(t, g, at) for g in t.games])
    t.expect(everywhere(t, lambda g: len(alive(t, g) - before) == 1, 10), "the tables differ")
    t.shot("garage_one_came_out")
    counters = {g: t.ask(g, "status")["features"] for g in t.games}
    t.say({g: next((f for f in (c if isinstance(c, list) else c.values()) if f.get("name") == "garage"), c.get("garage") if isinstance(c, dict) else None) for g, c in counters.items()})

    # A guest takes it apart where it stands, then one out of the garage.
    menu(t, guest, ("scrap", lambda x: x["state"] in ("out", "near") and x["kind"] == 2))
    t.expect(everywhere(t, lambda g: not at_lift(t, g, at) and not alive(t, g) - before, 20), "the recycled bike is still there: %s" % [at_lift(t, g, at) for g in t.games])
    equal(t, "recycling the one that stood there", n)
    key = on_lift(t, guest)
    menu(t, host, ("store", lambda x: x["state"] == "out" and x["kind"] == 2))
    equal(t, "the host stored the guest's bike", n + 1)
    fresh = set(kept(t, host)) - old
    menu(t, guest, ("scrap", lambda x: x["id"] in fresh))
    equal(t, "recycling the stored one", n)
    t.expect(everywhere(t, lambda g: rows(t, g).get(key, {"gone": True})["gone"], 10), "the guest's bike came back")
    settled(t, "the garage")
