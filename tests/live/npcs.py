# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Puts an enemy of any kind into a game, the way the game's own spawn points do: from its setup in the archive, with a name of our choice.
For the kinds that no level of the finished save has (docs/re/enemies.md, 9)."""
import struct, time, uuid

# kind: (a root that brings it into memory, its SpawnSetup)
SETUPS = {
    "higgs": ("a9c46729-07fc-5941-8299-2e744ad52e7d", "6e562df0-5990-f242-9602-bae0e4563187"),
    "mech_octopus": ("d6090fde-93ab-e34d-a536-809f421aaf41", "6ac2ab4e-65cc-9b4d-b8fb-992adbf5e74e"),
    "red_samurai": ("87a3291e-3713-684a-93a7-fc0d628b4225", "023a8e39-a44e-7a4b-bf1a-06ae62304f17"),
    "neil": ("7d46367e-5283-9040-8c11-d7f48bf49741", "68bae0e9-2136-ec45-87f0-6e2fdfb7c439"),
    "dron": ("a297c326-7469-6c4d-b1dc-e82adaceadc5", "cb9fbe6c-4eeb-0f47-a84f-7e2e3e51695b"),
    "mech_dog": ("a297c326-7469-6c4d-b1dc-e82adaceadc5", "ef7a9eac-1f9d-3048-a84b-9076cdc90c1f"),
    "support_hunter": ("4e43bd77-6bd1-7c4f-86f9-1edb5cc90cb5", "2029e709-6233-4048-9ab8-f3e0d8030d56"),
    "mech_bike": (None, "008ee53d-d414-6348-b041-5f133dfd5d4c"),
}
FIND, REGISTER, LOAD, STREAMING, EMPTY = 0x1426DB800, 0x1426D9AD0, 0x1426DADA0, 0x146266938, 0x14607AFD0
INFO, START, ENTITY, SYSTEM = 0x14016B4B0, 0x14016C0E0, 0x140178320, 0x14623E9C8


def _guid(u):
    return uuid.UUID(u).bytes_le.hex()


def _call(t, g, f, *a):
    r = t.ask(g, "call 0x%x %s" % (f, " ".join("0x%x" % x for x in a)))
    return int(r["rax"], 16) if r.get("ok") else 0


def ready(t, g, kind, seconds=40):
    """The setup's address in this game once it is loaded, or 0."""
    root, setup = SETUPS[kind]
    m = t.play._scratch(g) + 0x800
    t.ask(g, "write 0x%x %s" % (m, _guid(setup)))
    find = lambda: _call(t, g, FIND, 0, m)
    if find() or not root:
        return find()
    ref = _call(t, g, 0x1400A19D0, 0x40)                    # the engine keeps the reference's address: memory of its own
    t.ask(g, "write 0x%x %s" % (ref, bytes(0x20).hex()))
    t.ask(g, "write 0x%x %s" % (m + 0x10, _guid(root)))
    mgr = t.play._ptr(g, STREAMING)
    _call(t, g, REGISTER, mgr, ref, EMPTY, m + 0x10)
    _call(t, g, LOAD, mgr, ref, 7)
    return t.until(find, seconds) or 0


def spawn(t, g, kind, name, x, y, z):
    """name: a uuid, which becomes the entity's identity. Like everything a game makes in the middle of play it has no spawn point's name."""
    setup = ready(t, g, kind)
    if not setup:
        return False
    m = t.play._scratch(g) + 0x900
    t.ask(g, "write 0x%x %s" % (m, (bytes(0x40) + struct.pack("3d9f", x, y, z, 1, 0, 0, 0, 1, 0, 0, 0, 1) + bytes(4) + bytes(0x10)).hex() + _guid(name)))
    _call(t, g, INFO, m, m + 0x40, setup, m + 0x80, m + 0x90)
    info = t.play._ptr(g, m)
    if not info:
        return False
    n = struct.unpack("<i", bytes.fromhex(t.ask(g, "read 0x%x 4" % (info + 8))["hex"]))[0]
    t.ask(g, "write 0x%x %s" % (info + 8, struct.pack("<i", n + 1).hex()))   # ours to look at afterwards
    _call(t, g, START, info, 0)
    t.ask(g, "write 0x%x %s" % (m + 0xB0, _guid(name)))
    return bool(t.until(lambda: _call(t, g, ENTITY, 0, m + 0xB0), 15))


def shield(t, g, on=True):
    """This player takes no harm, by the game's own counter (docs/re/player-entity.md, 8)."""
    system = t.play._ptr(g, SYSTEM)
    n = struct.unpack("<i", bytes.fromhex(t.ask(g, "read 0x%x 4" % (system + 0x2264F8))["hex"]))[0]
    t.ask(g, "write 0x%x %s" % (system + 0x2264F8, struct.pack("<i", max(0, n + (1 if on else -1))).hex()))
