"""Byte signatures for the game's functions and globals that the mod uses.

Every name used in native/mod as  {"<feature>", "<Name>"}  is looked up in tools/re/bindings/*.json (name -> address in the build that
was analysed) and written to native/mod/bindings.gen.inc as: name, address, signature, and for things that have no signature of their own
(globals, tiny functions) the instruction that refers to them. The mod checks the address first, which costs nothing, and searches for
the signature only when the game was updated.

  python tools/re/genbindings.py [--all]      --all: every known binding, to see which cannot be signed
"""
import glob, json, os, pickle, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capstone
from dsre import DS, CACHE

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ds = DS.load()
_, TVA, TVS, _, _ = ds.sec(".text")
TEXT = ds.rd(TVA, TVS)
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = True


def tokens(va, n):
    """At least n bytes of code from va; None where an address is encoded."""
    out = []
    for ins in md.disasm(ds.rd(va, n + 32), va):
        b, wild = list(ins.bytes), set()
        if len(b) == 5 and b[0] in (0xE8, 0xE9):
            wild = {1, 2, 3, 4}
        elif len(b) == 6 and b[0] == 0x0F and 0x80 <= b[1] <= 0x8F:
            wild = {2, 3, 4, 5}
        elif "rip" in ins.op_str and ins.disp_offset:
            wild = {ins.disp_offset + i for i in range(4)}
        out += [None if i in wild else x for i, x in enumerate(b)]
        if len(out) >= n:
            break
    return out


def unique(va):
    """The shortest signature that occurs once, or None."""
    for n in (12, 16, 24, 32, 48, 64, 96, 128):
        t = tokens(va, n)
        if len(t) < 5:
            return None
        while t and t[-1] is None:
            t.pop()
        # (?=...): code that repeats itself may match again before the first match ends.
        rx = re.compile(b"(?=" + b"".join(b"." if x is None else re.escape(bytes([x])) for x in t) + b")", re.S)
        hits = []
        for m in rx.finditer(TEXT):
            hits.append(m.start())
            if len(hits) > 1:
                break
        if hits == [va - TVA]:
            return " ".join("??" if x is None else "%02X" % x for x in t)
    return None


def through(va):
    """(signature, offset of the 4-byte displacement, offset of the next instruction) of code that refers to va."""
    seen = 0
    for src in sorted(set(ds.code_refs(va) + ds.callers(va))):
        ins = next(md.disasm(ds.rd(src, 16), src), None)
        if ins is None:
            continue
        b = ins.bytes
        off = 1 if b[0] in (0xE8, 0xE9) and len(b) == 5 else ins.disp_offset
        if not off or src + len(b) + ds.i32(src + off) != va:
            continue
        s = unique(src)
        if s:
            return s, off, len(b)
        # The reference alone is not unique: with the start of its function in front it may be.
        f = ds.func_of(src)
        if f and src - f[0] <= 100:
            s = unique(f[0])
            if s and len(s.split()) >= src - f[0]:
                return s, src - f[0] + off, src - f[0] + len(b)
        seen += 1
        if seen > 60:
            break
    return None


def main():
    known = {}
    for f in sorted(glob.glob(os.path.join(ROOT, "tools/re/bindings/*.json"))):
        for b in json.load(open(f, encoding="utf-8")):
            va = int(b["va"], 16)
            if b["name"] in known:
                if known[b["name"]][0] != va:
                    print("%s: %#x and %#x, the first is used" % (b["name"], known[b["name"]][0], va))
                continue
            known[b["name"]] = (va, b["kind"])
    used = {}
    if "--all" in sys.argv:
        used = {n: "all" for n in known}
    else:
        for f in glob.glob(os.path.join(ROOT, "native/mod/**/*.[ch]pp"), recursive=True):
            for feature, name in re.findall(r'\{"(\w+)", "(\w+)"\}', open(f, encoding="utf-8").read()):
                used[name] = feature
    cache_file = os.path.join(CACHE, "signatures.pkl")
    cache = pickle.load(open(cache_file, "rb")) if os.path.exists(cache_file) else {}
    lines, bad = [], []
    for name in sorted(used):
        if name not in known:
            bad.append("%s: not in tools/re/bindings" % name)
            continue
        va, kind = known[name]
        if va not in cache:
            direct = unique(va) if TVA <= va < TVA + TVS else None
            cache[va] = (direct, 0, 0) if direct else through(va)
        if not cache[va]:
            bad.append("%s: no signature" % name)
            lines.append('{"%s", 0x%X, "", 0, 0},' % (name, va - ds.base))
            continue
        lines.append('{"%s", 0x%X, "%s", %d, %d},' % ((name, va - ds.base) + cache[va]))
    # Several people may run this at once: write beside, then replace.
    tmp = "%s.%d" % (cache_file, os.getpid())
    with open(tmp, "wb") as o:
        pickle.dump(cache, o)
    os.replace(tmp, cache_file)
    if "--all" not in sys.argv:
        out = os.path.join(ROOT, "native/mod/bindings.gen.inc")
        text = "// Written by tools/re/genbindings.py: name, address in the known build, signature, offsets of a reference.\n" + "\n".join(lines) + "\n"
        if not os.path.exists(out) or open(out).read() != text:
            tmp = "%s.%d" % (out, os.getpid())
            open(tmp, "w", newline="\n").write(text)
            os.replace(tmp, out)
    print("%d bindings, %d problems" % (len(lines), len(bad)))
    print("\n".join(bad))


main()
