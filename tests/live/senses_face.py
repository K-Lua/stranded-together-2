# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One game and the test body, close up: its face blinks and its mouth opens (measured at the joints), hits show on its chest, plants bend under it."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, struct, time, uuid

from common import *
from senses_alone import BODY, NEAR, body, in_view, senses, show

NEEDS = dict(games=1, spot="yard", minutes=5)
CHARACTERS = ("tomorrow", "sam", "fragile", "deadman")
HITS = dict(blood="1e9bfbc15383084ab69f0a270fcaa270", guard="572c009b05f0964a80b2523c3ed86598", drag="b4c0888ea8c2424f93d24470254850dd")
BLINK, JAW = 10, 142


def read(t, g, at, n):
    return bytes.fromhex(t.ask(g, "read %d %d" % (at, n))["hex"])


def ptr(t, g, at):
    return struct.unpack("<Q", read(t, g, at, 8))[0]


def channels(t, g, face):
    return struct.unpack("<173f", read(t, g, ptr(t, g, face + 0x60 + 0x118), 692))


def joints(t, g, face):
    """The places of a face's joints as its first one sees them: a head that moves changes nothing."""
    model = ptr(t, g, ptr(t, g, face + 0x48) + 0xC8)
    pose = model + 0xD0 + (struct.unpack("<I", read(t, g, model + 0x230, 4))[0] & 1) * 0xB0
    at, end = struct.unpack("<2Q", read(t, g, pose + 0x40, 16))
    raw = read(t, g, at, end - at)
    m = [struct.unpack_from("<12f", raw, i) for i in range(0, len(raw) - 47, 48)]
    r = m[0]
    return [tuple(sum(r[4 * k + i] * (j[4 * k + 3] - r[4 * k + 3]) for k in range(3)) for i in range(3)) for j in m]


def moved(a, b):
    """How many joints are more than 2 mm elsewhere, and the farthest in mm."""
    d = [math.dist(x, y) * 1000 for x, y in zip(a, b)]
    return sum(x > 2 for x in d), round(max(d), 1)


def face(t, g, who):
    if not t.expect(show(t, g, who, NEAR) and t.until(lambda: int(body(t, g)["face"], 16), 20), "%s has no face" % who):
        return
    f = int(body(t, g)["face"], 16)
    blinks, shut, begin = 0, False, time.time()
    while time.time() - begin < 10:
        now = channels(t, g, f)[BLINK] > 0.5
        blinks += now and not shut
        shut = now
    closed = joints(t, g, f)
    time.sleep(0.2)
    alone = moved(closed, joints(t, g, f))
    t.shot("shut_" + who)
    senses(t, g, "mouth 1")
    time.sleep(0.4)
    jaw, wide = channels(t, g, f)[JAW], moved(closed, joints(t, g, f))
    t.shot("open_" + who)
    senses(t, g, "mouth 0")
    t.say("%s: %d blinks in 10 s, jaw %.2f; joints moved by themselves %s, by the mouth %s" % (who, blinks, jaw, alone, wide))
    t.expect(blinks >= 1, "%s does not blink" % who)
    t.expect(wide[0] > alone[0] + 10 and wide[1] > 8, "%s: the mouth stays shut" % who)


def test(t):
    g = t.games[0]
    in_view(t, g)
    t.ask(g, "gear only none")
    for who in CHARACTERS:
        face(t, g, who)

    t.need(show(t, g, "sam", BODY), "the test body is not there")
    for name, what in HITS.items():
        raw = uuid.UUID(what).bytes_le
        for i in range(3):
            r = senses(t, g, "effect %x %x" % (int.from_bytes(raw[:8], "little"), int.from_bytes(raw[8:], "little")))
            time.sleep(0.05 + 0.1 * i)
            t.shot("%s_%d" % (name, i))
            time.sleep(0.8)
        t.expect(r["ok"], "%s: %s" % (name, r))
    t.ask(g, "gear only all")

    # Into the grass behind the yard: with the body beside Sam, and without it.
    t.play.pad(g, ly=1.0, ms=6000)
    time.sleep(1.5)
    t.shot("grass_with")
    t.ask(g, "players echo off")
    time.sleep(2)
    t.shot("grass_without")
    t.say("Sam at %s" % (t.play.pos(g),))
