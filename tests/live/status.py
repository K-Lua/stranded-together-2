# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""How a friend is and what he is doing stands at his name and on the map; who is not to be seen has his name where he was seen last; and what the own game says of itself is right."""
import math, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from common import *

NEEDS = dict(games=1, phantoms=4, spot="yard", minutes=6)
WORLD, LOADING, SCENE, ROOM, DEAD = 3, 2, 4, 5, 6


def test(t):
    host, ph = t.games[0], t.phantoms
    t.need(ph and t.until(lambda: len(ph.all()) == NEEDS["phantoms"] and not ph.wrong(), 40), "the phantoms are not all there: %s" % (ph and ph.wrong()))
    ids = {x["n"]: x["id"] for x in ph.all()}
    x, y, z = YARD
    t.play.put(host, x, y, z + 1, math.pi / 2)
    time.sleep(2)
    ph.ask("stand 1")
    t.play.put(host, x, y - 5, z + 1, math.pi / 2)
    time.sleep(2)
    friends = lambda: {f["who"]: f for f in t.ask(host, "friends state")["friends"]}
    labels = lambda: {n["who"]: n for n in t.ask(host, "names state")["labels"]}

    def says(what, want, seconds=6):
        """want: {phantom: what his name says after his own name}"""
        ok = t.until(lambda: all((labels().get(ids[n]) or {"text": None})["text"] == "p%d%s" % (n, w and " - " + w) for n, w in want.items()), seconds)
        t.shot(what)
        t.expect(ok, "%s: the names are %s" % (what, {k: v["text"] for k, v in labels().items()}))

    t.need(t.until(lambda: len(labels()) == 4, 15), "not all names are there: %s" % labels())
    says("well", {n: "" for n in ids})
    before = {w: l["id"] for w, l in labels().items()}
    ph.ask("vitals 1 10 20 0")                                  # half of his health
    ph.ask("vitals 2 20 8 0")                                   # a quarter of his stamina
    ph.ask("vitals 3 3 20 1")
    ph.ask("vitals 4 20 1 0")
    says("ill", {1: "", 2: "", 3: "Unconscious", 4: "Exhausted"})
    f = friends()
    t.expect([(f[ids[n]]["line"], f[ids[n]]["red"]) for n in (1, 2)] == [(0.5, True), (0.25, False)], "the lines are wrong: %s" % f)
    for n in ids:
        ph.ask("vitals %d 20 32 0" % n)
    for n, bit in ((1, 0), (2, 5), (3, 77), (4, 2)):
        ph.ask("act %d %d %d 0" % (n, WORLD, bit))
    says("busy", {1: "Delivery Terminal", 2: "Ring Terminal", 3: "Photo Mode", 4: "Menu"})
    t.expect({w: l["id"] for w, l in labels().items()} == before, "a name was made anew for another word")
    for n, phase, bit in ((1, LOADING, 24), (2, SCENE, 6), (3, ROOM, 3), (4, DEAD, 10)):
        ph.ask("act %d %d %d 0" % (n, phase, bit))
    says("gone", {1: "Loading", 2: "Cutscene", 3: "Private Room", 4: "The Seam"})
    t.expect(t.until(lambda: not [p for p in t.ask(host, "players list")["players"] if '"none"' not in str(p) and p["body"] != "none"], 5), "who is gone is still drawn")
    open_map(t, host)
    time.sleep(3.5)
    t.say("map", t.ask(host, "map state"))
    t.shot("map")
    t.play.pad(host, buttons="b", ms=150)
    time.sleep(2)
    ph.ask("act 1 %d 27 0" % WORLD)
    for n in (2, 3, 4):
        ph.ask("act %d ff -1 0" % n)
    says("back", {1: "Hot Spring", 2: "", 3: "", 4: ""})
    ph.ask("act 1 ff -1 0")

    # The own game's word for its own player.
    own = lambda: t.ask(host, "friends state")["own"]
    most = health(t, host)[1]
    t.expect(own()[0] == 32, "the player is not well at the start: %s" % own())
    p = t.play._ptr
    life = p(host, p(host, p(host, p(host, p(host, 0x14623DF40) + 0x40)) + 0x48) + 0x56E8)
    t.ask(host, "write %d %s" % (life + 0xD8, struct.pack("<f", most * 0.4).hex()))
    t.expect(t.until(lambda: abs(own()[0] - 13) <= 1, 3), "with 40 %% health the game says %s" % own())
    heal(t, host)
    t.expect(t.until(lambda: own()[0] == 32, 3), "healed, and the game says %s" % own())

    # In a hot spring he is not to be seen: what the others hear of his body says so, with the game's own state (pose, players.cpp: time, area, flags).
    game, me = p(host, 0x14623E4C0), number(t, host)
    drawn = lambda: bytes.fromhex(ph.ask("object 1 %x" % (3 << 56 | 1 << 55 | me << 40))["data"])[10] & 1
    t.expect(t.until(lambda: drawn() == 1, 5), "the others do not see the player before it")
    t.ask(host, "call 0x140b30270 %d 27" % game)
    t.expect(t.until(lambda: drawn() == 0, 4), "a player in a hot spring is seen")
    t.ask(host, "call 0x140b30310 %d 27" % game)
    t.expect(t.until(lambda: drawn() == 1, 6), "out of the hot spring he stays away")
