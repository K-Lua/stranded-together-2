"""Type database of DS2.exe: MSVC classes with their vtables, and Decima RTTI types with fields and message handlers.

  python tools/re/ds2db.py build                 rebuild .cache/ds2db.pkl (also done on first use, or when the exe changes)
  python tools/re/ds2db.py type  DSBaggage       fields (own + inherited), bases, handlers of one Decima type
  python tools/re/ds2db.py types REGEX           Decima types matching
  python tools/re/ds2db.py derives ROOT [REGEX]  Decima types that derive from ROOT
  python tools/re/ds2db.py cls   DSPlayerMover   MSVC class: vtables, slots, what overrides the base's slot
  python tools/re/ds2db.py vt    0x14...         which class owns this vtable address / which slots hold this function
  python tools/re/ds2db.py who   0x14...         names for an address: vtable slots, handlers, exports, callers
  python tools/re/ds2db.py exp   REGEX           exported script symbols
  python tools/re/ds2db.py str   REGEX           strings with the functions that use them
  python tools/re/ds2db.py dis   0x14... [N]     disassembly of the function at / around an address
"""
import os, pickle, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dsre import DS, CACHE  # noqa: E402

IDENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_<>:, *]{0,160}$")


def undec(n):
    """.?AVDSPlayerEntity@@ -> DSPlayerEntity ; templates stay mangled."""
    m = re.fullmatch(r"\.\?A[VUTW]4?([A-Za-z_]\w*(?:@[A-Za-z_]\w*)*)@@", n)
    return "::".join(reversed(m.group(1).split("@"))) if m else n


