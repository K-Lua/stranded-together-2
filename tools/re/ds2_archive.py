"""Read-only reader for DEATH STRANDING 2's streamed resources (streaming_graph.core + package/*.core).

  python tools/re/ds2_archive.py bodies                 check the characters the mod offers (UUIDs, skeleton, root); run after a game update
  python tools/re/ds2_archive.py group  ID              objects, roots, parents, subgroups, files
  python tools/re/ds2_archive.py root   UUID            which group a root UUID belongs to
  python tools/re/ds2_archive.py types  REGEX           resource types: how many objects, in which groups
  python tools/re/ds2_archive.py dump   ID IDX|REGEX [CHARS]   fields of one object, or of all objects whose type matches
  python tools/re/ds2_archive.py path   ID GROUP/IDX    field path from the group's root to an object (what a runtime walk must follow)
  python tools/re/ds2_archive.py outfit GROUP/IDX       character textures an actor uses (tells which outfit it is)
  python tools/re/ds2_archive.py near   ID              cheapest loadable roots above a group
  python tools/re/ds2_archive.py actors [MAXMB]         every EntityResource with a skinned model (several minutes, cached)

References print as (group id, object index). Nothing is ever written to the game folder.
The format is described in docs/re/bodies-anim.md. About 5% of the groups have a Havok shape or a facial rig with an unknown
binary tail: the reader looks for the next object for DS2_RESYNC seconds (default 4), or stops and says where.
"""
import collections, functools, os, pickle, re, struct, sys, time, uuid
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dsre import DS, CACHE  # noqa: E402

sys.setrecursionlimit(6000)
try:
    from lz4.block import decompress as _lz4
except ImportError:
    _lz4 = None

HUMAN_LAYOUT = 0x449C2F83
# name: (root group, root UUID, (group, index) of the EntityResource, its UUID)
BODIES = {      # native/mod/features/players_bodies.cpp has the UUIDs; here is where the character lies in this build's archive
    "sam": (10821, 9), "tomorrow": (1132, 1071), "fragile": (10832, 7), "sam_casual": (2532, 880), "porter": (53283, 104),
    "sam_home": (8453, 360), "sam_jacket": (3747, 6), "sam_coat": (6745, 619), "sam_bridges": (15951, 0), "tomorrow_dress": (2764, 6),
    "tomorrow_jacket": (10104, 7), "fragile_suit": (2488, 7), "fragile_coat": (1502, 1320), "fragile_jacket": (11837, 48),
    "rainy": (10822, 159), "rainy_raincoat": (4585, 6), "rainy_jacket": (10841, 6), "tarman": (5769, 6), "tarman_jacket": (2759, 348),
    "die_hardman": (1297, 873), "die_hardman_jacket": (2756, 67), "deadman": (898, 6), "deadman_coat": (2404, 256), "heartman": (3741, 8),
    "heartman_jacket": (2757, 322), "doctor": (9269, 209), "lockne": (2782, 8), "charlie": (9777, 226), "president": (6890, 59),
    "neil": (5278, 7), "neil_suit": (12466, 151), "lucy": (12465, 119), "amelie": (14558, 637), "higgs": (45, 799),
    "higgs_armor": (829, 23344), "adventurer": (17211, 8), "pizza_chef": (1050, 5407), "official": (2090, 609),
    "bridges_guard": (1786, 314), "bandit": (1468, 634), "skeleton": (14033, 6), "ghost_mech": (5432, 7), "ghost_mech_robe": (30, 6),
}


