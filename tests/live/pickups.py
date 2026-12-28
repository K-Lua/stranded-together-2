# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Crystals lie at the same places in all games, and who takes one takes it from nobody; the water rises and falls alike; and where the monorail's cars are."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import collections, math, struct, time

from common import *

NEEDS = dict(games=2, spot="start", minutes=9)
KIND, STATE, POS, ID = 2, 3, 0x18, 0x58         # of a record of DSCollectibleManager's pool, docs/re/world.md 9
CRYSTALS = {*range(0, 4), *range(18, 28), 52, 53, *range(58, 62)}


def memory(t, g, at, size):
    out = b""
    while len(out) < size:
        out += bytes.fromhex(t.ask(g, "read %d %d" % (at + len(out), min(1024, size - len(out))))["hex"])
    return out


def pointer(t, g, at):
    return struct.unpack("<Q", memory(t, g, at, 8))[0]


def lying(t, g):
    """{id: (kind, state, position)} of what this game has out just now."""
    m = memory(t, g, pointer(t, g, 0x14623F960) + 0xCA0, 0x800 * 0xA8)
    out = {}
    for i in range(0x800):
        r = m[i * 0xA8:(i + 1) * 0xA8]
        n = struct.unpack_from("<I", r, ID)[0]
        if n and r[STATE]:
            out[n] = (r[KIND], r[STATE], struct.unpack_from("<3d", r, POS))
    return out


def cars(t, g):
    m = pointer(t, g, 0x14623F9C8)
    n, at = struct.unpack("<i", memory(t, g, m + 0x50, 4))[0], pointer(t, g, m + 0x58)
    return [round(struct.unpack("<d", memory(t, g, at + 0xC0 * i + 0xB0, 8))[0], 1) for i in range(min(n, 64))]


def floods(t, g):
    """[phase, seconds risen, seconds fallen] of the waters that can rise in this game. Phase: 0 dry, 1 rises, 2 full, 3 falls."""
    m = pointer(t, g, 0x14623FA18)
    n, at = struct.unpack("<i", memory(t, g, m + 0x18, 4))[0], pointer(t, g, m + 0x20)
    out = []
    for i in range(min(n, 32)):
        r = memory(t, g, at + 0x28 * i, 0x28)
        if r[0]:
            out.append([struct.unpack_from("<i", r, 4)[0], r[1], *(round(v) for v in struct.unpack_from("<2f", r, 0x14))])
    return out


def test(t):
    host, guest = t.games[0], t.games[1]
    line_up(t)
    time.sleep(4)
    both = t.together(lambda g: lying(t, g))
    same = both[host].keys() & both[guest].keys()
    t.say({g: (len(x), collections.Counter((v[0], v[1]) for v in x.values()).most_common(8)) for g, x in both.items()}, "the same ids: %d" % len(same))
    t.expect(len(same) >= 0.9 * min(map(len, both.values())) and same, "the ids differ")
    away = [(i, both[host][i], both[guest][i]) for i in same if math.dist(both[host][i][2], both[guest][i][2]) > 0.5]
    t.say("the same id at two places: %d" % len(away), away[:6])
    t.expect(not any(h[0] in CRYSTALS for i, h, _ in away), "a crystal lies elsewhere")
    here = t.play.pos(guest)
    crystals = sorted((i for i in same if both[host][i][0] in CRYSTALS), key=lambda i: math.dist(both[host][i][2], here))
    t.say("crystals", [(i, both[host][i][0], [round(v, 1) for v in both[host][i][2]], both[host][i][1]) for i in crystals[:5]])
    if t.expect(crystals, "no crystals near"):
        for i in crystals[:4]:
            p = both[host][i][2]
            t.play.teleport(guest, p[0] - 2.5, p[1], p[2])
            t.play.walk_to(guest, p[0] + 1, p[1], stop=0.6, seconds=8)
            for _ in range(2):
                t.play.pad(guest, buttons="square", ms=250)
                time.sleep(0.8)
            now = t.together(lambda g: lying(t, g).get(i))
            t.say("crystal %d" % i, now)
            if now[guest] is None or now[guest][1] != both[guest][i][1]:
                t.expect(now[host] and now[host][1] == both[host][i][1], "the guest's crystal is gone for the host, too")
                break
        else:
            t.expect(False, "the guest could take none")
    for hour in (0, 4, 8, 12, 16, 20):
        t.ask(host, "weather time %d" % hour)
        time.sleep(14)
        t.say("hour %d" % hour, {g: t.ask(g, "weather hash")["hour"] for g in t.games}, t.together(lambda g: floods(t, g)))
        t.expect(t.until(lambda: len({str([(i, phase) for i, phase, *_ in floods(t, g)]) for g in t.games}) == 1, 15), "the water is not the same everywhere")
    for _ in range(3):
        t.say("cars of the monorail", t.together(lambda g: cars(t, g)))
        time.sleep(6)