class DB:
    def __init__(self):
        self.ds = DS.load()
        st = os.stat(self.ds.path)
        path = os.path.join(CACHE, "ds2db_%d_%d.pkl" % (st.st_size, int(st.st_mtime)))
        if os.path.exists(path) and "build" not in sys.argv[1:2]:
            self.__dict__.update(pickle.load(open(path, "rb")))
        else:
            self.types, self.by_va = {}, {}
            self._types()
            self._msvc()
            self._exports()
            pickle.dump({k: getattr(self, k) for k in ("types", "by_va", "classes", "vt_owner", "slot_of", "exports")},
                        open(path, "wb"))

    # ---- Decima RTTI
    def _name(self, t):
        ds = self.ds
        if not ds.in_image(t) or t & 7:
            return "?"
        k = ds.img[t - ds.base + 4]
        if k == 4:
            return ds.cstr(ds.q(t + 0x40), 160) if ds.in_image(ds.q(t + 0x40)) else "?"
        if k == 0:
            p = ds.q(t + 0x10)
            return ds.cstr(p, 160) if ds.in_image(p) else "?"
        if k in (3, 5):
            p = ds.q(t + 0x10)
            return ds.cstr(p, 160) if ds.in_image(p) else "?"
        if k in (1, 2):       # pointer / container: +8 item type, +0x10 container data (name first)
            it, cd = ds.q(t + 8), ds.q(t + 0x10)
            c = ds.cstr(ds.q(cd), 64) if ds.in_image(cd) and ds.in_image(ds.q(cd)) else "?"
            return "%s<%s>" % (c, self._name(it))
        return "?"

    def _types(self):
        ds = self.ds
        for sec in (".data", ".rdata"):
            _, va, vs, _, rs = ds.sec(sec)
            blob = ds.rd(va, min(vs, rs))
            p = blob.find(b"\xff\xff\xff\xff\x04")
            while p >= 0:
                if p % 8 == 0 and p + 0x80 < len(blob):
                    t = va + p
                    np_ = ds.q(t + 0x40)
                    size, align = ds.d(t + 0x10), ds.d(t + 0x14)
                    if ds.in_image(np_) and align in (1, 2, 4, 8, 16, 32, 64, 128) and size < 0x4000000:
                        name = ds.cstr(np_, 162)
                        if IDENT.match(name):
                            self._one(t, name, blob[p + 6], blob[p + 7], blob[p + 8], size)
                p = blob.find(b"\xff\xff\xff\xff\x04", p + 1)

    def _one(self, t, name, nb, na, nh, size):
        ds = self.ds
        bases, attrs, hs = [], [], []
        bp, ap, hp = ds.q(t + 0x58), ds.q(t + 0x68), ds.q(t + 0x70)
        if nb and ds.in_image(bp):
            for i in range(nb):
                b, off = ds.q(bp + 16 * i), ds.d(bp + 16 * i + 8)
                bases.append((self._name(b), off))
        if na and ds.in_image(ap):
            for i in range(na):
                e = ap + 0x38 * i
                ty, off, fl, nm = ds.q(e), struct.unpack_from("<H", ds.img, e + 8 - ds.base)[0], ds.d(e + 8) >> 16, ds.q(e + 16)
                attrs.append((self._name(ty) if ty else "--", off, fl, ds.cstr(nm, 160) if ds.in_image(nm) else "?",
                              ds.q(e + 24), ds.q(e + 32)))
        if nh and ds.in_image(hp):
            for i in range(nh):
                m, f = ds.q(hp + 16 * i), ds.q(hp + 16 * i + 8)
                hs.append((self._name(m), f))
        self.types.setdefault(name, dict(va=t, size=size, bases=bases, attrs=attrs, handlers=hs, ctor=ds.q(t + 0x18)))
        self.by_va[t] = name

    # ---- MSVC RTTI
    def _msvc(self):
        ds = self.ds
        tds = {}
        for m in re.finditer(rb"\.\?A[VUTW][\x21-\x7e]{2,2000}?\x00", ds.img):
            if (m.start() - 0x10) % 8 == 0:
                tds[m.start() - 0x10] = m.group()[:-1].decode("latin1")
        _, rva, rvs, _, _ = ds.sec(".rdata")
        lo, hi = rva - ds.base, rva - ds.base + rvs
        self.classes, self.vt_owner, self.slot_of = {}, {}, {}
        import numpy as np
        a = np.frombuffer(ds.img[lo:lo + (hi - lo) // 4 * 4], dtype="<u4")
        # complete object locator: sig 1, off, cdoff, td rva, chd rva, self rva
        idx = np.nonzero((a[:-5] == 1) & (a[5:] == (np.arange(len(a) - 5) * 4 + lo)))[0]
        cols = {}
        for i in idx.tolist():
            td = int(a[i + 3])
            if td in tds:
                cols[ds.base + lo + i * 4] = (undec(tds[td]), int(a[i + 1]), int(a[i + 4]))
        for c, (n, off, chd) in cols.items():
            nb, bca = ds.d(ds.base + chd + 8), ds.d(ds.base + chd + 12)
            bs = []
            for k in range(min(nb, 64)):
                bcd = ds.d(ds.base + bca + 4 * k)
                td = ds.d(ds.base + bcd)
                bs.append((undec(tds.get(td, "?")), struct.unpack_from("<i", ds.img, bcd + 8)[0]))
            ent = self.classes.setdefault(n, dict(bases=bs[1:], vts=[]))
            for r in ds.data_refs(c):
                vt, slots = r + 8, []
                while ds.in_text(ds.q(vt + 8 * len(slots))) and len(slots) < 600:
                    if slots and ds.q(vt + 8 * len(slots) - 8) in cols:
                        break
                    slots.append(ds.q(vt + 8 * len(slots)))
                ent["vts"].append((vt, off, slots))
                self.vt_owner[vt] = (n, off)
                for k, f in enumerate(slots):
                    self.slot_of.setdefault(f, []).append((n, off, k))

    # ---- exported script symbols: a helper per signature registers the name, its caller passes the function
    def _exports(self):
        import capstone
        ds = self.ds
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        self.exports = {}
        for v, s in ds.strings_matching(r"^[A-Za-z_]\w*_(?:s)?Exported\w+$", 8):
            fns = []
            for r in ds.code_refs(v):
                f = ds.func_of(r)
                if not f:
                    continue
                for c in ds.callers(f[0]):
                    g = ds.func_of(c)
                    if not g:
                        continue
                    best = None
                    lo = max(g[0], c - 0x90)
                    for o in range(lo, c):
                        b = ds.rd(o, 7)
                        if b[0] in (0x48, 0x4C) and b[1] == 0x8D and b[2] & 0xC7 == 5:
                            t = o + 7 + struct.unpack_from("<i", b, 3)[0]
                            if ds.in_text(t) and ds.func_of(t - 0) is not None and t != g[0]:
                                best = t
                            elif ds.in_text(t) and ds.img[t - ds.base - 1] in (0xCC, 0xC3, 0x90):
                                best = t
                    if best:
                        fns.append(best)
            self.exports[s] = dict(str=v, refs=ds.code_refs(v), fns=sorted(set(fns)))

    # ---- queries
    def fields(self, name, base=0, depth=0):
        t = self.types.get(name)
        if not t or depth > 16:
            return []
        out = []
        for b, off in t["bases"]:
            out += self.fields(b, base + off, depth + 1)
        cat = ""
        for ty, off, fl, nm, g, s in t["attrs"]:
            if ty == "--":
                cat = nm
            else:
                out.append((base + off, ty, nm, name, cat, fl, g, s))
        return out

    def derives(self, root):
        kids = {}
        for n, t in self.types.items():
            for b, _ in t["bases"]:
                kids.setdefault(b, []).append(n)
        out, st = set(), [root]
        while st:
            for k in kids.get(st.pop(), []):
                if k not in out:
                    out.add(k)
                    st.append(k)
        return out

    def who(self, va):
        out = []
        f = self.ds.func_of(va)
        if f and f[0] != va:
            out.append("inside function %#x..%#x" % f)
            va = f[0]
        for n, off, k in self.slot_of.get(va, [])[:12]:
            out.append("vtable %s+%#x slot %d (+%#x)" % (n, off, k, k * 8))
        for n, t in self.types.items():
            for m, h in t["handlers"]:
                if h == va:
                    out.append("handler %s <- %s" % (n, m))
            for a in t["attrs"]:
                if va in (a[4], a[5]):
                    out.append("accessor %s.%s" % (n, a[3]))
            if t["ctor"] == va:
                out.append("constructor %s" % n)
        out += ["export " + n for n, e in self.exports.items() if va in e["fns"]]
        cs = self.ds.callers(va)
        out.append("%d callers: %s" % (len(cs), ", ".join("%#x(in %#x)" % (c, (self.ds.func_of(c) or (0,))[0]) for c in cs[:15])))
        dr = self.ds.data_refs(va)
        if dr:
            out.append("data pointers: " + ", ".join(map(hex, dr[:10])))
        return out


def main(a):
    if not a:
        raise SystemExit(__doc__)
    db, c, r = DB(), a[0], a[1:]
    ds = db.ds
    if c == "build":
        print(len(db.types), "Decima types,", len(db.classes), "MSVC classes,", len(db.vt_owner), "vtables,", len(db.exports), "exports")
    elif c == "type":
        t = db.types[r[0]]
        print("%s rtti=%#x size=%#x ctor=%#x bases=%s" % (r[0], t["va"], t["size"], t["ctor"], t["bases"]))
        for off, ty, nm, o, cat, fl, g, s in sorted(db.fields(r[0]), key=lambda x: x[0]):
            print("  +%#06x %-46s %-40s %s%s%s" % (off, ty, nm, "" if o == r[0] else "(" + o + ")", " fl=%#x" % fl if fl else "",
                                                 " get=%#x set=%#x" % (g, s) if g or s else ""))
        for m, h in t["handlers"]:
            print("  handler %-50s %#x" % (m, h))
    elif c in ("types", "derives"):
        names = db.types if c == "types" else db.derives(r[0])
        rx = re.compile(r[0] if c == "types" else (r[1] if len(r) > 1 else "."), re.I)
        for n in sorted(names):
            if rx.search(n):
                t = db.types[n]
                print("%-60s %#x size=%#x bases=%s attrs=%d handlers=%d" % (n, t["va"], t["size"], ",".join(b for b, _ in t["bases"]), len(t["attrs"]), len(t["handlers"])))
    elif c == "cls":
        k = db.classes.get(r[0])
        if not k:
            for n in sorted(db.classes):
                if re.search(r[0], n, re.I):
                    print(n)
            return
        print(r[0], "bases:", k["bases"])
        for vt, off, slots in k["vts"]:
            print(" vtable %#x (object +%#x) %d slots" % (vt, off, len(slots)))
            parent = {}
            for bn, bo in k["bases"]:
                if bo == off and bn in db.classes and db.classes[bn]["vts"]:
                    parent = dict(enumerate(db.classes[bn]["vts"][0][2]))
                    print("   compared with", bn)
                    break
            for i, f in enumerate(slots):
                if len(r) > 1 or parent.get(i) != f:
                    print("   [%3d +%#05x] %#x%s" % (i, i * 8, f, "" if i in parent else "  new"))
    elif c == "vt":
        v = int(r[0], 16)
        print(db.vt_owner.get(v), db.slot_of.get(v, [])[:20])
    elif c == "who":
        print("\n".join(db.who(int(r[0], 16))))
    elif c == "exp":
        for n, e in sorted(db.exports.items()):
            if re.search(r[0], n, re.I):
                print("%-90s fn=%s  registered at %s" % (n, ",".join(map(hex, e["fns"])) or "?", ",".join(map(hex, e["refs"]))))
    elif c == "str":
        for v, s in ds.strings_matching(r[0])[:80]:
            print("%#x %r" % (v, s[:140]), "code:", ["%#x(in %#x)" % (x, (ds.func_of(x) or (0,))[0]) for x in ds.code_refs(v)][:6], "data:", [hex(x) for x in ds.data_refs(v)][:4])
    elif c == "dis":
        print(ds.dis_func(int(r[0], 16), int(r[1]) if len(r) > 1 else 400))


if __name__ == "__main__":
    main(sys.argv[1:])
