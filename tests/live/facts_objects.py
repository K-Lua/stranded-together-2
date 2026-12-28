# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The facts of single objects (all that a save has besides the two contexts the mod shares) are the same in both games, also after orders, buildings, vehicles and a load."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time
from common import *

NEEDS = dict(games=2, spot="yard", minutes=6)
DB, GLOBAL, GOALS = 0x1462473C8, 0x1433FC0A8, 0x1432A1FF8
LAYOUT = {"bool": (0x48, 0x18, 1, 0x11, 0x14), "int": (0x18, 0x1C, 4, 0x14, 0x18), "enum": (0x00, 0x28, 16, 0x20, 0x24), "float": (0x30, 0x1C, 4, 0x14, 0x18)}


def test(t):
    host, guest = t.games
    ptr = t.play._ptr
    rd = lambda g, at, n: b"".join(bytes.fromhex(t.ask(g, "read %d %d" % (at + i, min(n - i, 0x20000)))["hex"]) for i in range(0, n, 0x20000))

    def facts(g):
        db = ptr(g, DB)
        shared = {rd(g, GLOBAL, 16), rd(g, GOALS, 16)}
        s, n, cap = struct.unpack("<QII", rd(g, db + 0x20, 16))
        b = rd(g, s, cap * 0x14) if s and cap else b""
        saved = {b[i * 20 + 4:i * 20 + 20] for i in range(cap) if struct.unpack_from("<I", b, i * 20)[0]}
        e, n2, cap2 = struct.unpack("<QII", rd(g, db + 0x10, 16))
        b = rd(g, e, cap2 * 0x20)
        out, all_ctx = {}, 0
        for i in range(cap2):
            key, obj, mark = b[i * 32:i * 32 + 16], *struct.unpack_from("<QI", b, i * 32 + 16)
            if not mark:
                continue
            all_ctx += 1
            if key not in saved or key in shared:
                continue
            c = rd(g, obj, 0x68)
            for kind, (at, size, width, flags, hash_) in LAYOUT.items():
                es, _, ec = struct.unpack_from("<QII", c, at + 8)
                eb = rd(g, es, ec * size) if es and 0 < ec < 1 << 16 else b""
                for k in range(len(eb) // size):
                    x = eb[k * size:(k + 1) * size]
                    if struct.unpack_from("<I", x, hash_)[0]:
                        out[key.hex() + " " + kind + " " + x[:16].hex()] = (x[16:16 + width].hex(), x[flags])
            if not any(k.startswith(key.hex()) for k in out):
                out[key.hex() + " empty"] = ("", 0)
        return dict(contexts=all_ctx, saved=len(saved), facts=out)

    def compare(what):
        f = {g: facts(g) for g in t.games}
        a, b = f[host]["facts"], f[guest]["facts"]
        t.say(what, {g: (f[g]["contexts"], f[g]["saved"], len(f[g]["facts"])) for g in t.games})
        differ = [(k, a.get(k), b.get(k)) for k in sorted(a.keys() | b.keys()) if a.get(k) != b.get(k)]
        t.expect(a and not differ, "%s: %d of %d differ: %s" % (what, len(differ), len(a), differ[:20]))
        return f

    first = compare("at the start")
    for g, order in ((host, "0000010100000014"), (guest, "0000010100000046")):
        t.until(lambda: t.ask(g, "campaign start " + order)["ok"], 15)
        time.sleep(3)
        t.until(lambda: t.ask(g, "campaign success " + order)["ok"], 15)
        time.sleep(3)
    for g in t.games:
        t.ask(g, "structures build postbox 8")
        spawn(t, g, "truck", 12)
    time.sleep(8)
    second = compare("after orders, buildings, vehicles")
    for g in t.games:
        a, b = first[g]["facts"], second[g]["facts"]
        t.say(g + " moved", [(k, a.get(k), b.get(k)) for k in sorted(a.keys() | b.keys()) if a.get(k) != b.get(k)][:40])
    save_and_load(t)
    compare("after a load")