# ---------------------------------------------------------------- containers
def lz4_block(b, n):
    if _lz4:
        return _lz4(b, uncompressed_size=n)
    o = bytearray(); i = 0; e = len(b)
    while i < e:
        t = b[i]; i += 1
        l = t >> 4
        if l == 15:
            while True:
                c = b[i]; i += 1; l += c
                if c != 255: break
        o += b[i:i + l]; i += l
        if i >= e: break
        d = b[i] | b[i + 1] << 8; i += 2
        l = (t & 15) + 4
        if l == 19:
            while True:
                c = b[i]; i += 1; l += c
                if c != 255: break
        p = len(o) - d
        if d >= l: o += o[p:p + l]
        else: o += (o[p:] * (l // d + 1))[:l]
    if len(o) != n: raise ValueError("lz4: %d of %d bytes" % (len(o), n))
    return bytes(o)


class Dsar:
    """'DSAR' file: 32-byte header, then 32 bytes per chunk {u64 offset, u64 packed offset, u32 size, u32 packed size, u8 codec}."""

    def __init__(self, path):
        self.f = open(path, "rb"); h = self.f.read(32)
        if h[:4] != b"DSAR": raise ValueError(path + ": not a DSAR file")
        n = struct.unpack_from("<I", h, 8)[0]
        self.t = np.frombuffer(self.f.read(32 * n), [("u", "<u8"), ("c", "<u8"), ("us", "<u4"), ("cs", "<u4"), ("k", "u1"), ("p", "V7")])
        self.chunk = functools.lru_cache(48)(self._chunk)

    def _chunk(self, i):
        e = self.t[i]; self.f.seek(int(e["c"])); b = self.f.read(int(e["cs"]))
        if e["k"] == 3: return lz4_block(b, int(e["us"]))
        if e["k"] == 0: return b
        raise ValueError("unknown codec %d" % e["k"])

    def read(self, o, n):
        i = int(np.searchsorted(self.t["u"], o, "right")) - 1; r = []
        while n > 0 and i < len(self.t):
            a = o - int(self.t[i]["u"]); c = self.chunk(i)[a:a + n]
            if not c: break
            r.append(c); n -= len(c); o += len(c); i += 1
        return b"".join(r)


# ---------------------------------------------------------------- type ids: MurmurHash3_x64_128(seed 0x2a) of "00000001_" + name
M64 = (1 << 64) - 1


def type_id(name):
    b = b"00000001_" + name.encode("latin1"); n = len(b); h1 = h2 = 0x2A
    c1, c2 = 0x87C37B91114253D5, 0x4CF5AD432745937F
    rot = lambda x, r: ((x << r) | (x >> (64 - r))) & M64
    for i in range(n // 16):
        k1, k2 = struct.unpack_from("<QQ", b, i * 16)
        h1 ^= rot(k1 * c1 & M64, 31) * c2 & M64; h1 = ((rot(h1, 27) + h2) * 5 + 0x52DCE729) & M64
        h2 ^= rot(k2 * c2 & M64, 33) * c1 & M64; h2 = ((rot(h2, 31) + h1) * 5 + 0x38495AB5) & M64
    t = b[n // 16 * 16:]
    if t:
        k1, k2 = struct.unpack("<QQ", t.ljust(16, b"\0"))
        if len(t) > 8: h2 ^= rot(k2 * c2 & M64, 33) * c1 & M64
        h1 ^= rot(k1 * c1 & M64, 31) * c2 & M64
    h1 ^= n; h2 ^= n; h1 = (h1 + h2) & M64; h2 = (h2 + h1) & M64

    def fin(k):
        k ^= k >> 33; k = k * 0xFF51AFD7ED558CCD & M64; k ^= k >> 33; k = k * 0xC4CEB9FE1A85EC53 & M64; return k ^ (k >> 33)
    return (fin(h1) + fin(h2)) & M64


# ---------------------------------------------------------------- RTTI in the exe
class Rtti:
    NAME = {0: 0x10, 1: 0x18, 2: 0x18, 3: 0x10, 4: 0x40, 5: 0x10, 6: 0x10, 7: 0x10}

    def __init__(self):
        self.ds = DS.load(); self._n = {}

    def kind(self, t): return self.ds.rd(t + 4, 1)[0]
    def u16(self, a): return struct.unpack("<H", self.ds.rd(a, 2))[0]
    def u32(self, a): return self.ds.d(a) & 0xFFFFFFFF

    def name(self, t):
        if t not in self._n: self._n[t] = self.ds.cstr(self.ds.q(t + self.NAME.get(self.kind(t), 0x10)), 400)
        return self._n[t]

    def bases(self, t):
        if self.kind(t) != 4: return []
        b = self.ds.q(t + 0x58)
        return [(self.ds.q(b + 16 * i), self.u32(b + 16 * i + 8)) for i in range(self.ds.rd(t + 6, 1)[0])]

    @functools.lru_cache(None)
    def ancestors(self, t):
        r = {self.name(t)}
        for b, _ in self.bases(t): r |= self.ancestors(b)
        return frozenset(r)

    @functools.lru_cache(None)
    def binary(self, t):
        """True when the type or a base has a MsgReadBinary handler: extra bytes follow its fields."""
        if self.kind(t) != 4: return False
        h = self.ds.q(t + 0x68)
        return any(self.name(self.ds.q(h + 16 * i)) == "MsgReadBinary" for i in range(self.ds.rd(t + 7, 1)[0])) or \
            any(self.binary(b) for b, _ in self.bases(t))

    def find(self, ids):
        """type id -> RTTI address, by looking for RTTI headers ({u32 -1, u8 kind, ...}) whose hashed name is wanted."""
        img = np.frombuffer(bytes(self.ds.img), np.uint8); base = self.ds.base
        q = img[:len(img) // 8 * 8].view("<u8"); out = {}
        lo, hi = base, base + len(img)
        at = np.nonzero(((q & 0xFFFFFFFF) == 0xFFFFFFFF) & (((q >> np.uint64(32)) & np.uint64(0xFF)) <= 7))[0]
        raw = memoryview(self.ds.img)
        for i in at.tolist():
            k = int(q[i]) >> 32 & 0xFF; o = i * 8 + self.NAME[k]
            if o + 8 > len(img): continue
            p = struct.unpack_from("<Q", raw, o)[0]
            if not lo < p < hi - 300: continue
            s = bytes(raw[p - lo:p - lo + 200]).split(b"\0", 1)[0]
            if 1 < len(s) < 200 and s.isascii():
                h = type_id(s.decode())
                if h in ids: out.setdefault(h, base + i * 8)
        return out

    @functools.lru_cache(None)
    def fields(self, t):
        """(offset, type, name, flags) in file order: plain fields in the order of the engine's own unstable quicksort by offset, then
        the get/set properties by name. Fields with flag 2 are not saved."""
        out, props = [], []

        def rec(t, base):
            for b, o in self.bases(t): rec(b, base + o)
            a = self.ds.q(t + 0x60)
            for i in range(self.u16(t + 0xA)):
                x = a + i * 0x38; ty = self.ds.q(x)
                if not ty: continue
                e = (base + self.u16(x + 8), ty, self.ds.cstr(self.ds.q(x + 0x10)), self.u16(x + 0xA))
                if not e[3] & 2: (props if self.ds.q(x + 0x18) or self.ds.q(x + 0x20) else out).append(e)
        rec(t, 0); seed = 0

        def sort(l, r):
            nonlocal seed
            if l >= r: return
            seed = (seed * 0x19660D + 0x3C6EF35F) & 0xFFFFFFFF
            p = l + (seed >> 8) % (r - l); out[p], out[r] = out[r], out[p]; v = out[r][0]; i = l - 1; j = r
            while True:
                i += 1
                while i < j and out[i][0] < v: i += 1
                if i >= j: break
                j -= 1
                while j > i and v < out[j][0]: j -= 1
                if i >= j: break
                out[i], out[j] = out[j], out[i]
            out[i], out[r] = out[r], out[i]; sort(l, i - 1); sort(i + 1, r)
        sort(0, len(out) - 1)
        return out + sorted(props, key=lambda e: e[2])


# ---------------------------------------------------------------- the graph
GID, NUM, SIZE, SUB, NSUB, ROOT, NROOT, SPAN, NSPAN, TYPE, NTYPE, LINK, NLINK, LOC, NLOC = range(15)


class Graph:
    def __init__(self):
        self.rtti = Rtti(); self.dir = os.path.join(os.path.dirname(self.rtti.ds.path), "LocalCacheWinGame", "package")
        path = os.path.join(self.dir, "streaming_graph.core"); st = os.stat(path)
        d = open(path, "rb").read()
        if struct.unpack_from("<Q", d)[0] != type_id("StreamingGraphResource"): raise ValueError("not a StreamingGraphResource")
        self.o = 12 + 16 + 1

        def u32():
            self.o += 4; return struct.unpack_from("<I", d, self.o - 4)[0]

        def arr(dt):
            n = u32(); a = np.frombuffer(d, dt, n, self.o); self.o += a.nbytes; return a
        ids = arr("<u8"); tt = arr("u1").tobytes()
        self.objtype = np.frombuffer(tt, "<u2", struct.unpack_from("<5I", tt)[2], 20)
        self.o += 12; arr("<u8"); arr("<u4")
        self.spans = arr([("f", "<u4"), ("l", "<i4"), ("o", "<i4")]); g = []
        for _ in range(u32()):
            g.append(struct.unpack_from("<iiqIIIIIIIIIIII", d, self.o)); self.o += 64
            if u32(): raise ValueError("ObjectUUIDs are not expected in a packed graph")
        self.g = np.array(g, np.int64); self.sub = arr("<u4"); self.ruuid = arr("V16"); self.ridx = arr("<u4"); self.files = []
        for _ in range(u32()):
            n = u32()
            if n: self.o += 4
            self.files.append(d[self.o:self.o + n].decode()); self.o += n
        for _ in range(2):
            for _ in range(u32()): arr("<i4")
        self.loc = arr([("u", "V16"), ("t", "<u2"), ("r", "<u2"), ("f", "<i4"), ("o", "<i4"), ("l", "<i4")])
        self.byid = {int(r[GID]): i for i, r in enumerate(self.g)}
        cache = os.path.join(CACHE, "archive_types_%d_%d.pkl" % (st.st_size, int(os.stat(self.rtti.ds.path).st_mtime)))
        if os.path.exists(cache): m = pickle.load(open(cache, "rb"))
        else:
            m = self.rtti.find({int(x) for x in ids}); os.makedirs(CACHE, exist_ok=True); pickle.dump(m, open(cache, "wb"))
        self.tva = [m.get(int(x), 0) for x in ids]
        self.tn = [self.rtti.name(v) if v else hex(int(x)) for v, x in zip(self.tva, ids)]
        self.links = open(os.path.join(self.dir, "streaming_links.stream"), "rb").read()
        self.fd = {}; self._p = None; self.group = functools.lru_cache(600)(self._group)

    def row(self, gid): return self.g[self.byid[gid]]
    def types(self, gid): r = self.row(gid); return self.objtype[r[TYPE]:r[TYPE] + r[NTYPE]]
    def subs(self, gid): r = self.row(gid); return self.sub[r[SUB]:r[SUB] + r[NSUB]].tolist()

    def roots(self, gid):
        r = self.row(gid); t = self.types(gid)
        return [(int(self.ridx[k]), self.tn[t[self.ridx[k]]], str(uuid.UUID(bytes_le=self.ruuid[k].tobytes()))) for k in range(r[ROOT], r[ROOT] + r[NROOT])]

    def group_of_root(self, u):
        k = np.nonzero(self.ruuid == np.void(uuid.UUID(u).bytes_le))[0]
        if not len(k): return None
        i = np.nonzero((self.g[:, ROOT] <= k[0]) & (k[0] < self.g[:, ROOT] + self.g[:, NROOT]))[0]
        return int(self.g[i[0]][GID]), int(self.ridx[k[0]])

    @property
    def parents(self):
        if self._p is None:
            self._p = collections.defaultdict(list)
            for r in self.g:
                for x in self.sub[r[SUB]:r[SUB] + r[NSUB]].tolist(): self._p[x].append(int(r[GID]))
        return self._p

    def near(self, gid):
        """Roots that bring this group in: (MB of core data in the closure, objects, root group, type, UUID), cheapest first."""
        seen, todo, out = {gid}, [gid], []
        while todo:
            a = todo.pop(); rr = self.roots(a)
            if rr:
                s, q, mb, no = {a}, [a], 0, 0
                while q:
                    r = self.row(q.pop()); mb += int(r[SIZE]); no += int(r[NUM])
                    for x in self.sub[r[SUB]:r[SUB] + r[NSUB]].tolist():
                        if x not in s: s.add(x); q.append(x)
                out.append((round(mb / 1e6, 1), no, a, rr[0][1], rr[0][2]))
                continue
            for x in self.parents.get(a, []):
                if x not in seen: seen.add(x); todo.append(x)
        return sorted(out)

    def data(self, gid):
        r = self.row(gid); out = []
        for s in self.spans[r[SPAN]:r[SPAN] + r[NSPAN]]:
            f = int(s["f"]) & 0x7FFFFFFF
            if f not in self.fd: self.fd[f] = Dsar(os.path.join(self.dir, *self.files[f].split("package/", 1)[1].split("/")))
            out.append(self.fd[f].read(int(s["o"]), int(s["l"])))
        return b"".join(out)

    def _group(self, gid): return Parser(self, gid).run()

    def ob(self, ref):
        """(type name, file offset, fields) of a (group, index) reference, or None."""
        if not ref or ref[0] not in self.byid: return None
        o = self.group(ref[0])[0]
        return o[ref[1]] if ref[1] < len(o) else None

    def type_of(self, ref):
        t = self.types(ref[0]) if ref[0] in self.byid else []
        return self.tn[t[ref[1]]] if ref[1] < len(t) else ""


# ---------------------------------------------------------------- objects
class Bad(Exception): pass


NUM_FMT = {"bool": "<?", "int8": "<b", "uint8": "<B", "int16": "<h", "uint16": "<H", "int": "<i", "int32": "<i", "uint": "<I", "uint32": "<I",
           "float": "<f", "int64": "<q", "uint64": "<Q", "double": "<d"}
RAW = {"HalfFloat": 2, "ucs4": 4, "wchar": 2, "tchar": 2, "uint128": 16, "MaterialType": 2, "AnimationNodeID": 2, "AnimationTagID": 4,
       "AnimationSet": 4, "AnimationStateID": 4, "AnimationEventID": 4, "PhysicsCollisionFilterInfo": 4, "RenderDataPriority": 2, "EntityActionID": 8,
       "LinearGainFloat": 4, "RelativeGainInt": 4, "MusicTime": 8, "ClientID": 4, "RenderEffectFeatureSet": 4, "ProgramSet": 4,
       "SoundVoicePluginId": 4, "ProgramParameterHandle": 4, "MotionMatchingVecN": 288, "uintptr": 8}


class Parser:
    """Objects of a group follow each other in the order of the type table, without headers; each starts with its UUID."""
    RESYNC = float(os.environ.get("DS2_RESYNC", 4))  # seconds to look for the next object after an unknown tail

    def __init__(self, g, gid):
        self.g, self.t, self.gid, self.b, self.o = g, g.rtti, gid, g.data(gid), 0
        r = g.row(gid); self.lb = g.links[r[LINK]:r[LINK] + r[NLINK]]; self.lo = 0; self.sub = g.subs(gid)
        self.sp = g.spans[r[SPAN]:r[SPAN] + r[NSPAN]]

    def u(self, f):
        v = struct.unpack_from(f, self.b, self.o)[0]; self.o += struct.calcsize(f); return v

    def raw(self, n):
        if n < 0 or self.o + n > len(self.b): raise Bad("end of data")
        v = self.b[self.o:self.o + n]; self.o += n; return v

    def varint(self, x=0, more=True):
        while more:
            c = self.lb[self.lo]; self.lo += 1; x = x << 7 | c & 0x7F; more = c & 0x80
        return x

    def link(self, t, streaming):
        """streaming_links.stream: first byte = 6 bits of value | 0x40 other group | 0x80 more; the rest 7 bits per byte."""
        v = self.lb[self.lo]; self.lo += 1; x = self.varint(v & 0x3F, v & 0x80); gid = self.gid
        if streaming: gid, x = x, self.varint()
        elif v & 0x40:
            if x >= len(self.sub): raise Bad("subgroup")
            gid, x = self.sub[x], self.varint()
        ty = self.g.types(gid) if gid in self.g.byid else ()
        if x >= len(ty): raise Bad("link")
        if self.t.name(self.t.ds.q(t + 8)) not in self.t.ancestors(self.g.tva[ty[x]]): raise Bad("link type")
        return gid, x

    def val(self, t):
        T, ds = self.t, self.t.ds; k = T.kind(t); n = T.name(t)
        if k in (0, 7):
            while n not in NUM_FMT and n not in RAW and n not in ("String", "Filename", "WString", "StringHash") and k == 7 and ds.q(t + 8) not in (0, t):
                t = ds.q(t + 8); n = T.name(t); k = T.kind(t)
            if n in NUM_FMT: return self.u(NUM_FMT[n])
            if n in ("String", "Filename"):
                l = self.u("<I")
                if not l: return ""
                self.u("<I"); return self.raw(l).decode("utf8", "replace")
            if n == "WString": return self.raw(self.u("<I") * 2).decode("utf-16le", "replace")
            if n == "StringHash": a = self.u("<I"); return "#%d:%08x" % (a, self.u("<I"))
            if n in RAW: return self.raw(RAW[n]).hex()
            raise Bad("primitive " + n)
        if k in (3, 5): return int.from_bytes(self.raw(ds.rd(t + 6, 1)[0]), "little")
        if k == 1:
            c = ds.cstr(ds.q(ds.q(t + 0x10)))
            if not self.u("<B"): return None
            if c == "UUIDRef": return "U:" + str(uuid.UUID(bytes_le=self.raw(16)))
            return self.link(t, c == "StreamingRef")
        if k == 2:
            e = ds.q(t + 8); l = self.u("<I")
            if n.startswith("Hash"):
                r = []
                for _ in range(l): self.u("<I"); r.append(self.val(e))
                return r
            en = T.name(e); z = struct.calcsize(NUM_FMT[en]) if en in NUM_FMT else RAW.get(en, 0)
            if l > 5000000 and not (z and T.kind(e) in (0, 7)): raise Bad("count %d" % l)   # a sound bank has 14 MB of bytes
            if T.kind(e) in (0, 7) and z and l > 64: return "<%d x %s>" % (l, en) if self.raw(l * z) is not None else ""
            return [self.val(e) for _ in range(l)]
        if k == 4: return str(uuid.UUID(bytes_le=self.raw(16))) if n == "GGUUID" else self.fields(t)
        raise Bad("kind %d %s" % (k, n))

    def fields(self, t): return {nm or "_uuid": self.val(ty) for _, ty, nm, _ in self.t.fields(t)}

    def tail(self, n, start):
        u, raw = self.u, self.raw
        if n == "VertexArrayResource":
            c, k, st = u("<I"), u("<I"), u("<B")
            for _ in range(k):
                _, sd, e = u("<I"), u("<I"), u("<I"); raw(4 * e + 16); st or raw(c * sd)
        elif n == "IndexArrayResource":
            c = u("<I")
            if c: u("<I"); fm, st = u("<I"), u("<I"); raw(16); st or raw(c * (4 if fm else 2))
        elif n == "DataBufferResource":
            c = u("<I")
            if c: st, _, _, sd = u("<I"), u("<I"), u("<I"), u("<I"); st or raw(c * sd)
        elif n == "LocalizedTextResource":
            for _ in range(27): raw(u("<H")); raw(u("<H") + 1)
        elif n == "Texture": raw(32); raw(u("<I"))
        elif n == "UITexture": raw(1); a, b = u("<I"), u("<I"); raw(a); raw(b)
        elif n in ("ShaderResource", "ShaderFromFileResource"):
            q = start; s = None
            for s in self.sp:
                if q < s["l"]: break
                q -= int(s["l"])
            k = np.nonzero((self.g.loc["f"] == int(s["f"]) & 0x7FFFFFFF) & (self.g.loc["o"] == int(s["o"]) + q))[0]
            if not len(k): raise Bad("shader position")
            self.o = start + int(self.g.loc["l"][k[0]])
        else: raise Bad("binary tail of " + n)

    def one(self, ty):
        st = self.o; va = self.g.tva[ty]; o = self.fields(va)
        if self.t.binary(va): self.tail(self.g.tn[ty], st)
        return o

    def uuid_at(self, o): return o + 16 <= len(self.b) and self.b[o + 6] >> 4 in (3, 4) and self.b[o + 8] >> 6 == 2

    def resync(self, types, k, lo):
        w = np.frombuffer(self.b, np.uint8)[self.o:self.o + 5000000]; n = len(w) - 15
        at = np.nonzero(((w[6:6 + n] >> 4 == 3) | (w[6:6 + n] >> 4 == 4)) & (w[8:8 + n] >> 6 == 2))[0] + self.o if n > 0 else []
        end = time.time() + self.RESYNC
        for off in map(int, at):
            if time.time() > end: return None
            if len(set(self.b[off:off + 16])) < 10: continue
            self.o, self.lo = off, lo
            try:
                for ty in types[k:k + 4]:
                    if not self.uuid_at(self.o): raise Bad("uuid")
                    self.one(ty)
                return off
            except (Bad, struct.error, IndexError, KeyError): pass
        return None

    def run(self):
        """-> ([(type, offset, fields)], None or a text saying where it stopped or what it skipped)"""
        types = self.g.types(self.gid); out = []; note = None
        for k, ty in enumerate(types):
            st, lo, n = self.o, self.lo, self.g.tn[ty]
            try: o = self.one(ty)
            except (Bad, struct.error, IndexError, KeyError) as e:
                note = "object %d %s: %s" % (k, n, e); self.o, self.lo = st, lo
                try: o = self.fields(self.g.tva[ty])
                except (Bad, struct.error, IndexError, KeyError): return out, note
                lo = self.lo
                if k + 1 < len(types):
                    off = self.resync(types, k + 1, lo)
                    if off is None: return out + [(n, st, o)], note + " (stopped)"
                    self.o = off
                else: self.o = len(self.b)
                self.lo = lo
            out.append((n, st, o))
        if note is None and (self.o, self.lo) != (len(self.b), len(self.lb)): note = "%d bytes, %d link bytes left" % (len(self.b) - self.o, len(self.lb) - self.lo)
        return out, note


# ---------------------------------------------------------------- queries
def refs(v, p="", out=None):
    out = [] if out is None else out
    if isinstance(v, tuple): out.append((v, p))
    elif isinstance(v, dict):
        for k, x in v.items(): refs(x, p + "." + str(k), out)
    elif isinstance(v, list):
        for i, x in enumerate(v): refs(x, p + "[%d]" % i, out)
    return out


def strings(v):
    if isinstance(v, str): yield v
    elif isinstance(v, dict):
        for x in v.values(): yield from strings(x)
    elif isinstance(v, list):
        for x in v: yield from strings(x)


def field_path(g, src, dst):
    """Shortest field path from a group's object 0 to dst, inside those two groups."""
    allow = {src, dst[0]}; prev = {(src, 0): None}; q = collections.deque(prev)
    while q:
        a = q.popleft()
        if a == dst: break
        o = g.ob(a)
        for r, p in refs(o[2]) if o else ():
            if r[0] in allow and r not in prev: prev[r] = (a, p); q.append(r)
    if dst not in prev: return []
    out = []; c = dst
    while c: out.append((c, g.type_of(c), prev[c][1] if prev[c] else "")); c = prev[c][0] if prev[c] else None
    return out[::-1]


LOOK = re.compile(r"^(EntityResource|SkinnedModelResource|ArtParts\w+|ModelPartResource|ShadingGroup|RenderEffect\w*|TextureSet\w*|Texture|\w*MeshResource)$")


def outfit(g, ref, big=4e6):
    """Texture names behind an actor. Groups above `big` bytes are left out: they are slow to read and never hold only one actor."""
    q = collections.deque([ref]); seen = {ref}; tex = set()
    while q:
        r = q.popleft()
        if r[0] != ref[0] and g.row(r[0])[SIZE] > big: continue
        o = g.ob(r)
        if not o: continue
        for s in strings(o[2]):
            m = re.search(r"models/characters/[^/]+/(?:.*/)?([^/]+)$", s)
            if m: tex.add(re.sub(r"_(clr|nmt|msk|msk_a|rgh|rfl|occ|alpha\w*|misc|tra|lum|inc)?\.\w+$", "", m.group(1)))
        for x, _ in refs(o[2]):
            if x not in seen and LOOK.match(g.type_of(x)): seen.add(x); q.append(x)
    return sorted(tex)


def actor(g, ref):
    """Components, skeleton and part count of an EntityResource."""
    o = g.ob(ref)
    comp = [x for x in o[2].get("EntityComponentResources") or [] if x]; d = {"uuid": o[2]["_uuid"], "components": [g.type_of(x) for x in comp]}
    for x in comp:
        if g.type_of(x) != "SkinnedModelResource": continue
        sm = g.ob(x)[2]; s = g.ob(sm.get("Skeleton"))
        if s: d["skeleton"] = (len(s[2]["Joints"]), s[2]["SkeletonLayoutHash"], s[2]["_uuid"], sm["Skeleton"])
        a = g.ob(sm.get("ArtPartsDataResource")); m = a and g.ob(a[2].get("MainModelResource"))
        if m:
            parts = [g.ob(p) for p in m[2]["ModelPartResources"] if p]
            d["parts"] = len(parts); d["hidden"] = sum(1 for p in parts if p and p[2].get("IsHideAndDisableDefault"))
    return d


def bodies(g):
    bad = 0
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../native/mod/features/players_bodies.cpp"), encoding="utf-8") as f:
        table = re.findall(r'\{"(\w+)", "([0-9a-f-]{36})", "([0-9a-f-]{36})"', f.read())
    for n, u, eu in table:
        err = []; ref = BODIES.get(n); near = []
        if not ref: err.append("not in BODIES")
        else:
            near = [x for x in g.near(ref[0]) if x[4] == u]
            if not near: err.append("root %s does not load group %d" % (u, ref[0]))
            d = actor(g, ref) if g.type_of(ref) == "EntityResource" else {}
            if d.get("uuid") != eu: err.append("EntityResource UUID is %s" % d.get("uuid"))
            sk = d.get("skeleton") or (0, 0, "", None)
            if sk[:2] != (80, HUMAN_LAYOUT): err.append("skeleton %d joints 0x%08x" % sk[:2])
        bad += bool(err)
        print("%-20s %s" % (n, "BAD " + "; ".join(err) if err else "ok  %d/%d, %s parts (%s hidden), %.0f MB with all it pulls in" % (*ref, d.get("parts"), d.get("hidden"), near[0][0])))
    return bad if table else 1


def _actors(gid, _g=[]):
    if not _g: _g.append(Graph())
    g = _g[0]; r = []
    for i, t in enumerate(g.types(gid)):
        if g.tn[t] == "EntityResource":
            try: d = actor(g, (gid, i))
            except (Bad, TypeError, KeyError, struct.error, IndexError, ValueError): continue
            if d.get("skeleton"): r.append(((gid, i), d))
    g.group.cache_clear(); return r


def main(a):
    if not a or a[0] in ("-h", "--help"): print(__doc__); return 0
    g = Graph(); c = a[0]; pair = lambda s: tuple(int(x) for x in s.split("/"))
    if c == "bodies": return 1 if bodies(g) else 0
    if c == "group":
        i = int(a[1]); r = g.row(i); p = g.parents.get(i, [])
        print("objects %d, %.2f MB, links %d bytes" % (r[NUM], r[SIZE] / 1e6, r[NLINK])); print("roots", g.roots(i)); print("parents", len(p), p[:20]); print("subgroups", len(g.subs(i)), g.subs(i)[:40])
        print("types", collections.Counter(g.tn[t] for t in g.types(i)).most_common(40)); print("files", sorted({g.files[int(s["f"]) & 0x7FFFFFFF] for s in g.spans[r[SPAN]:r[SPAN] + r[NSPAN]]}))
    elif c == "root": print(g.group_of_root(a[1]))
    elif c == "types":
        for t, n in enumerate(g.tn):
            if re.search(a[1], n):
                k = np.nonzero(g.objtype == t)[0]; s = g.g[:, TYPE]; order = np.argsort(s, kind="stable"); s = s[order]
                ids = sorted({int(g.g[order[j]][GID]) for j in np.searchsorted(s, k, "right") - 1}) if len(k) else []
                print("%-60s %7d objects in %d groups %s" % (n, len(k), len(ids), ids[:8]))
    elif c == "dump":
        i = int(a[1]); o, note = g.group(i); w = int(a[3]) if len(a) > 3 else 1500
        if note: print("note:", note)
        for k, (t, s, f) in enumerate(o):
            if (a[2].isdigit() and k == int(a[2])) or (not a[2].isdigit() and re.search(a[2], t)): print(k, t, "@0x%x" % s, str({x: y for x, y in f.items() if y not in (None, [], "")})[:w])
    elif c == "path":
        for r, t, p in field_path(g, int(a[1]), pair(a[2])): print("%-14s %-44s %s" % ("%d/%d" % r, t, p))
    elif c == "outfit": r = pair(a[1]); print(actor(g, r)); print(" ".join(outfit(g, r)))
    elif c == "near": [print(x) for x in g.near(int(a[1]))[:12]]
    elif c == "actors":
        import multiprocessing as mp
        f = os.path.join(CACHE, "actors.pkl")
        if not os.path.exists(f):
            mx = float(a[1]) if len(a) > 1 else 20; ti = [g.tn.index("SkinnedModelResource"), g.tn.index("EntityResource")]
            ids = [int(r[GID]) for r in g.g if r[SIZE] < mx * 1e6 and np.isin(ti, g.objtype[r[TYPE]:r[TYPE] + r[NTYPE]]).all()]
            with mp.Pool(max(2, (os.cpu_count() or 4) - 4)) as p: rows = [x for l in p.imap_unordered(_actors, ids, 4) for x in l]
            pickle.dump(sorted(rows), open(f, "wb"))
        for r, d in pickle.load(open(f, "rb")): print("%d/%d" % r, d["uuid"], "%d joints 0x%08x" % d["skeleton"][:2], d.get("parts"), "parts", [x for x in d["components"] if x not in STD])
    else: print(__doc__); return 2
    return 0


STD = {"SkinnedModelResource", "ExternalAnimationComponentResource", "FootPlacementComponentResource", "LodDistanceOverrideComponentResource",
       "StencilBufferComponentResource", "ArtPartsDataResource"}

if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf8", errors="replace")
    sys.exit(main(sys.argv[1:]))
