"""Ghidra client for DS2.exe (GhidraMCP v7 on http://127.0.0.1:8089). Never switches the program open in the GUI.

  python tools/re/gh.py dec 0x14014b890 [0x... ...]   decompile the function(s) at / around an address
  python tools/re/gh.py xto 0x14014b890               code references to an address (from the static index, instant)
  python tools/re/gh.py raw <endpoint> k=v ...        any other read endpoint
"""
import concurrent.futures as cf, json, os, sys, urllib.parse, urllib.request
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
BASE = "http://127.0.0.1:%s/" % os.environ.get("GH_PORT", "8089")
PROGRAM = os.environ.get("GH_PROGRAM", "/DS2.exe")


def get(ep, **p):
    p.setdefault("program", PROGRAM)
    with urllib.request.urlopen(BASE + ep + "?" + urllib.parse.urlencode(p), timeout=60) as r:
        return r.read().decode("utf-8", "replace")


def dec(va):
    from dsre import DS
    f = DS.load().func_of(va)
    a = f[0] if f else va
    try:
        r = json.loads(get("force_decompile", address=hex(a)))
        return "// %#x (function %#x)\n%s" % (va, a, r.get("decompiled") or r)
    except Exception as e:  # noqa: BLE001
        return "// %#x: %s" % (va, e)


if __name__ == "__main__":
    c, a = sys.argv[1], sys.argv[2:]
    if c == "dec":
        with cf.ThreadPoolExecutor(4) as ex:
            for t in ex.map(dec, [int(x, 16) for x in a]):
                print(t)
    elif c == "xto":
        from dsre import DS
        ds, v = DS.load(), int(a[0], 16)
        for kind, l in (("code", ds.code_refs(v)), ("call", ds.callers(v)), ("data", ds.data_refs(v))):
            for x in l:
                print(kind, hex(x), "in", hex((ds.func_of(x) or (0,))[0]))
    else:
        print(get(c if c != "raw" else a[0], **dict(x.split("=", 1) for x in (a if c != "raw" else a[1:]))))
