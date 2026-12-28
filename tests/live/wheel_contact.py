# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The crash at the wheels, made certain. A wheel remembers the capsule it touched last and asks it once more in its next step. First the capsule goes as
in 0.3.0, taken out of the world at once: every time a wheel asks one that is gone, and only the net of the mod keeps the game up. Then in the ways it
goes now, with its player who leaves, whose line is cut, who changes his character, who gets on: no wheel may ask. The mover is held in memory
meanwhile, so what was a moment in 0.3.0 lasts (docs/re/world.md, 5.5). A truck and a bike; the other player has no game of his own.
ST2_NET=0: without the net, and the game must crash. Only for games of one's own."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, struct, time

from common import *

NEEDS = dict(games=1, phantoms=1, spot="truck", minutes=12)
MATRIX = 0x142481AD0                        # slot 0x1D0 of PhysicsCharacterMoverRigidBody: a capsule
WHERE = 0x14247B6A0                         # PhysicsCharacterMover_GetTransform, what the mod's net answers
PLACE = 0x141F6C540                         # Vehicle_RequestTeleport
DOUBLE = (2.5 * math.cos(0.9), 2.5 * math.sin(0.9))      # where player 1 without a game stands, seen from the host (tests/phantoms.cpp)


def read(t, g, at, n=8):
    r = t.ask(g, "read 0x%x %d" % (at, n))
    return bytes.fromhex(r["hex"]) if r["ok"] else b""


def ptr(t, g, at):
    b = read(t, g, at)
    return int.from_bytes(b, "little") if len(b) == 8 else 0


def wheels(t, g, at):
    """[(hub in the vehicle's frame, touches something, the mover it touched last or 0)]"""
    a = ptr(t, g, at + 0x340)
    n = min(int.from_bytes(read(t, g, a + 0x78, 4), "little"), 8)
    b = read(t, g, ptr(t, g, a + 0x80), n * 0x100)
    weak = [int.from_bytes(b[i * 0x100 + 0x78:i * 0x100 + 0x80], "little") for i in range(n)]
    return [(struct.unpack_from("3f", b, i * 0x100 + 0x20), b[i * 0x100 + 0xED], weak[i] - 0x20 if weak[i] else 0) for i in range(n)]


def capsule(t, g, mover):
    """Is it the capsule of a body? The ground has a mover, too."""
    return ptr(t, g, ptr(t, g, mover) + 0x1D0) == int(t.ask(g, "read 0x%x 1" % MATRIX)["at"], 16)


def wake(t, g, at):
    f = int.from_bytes(read(t, g, at + 0x4F4, 4), "little") | 4
    t.ask(g, "write 0x%x %s" % (at + 0x4F4, f.to_bytes(4, "little").hex()))


def asked(t, g):
    """How often a wheel asked for something that was gone, by the log."""
    with open(os.path.join(t.play.run_dir(), g, "st2.log"), encoding="utf-8", errors="replace") as f:
        return sum(int(x.split("a wheel asked ")[1].split()[0]) for x in f if "a wheel asked " in x)


def back(t):
    """The other player is there, on his feet, as himself."""
    t.phantoms.stand(False)
    t.phantoms.ask("join 1")
    return t.until(lambda: not t.phantoms.wrong(), 30)


def lay(t, g, key, axes_, at):
    """Sets the vehicle down with its first wheel on the head of who stands at `at`. A wheel looks only downwards: who stands beside it is not touched."""
    v = int(t.play.vehicle(g, key, 100)["at"], 16)
    hub = wheels(t, g, v)[0][0]
    place = [at[i] - hub[0] * axes_[i] - hub[1] * axes_[3 + i] for i in range(2)] + [at[2] + 1.75]
    m = t.play._scratch(g) + 0x100
    t.ask(g, "write 0x%x %s" % (m, (struct.pack("3d9f", *place, *axes_) + bytes(4)).hex()))
    t.ask(g, "call 0x%x 0x%x 0x%x 0 -1" % (PLACE, v, m))
    return v


def touched(t, g, v, seconds, mover=0):
    """The capsule a wheel has under it (this one, if one is named), as soon as it has it."""
    a = ptr(t, g, v + 0x340)
    n, first = min(int.from_bytes(read(t, g, a + 0x78, 4), "little"), 8), ptr(t, g, a + 0x80)
    end, other = time.time() + seconds, set()
    while time.time() < end:
        b = read(t, g, first, n * 0x100)
        for i in range(n):
            m = int.from_bytes(b[i * 0x100 + 0x78:i * 0x100 + 0x80], "little") - 0x20
            if m == mover or m > 0 and not mover and m not in other and capsule(t, g, m):
                return m
            other.add(m)
    return 0


def contact(t, g, key, axes_, spot):
    """The other player on his feet, and a wheel on his head: (vehicle, mover, where he stands), the mover held in memory."""
    t.phantoms.stand(False)
    t.play.put(g, spot[0], spot[1], spot[2] + 0.5)
    t.need(t.until(lambda: any(p["body"].endswith(", solid") for p in t.ask(g, "players list")["players"]), 12), "his body does not become solid")
    time.sleep(1)
    t.phantoms.stand(True)
    h = t.play.pos(g)
    at = (h[0] + DOUBLE[0], h[1] + DOUBLE[1], h[2])
    m = 0
    for _ in range(6):                      # once to learn which mover is his, and once more to act while it is touched
        v = lay(t, g, key, axes_, at)
        if not m:
            m = touched(t, g, v, 2)
            if m:
                count = int.from_bytes(read(t, g, m + 8, 4), "little")
                t.ask(g, "write 0x%x %s" % (m + 8, (count + 1).to_bytes(4, "little").hex()))
                time.sleep(1)
        elif touched(t, g, v, 2, m):
            return v, m, at
    return None


