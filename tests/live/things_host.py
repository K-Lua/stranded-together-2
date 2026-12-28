# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The host's shelter, broken things, looks of structures and signs against two guests without a game: everything a guest does counts exactly once,
also when he says it again, when a word of his is lost, and when two do it at one moment. And it is in the host's save."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import struct, time

from common import *

NEEDS = dict(games=1, phantoms=2, spot="yard", minutes=7)
SHELTER, BROKEN, LOOKS, SIGNS = 225, 226, 227, 228
ROW = {"broken": 94 << 56, "looks": 95 << 56, "signs": 93 << 56}


def test(t):
    host, ph = t.games[0], t.phantoms
    a, b = [x["n"] for x in ph.all()]
    last = {}

    def says(who, event, body, times=1, lost=False):
        """One new word of a guest; lost: it never arrives."""
        n = last[who, event] = last.get((who, event), 0) + 1
        open_ = says.open.setdefault((who, event), [])
        open_.append((n, body))
        if lost:
            return
        for n, body in list(open_) * times:
            t.expect(ph.ask("word %d %x %d %d %s" % (who, event, open_[0][0], n, body.hex()))["ok"], "p%d cannot say it" % who)
        open_.clear()
    says.open = {}
    heard = lambda who, key: bytes.fromhex(ph.ask("object %d %x" % (who, key))["data"])

    def becomes(f, want, what):
        ok = t.until(lambda: f() == want, 8)
        time.sleep(1.2)
        t.expect(ok and f() == want, "%s: %s wanted, it is %s" % (what, want, f()))
        t.say(what, f())

    # ---- the shelter
    def animals():
        s = t.ask(host, "shelter state")
        return {(x["list"], x["species"], x["variant"]): x["n"] for x in s["animals"]}, s["ever"]
    start, ever = animals()
    places = t.ask(host, "shelter state")["places"]
    t.say("the shelter", start, ever, places)
    kind = (0x12, 1)
    brought = lambda n: struct.pack("<IIH", n, 0, 1) + struct.pack("<3Bh", 0, *kind, n)
    freed = struct.pack("<IIH", 0, 0, 1) + struct.pack("<3Bh", 0, *kind, -1)      # the game's data has no places for them, so it is only gone
    now = lambda: (animals()[0].get((0, *kind), 0) - start.get((0, *kind), 0), animals()[1] - ever)
    says(a, SHELTER, brought(1), times=4)
    becomes(now, (1, 1), "a guest brings one animal, said four times")
    says(b, SHELTER, brought(1), lost=True)
    says(b, SHELTER, brought(2))
    becomes(now, (4, 4), "another's first word is lost, and comes with the second")
    says(a, SHELTER, brought(1)); says(b, SHELTER, brought(1)); t.ask(host, "shelter bring %d %d" % kind)
    becomes(now, (7, 7), "three bring one at one moment")
    says(a, SHELTER, freed, times=2); says(b, SHELTER, freed)
    becomes(now, (5, 7), "both set one free")

    # ---- broken things
    near = lambda: {x["key"]: x for x in t.ask(host, "broken near 600")["things"]}
    whole = sorted((k for k, x in near().items() if not x["broken"] and x["remembered"] < 0), key=lambda k: near()[k]["metres"])
    t.need(len(whole) >= 3, "too few whole things near: %d" % len(whole))
    t.say("things", [near()[k] for k in whole[:3]])
    p, q, r = whole[:3]
    x, y, z = near()[p]["pos"]
    t.play.teleport(host, x + 1.5, y - 5, z)            # he looks along y
    time.sleep(3)
    t.shot("whole")
    broke = lambda key, deliveries=0: struct.pack("<B", deliveries) + (struct.pack("<QB", int(key, 16), 0) if key else b"")
    old = lambda: [(near()[k]["broken"], near()[k]["remembered"] >> 1) for k in (p, q, r)]
    says(a, BROKEN, broke(p), times=3); says(b, BROKEN, broke(q))
    becomes(old, [(True, 0), (True, 0), (False, -1)], "each guest broke one")
    time.sleep(1.5)
    t.shot("two_broken")
    says(a, BROKEN, broke(None, 1), times=3)
    says(b, BROKEN, broke(r, 1))
    becomes(old, [(True, 2), (True, 2), (True, 1)], "two deliveries, one of them said three times; the third thing broke between them")

    # ---- looks
    made = t.need(t.ask(host, "structures build postbox 9").get("id"), "no postbox")
    look = lambda: t.ask(host, "looks show %d" % made)["looks"]["is"][:2]
    t.need(t.until(lambda: t.ask(host, "looks show %d" % made)["ok"], 30), "the postbox does not come")
    time.sleep(4)
    used = {k: sorted({x["is"][k] for x in t.ask(host, "looks state")["looks"] if x["is"][k]}) for k in (0, 1)}
    t.say("values in use", used, "the postbox has", look())
    if t.expect(len(used[0]) >= 2 and used[1], "too few values are known: %s" % used):
        choose = lambda kind, value, on=1: struct.pack("<IBBI", made, kind, on, value)
        t.shot("postbox")
        says(a, LOOKS, choose(0, used[0][0])); says(b, LOOKS, choose(1, used[1][0]), times=2)
        becomes(look, [used[0][0], used[1][0]], "one chose the hologram, the other the music")
        says(b, LOOKS, choose(0, used[0][1]))
        becomes(look, [used[0][1], used[1][0]], "another hologram")
        time.sleep(3)
        t.shot("postbox_hologram")
        says(a, LOOKS, choose(0, 0, 0))
        becomes(look, [None, used[1][0]], "no hologram")

    # ---- signs
    state = lambda: t.ask(host, "signs state")
    s = state()
    t.say("signs", {k: s[k] for k in ("n", "put_up", "whose", "level_types")})
    kinds = [k for k in s["level_types"] if k >= 0x29] or [0x29, 0x2A, 0x2B]
    k1, k2 = kinds[0], kinds[-1] if len(kinds) > 1 else kinds[0] + 1
    x, y, z = t.play.pos(host)[:3]
    area = t.play.state(host)["area"] if "area" in t.play.state(host) else t.ask(host, "status")["world"]["area"]
    sign = lambda kind, dx, dy, there=1: struct.pack("<BBH3d9f", there, kind, area, x + dx, y + dy, z, 1, 0, 0, 0, 1, 0, 0, 0, 1)
    count = lambda: (state()["n"] - s["n"], state()["put_up"] - s["put_up"])
    says(a, SIGNS, sign(k1, -1, 4), times=3)
    becomes(count, (1, 0), "a guest puts up a sign, said three times")
    says(b, SIGNS, sign(k2, 2, 4), lost=True)
    says(b, SIGNS, sign(k1, 4, 6)); says(a, SIGNS, sign(k2, -3, 6)); t.ask(host, "signs put %d 8" % k1)
    becomes(count, (5, 1), "a lost word, two guests and the host at one moment; only the host's own counts as his work")
    time.sleep(2)
    t.shot("signs")
    says(a, SIGNS, sign(k1, 4, 6, 0)); says(b, SIGNS, sign(k1, 4, 6, 0))
    becomes(count, (4, 1), "both take the same one away")

    # ---- what the guests heard, and the save
    t.expect(len(heard(a, ROW["broken"] | 129)) > 10 and heard(a, ROW["broken"] | 129) == heard(b, ROW["broken"] | 129), "they do not have the shelter's row")
    t.expect(heard(a, ROW["signs"]) == heard(b, ROW["signs"]) != b"", "they do not have the signs' sum")
    t.expect(len(heard(b, ROW["looks"] | made)) == 33, "they do not have the postbox's looks")
    stand = lambda: sorted((x["type"], x["area"], *(round(v) for v in x["at"][:2])) for x in state()["signs"])      # a load puts them down on the ground
    before = animals(), [near()[k]["broken"] for k in (p, q, r)], look(), stand()
    save_and_load(t)
    after = animals(), [near()[k]["broken"] for k in (p, q, r) if k in near()], look(), stand()
    for what, u, v in zip(("shelter", "broken things", "looks", "signs"), before, after):
        t.expect(u == v, "the load changed the %s: %s, before %s" % (what, v, u))
    t.say("after the load", after[0], after[1], after[2], len(after[3]))
    says(a, SHELTER, brought(1))
    becomes(lambda: animals()[0].get((0, *kind), 0) - before[0][0].get((0, *kind), 0), 1, "a word after the load counts, too")
    t.shot("after_load")
    f = t.ask(host, "status")["features"]
    t.say({n: f[n]["counters"] for n in ("shelter", "broken", "looks", "signs")})
    settled(t, "the shared things")
