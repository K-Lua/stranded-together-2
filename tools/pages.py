"""Compares the menu page objects of two games that run (host, g1)."""
import json, os, sys
import turn
def pipe(g): return [p for p in os.listdir(r"\\.\pipe") if p.startswith("st2-") and p.endswith("-" + g)][0]
def ask(g, line):
    turn.check()
    with open(r"\\.\pipe\%s" % pipe(g), "r+b", buffering=0) as f:
        f.write((line + "\n").encode()); b = b""
        while not b.endswith(b"\n"): b += f.read(1 << 20)
    return json.loads(b)
def rd(g, a, n):
    r = ask(g, "read %#x %d" % (a, n)); return bytes.fromhex(r["hex"]) if r.get("ok") else b""
q = lambda g, a: int.from_bytes(rd(g, a, 8), "little")
def pages(g):
    ui = q(g, q(g, 0x14623ebf8)); d = q(g, ui + 0x19c0); n = int.from_bytes(rd(g, ui + 0x19cc, 4), "little"); out = {}
    for i in range(n):
        b = rd(g, d + i * 0x18, 24); p = int.from_bytes(b[:8], "little")
        if p > 0x10000: out[b[8]] = rd(g, p, 0x80)
    return out
if __name__ == "__main__":
    a, b = pages("host"), pages("g1")
    for k in sorted(a):
        x, y = a[k], b.get(k, b"")
        d = [(hex(i), x[i:i+4].hex(), y[i:i+4].hex()) for i in range(0x10, min(len(x), len(y)), 4) if x[i:i+4] != y[i:i+4]]
        d = [t for t in d if not (t[1][-2:] in ("05", "04") or len(t) == 0)]
        if d: print(hex(k), "host active" if x[0x18] else "", "guest active" if y and y[0x18] else "", d[:8])