def gone(t, g, m):
    return ptr(t, g, m + 0xD8) == 0


def test(t):
    host = t.games[0]
    net = os.environ.get("ST2_NET", "1") != "0"
    if net:
        truck = the_truck(t)
    else:                                   # games of one's own begin where the save does
        t.play.teleport(host, YARD[0] + 4, YARD[1] + 10, YARD[2])
        t.play.put(host, YARD[0] + 4, YARD[1] + 10, YARD[2] + 0.5, math.pi / 2)
        time.sleep(2)
        truck = t.need(spawn(t, host, "truck", 9), "no truck")
    r = (1, 0, 0, 0, 1, 0, 0, 0, 1)
    spot = (YARD[0] - 4.9, YARD[1] + 19.2, YARD[2])             # free and level, to all sides
    for kind in ("truck", "bike") if net else ("truck",):
        key = truck
        if kind == "bike":
            t.ask(host, "vehicles remove " + truck)
            key = t.need(spawn(t, host, "bike", 6), "no bike")
            time.sleep(3)
        # as 0.3.0: gone while the wheel is on it. What taking it off does (0x142482690) is to empty this field, which is put back after a moment
        for n in range(3):
            t.need(back(t), "the other player is not there")
            v, m, at = t.need(contact(t, host, key, r, spot), "no wheel of the %s touches him" % kind)
            before = asked(t, host)
            if not net:
                mine = where(t, host, m)
                bare(t, host)
                game = where(t, host, m)
                t.say("a living capsule: the mod's answer", mine, "the game's", game)
                t.expect(all(abs(a - b) < 0.001 for a, b in zip(mine, game)), "the mod answers something else than the game")
            lay(t, host, key, r, at)
            t.need(touched(t, host, v, 2, m), "it does not touch him a second time")
            seen = read(t, host, m + 0x71, 1)       # what looks after trigger zones (0x142445270) asks a mover the same, unless this bit is off: only the wheel is to ask
            t.ask(host, "write 0x%x %02x" % (m + 0x71, seen[0] & ~1))
            time.sleep(0.05)
            body = read(t, host, m + 0xD8)
            t.ask(host, "write 0x%x %s" % (m + 0xD8, bytes(8).hex()))
            wake(t, host, v)
            time.sleep(0.3)
            t.expect(net, "without the net the game is still there")
            t.ask(host, "write 0x%x %s" % (m + 0xD8, body.hex()))
            t.ask(host, "write 0x%x %s" % (m + 0x71, seen.hex()))
            told = t.until(lambda: asked(t, host) - before, 3)
            t.say("%s, as 0.3.0, %d: a wheel asked %s times for a capsule that is gone" % (kind, n, told or 0))
            t.expect(told, "%s: the old fault did not come" % kind)
        # as it goes now
        for way in ("leave 1", "crash 1", "model 1 higgs", "seat 1 %s" % key, "leave 1", "model 1 sam", "crash 1"):
            what = "%s, %s" % (kind, way.split()[0])
            t.need(back(t), "the other player is not there")
            v, m, at = t.need(contact(t, host, key, r, spot), "%s: no wheel touches him" % what)
            before = asked(t, host)
            t.shot("at_%s_%s" % (kind, way.split()[0]))
            lay(t, host, key, r, at)
            touched(t, host, v, 2, m)
            t.phantoms.ask(way)
            begin = laid = time.time()
            last = took = 0
            while time.time() < begin + (16 if way.startswith("crash") else 5):
                wake(t, host, v)
                if any(x == m for _, _, x in wheels(t, host, v)):
                    last = time.time()
                if gone(t, host, m):
                    took = time.time()
                    break
                if time.time() - laid > 1.2:            # it slid off him: once more
                    laid = time.time()
                    lay(t, host, key, r, at)
            for _ in range(8):
                wake(t, host, v)
                time.sleep(0.1)
            n = asked(t, host) - before
            t.say("%s: deleted %s, a wheel touched him until %.1f s after it, asked for him when he was gone: %d times" % (what, "%.1f s after it" % (took - begin) if took else "not", last - begin if last else -1, n))
            t.expect(n == 0, "%s: a wheel asked for a capsule that is gone" % what)
            t.expect(took or way.startswith("seat"), "%s: his body was never taken away, so this proves nothing" % what)
            if way.startswith("seat"):
                t.phantoms.ask("left 1 %s" % key)
                t.until(lambda: rows(t, host)[key]["driver"] == -1, 10)


def where(t, g, m):
    """What a wheel is told about this capsule: place and axes."""
    at = t.play._scratch(g) + 0x200
    t.ask(g, "call 0x%x 0x%x 0x%x 0" % (WHERE, m, at))
    return struct.unpack("3d9f", read(t, g, at, 60))


def bare(t, g):
    """The game's own function again, without the mod's look."""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools", "re"))
    import ctypes
    from dsre import DS
    k = ctypes.WinDLL("kernel32")
    k.GetModuleHandleW.restype = k.GetProcAddress.restype = ctypes.c_void_p
    k.GetProcAddress.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    protect = k.GetProcAddress(k.GetModuleHandleW("kernel32.dll"), b"VirtualProtect")
    t.need(t.ask(g, "call 0x%x 0x%x 16 0x40 0x%x" % (protect, WHERE, t.play._scratch(g)))["rax"] == "1", "the code cannot be written")
    t.need(t.ask(g, "write 0x%x %s" % (WHERE, DS.load().rd(WHERE, 16).hex()))["ok"], "not written")
