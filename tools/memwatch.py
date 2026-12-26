"""Where a game's memory goes: samples every game of the run that is going on while each of them does the same things.

    build/tools/st2-testenv.exe run memory              two games that know nothing of each other: one without any feature, one with all of them
    python -u tools/memwatch.py "stand 600" "walk 600" "reload 4"      the same for host and guest (run explore2)

stand: nobody touches the pad. walk: laps around the yard of tools/longtest.py, always the same way. tour: that often through the same far places.
reload: that often the game's own save and load of the world. Of what is printed the growth within a phase counts, and whether it goes on from
lap to lap; memory.json in the run's folder has every sample. MB:
    private   what the process asked Windows for (with the part in the page file)
    here      the part of it that is in memory now, and shares with nobody
    big       private memory in blocks of 64 MB and more: the game's own heaps and streaming pools
    small     the rest: stacks, Windows' heaps, and what the mod asks for
    mapped    files and shared memory, image: programs and DLLs
    gpu       video memory, gpu_shared: ordinary memory the video driver uses for the game"""
import ctypes, ctypes.wintypes as w, json, math, os, statistics, sys, threading, time

import psutil
import win32pdh

import play
from play import ask, put, teleport, until

YARD = (-484.0, 146.0, 277.0)
CORNERS = [(-464, 146), (-484, 166), (-504, 150), (-484, 130)]
PLACES = [(-690, 984, 138), (-1086, 1319, 139), (451, 825, 159), YARD]        # 0.5 to 1.6 km from one to the next
EVERY = 10


class Region(ctypes.Structure):
    _fields_ = [("base", ctypes.c_uint64), ("allocation", ctypes.c_uint64), ("first_protect", w.DWORD), ("partition", w.WORD), ("size", ctypes.c_uint64),
                ("state", w.DWORD), ("protect", w.DWORD), ("type", w.DWORD)]


class Counters(ctypes.Structure):
    _fields_ = [("cb", w.DWORD), ("faults", w.DWORD), ("peak_ws", ctypes.c_size_t), ("ws", ctypes.c_size_t), ("a", ctypes.c_size_t), ("b", ctypes.c_size_t),
                ("c", ctypes.c_size_t), ("d", ctypes.c_size_t), ("pagefile", ctypes.c_size_t), ("peak_pagefile", ctypes.c_size_t), ("private", ctypes.c_size_t),
                ("private_ws", ctypes.c_size_t), ("shared", ctypes.c_uint64)]


k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.OpenProcess.restype = w.HANDLE
k32.VirtualQueryEx.argtypes = [w.HANDLE, ctypes.c_uint64, ctypes.POINTER(Region), ctypes.c_size_t]
k32.K32GetProcessMemoryInfo.argtypes = [w.HANDLE, ctypes.POINTER(Counters), w.DWORD]
MB = 2.0 ** 20
_handles = {}


def blocks(pid):
    """allocation base -> [type, committed bytes]"""
    h = _handles.setdefault(pid, k32.OpenProcess(0x1410, False, pid))
    r, at, out = Region(), 0, {}
    while k32.VirtualQueryEx(h, at, ctypes.byref(r), ctypes.sizeof(r)):
        if r.state == 0x1000:
            b = out.setdefault(r.allocation, [r.type, 0])
            b[1] += r.size
        at = r.base + r.size
    return out


def gpu(pid):
    out = {}
    for name, counter in (("gpu", "Dedicated Usage"), ("gpu_shared", "Shared Usage")):
        q = win32pdh.OpenQuery()
        try:
            c = win32pdh.AddCounter(q, r"\GPU Process Memory(pid_%d_*)\%s" % (pid, counter))
            win32pdh.CollectQueryData(q)
            out[name] = sum(win32pdh.GetFormattedCounterArray(c, win32pdh.PDH_FMT_LARGE).values()) / MB
        except win32pdh.error:
            pass
        finally:
            win32pdh.CloseQuery(q)
    return out


def sample(g):
    pid = ask(g, "status")["pid"]
    b = blocks(pid)
    m = Counters(cb=ctypes.sizeof(Counters))
    k32.K32GetProcessMemoryInfo(_handles[pid], ctypes.byref(m), m.cb)
    own = [v for v in b.values() if v[0] == 0x20000]
    s = {"private": m.private / MB, "here": m.private_ws / MB, "big": sum(v[1] for v in own if v[1] >= 64 * MB) / MB, "small": sum(v[1] for v in own if v[1] < 64 * MB) / MB,
         "mapped": sum(v[1] for v in b.values() if v[0] == 0x40000) / MB, "image": sum(v[1] for v in b.values() if v[0] == 0x1000000) / MB}
    s.update(gpu(pid))
    a = ask(g, "mem")                   # only a measuring build of the mod knows this
    if a["ok"]:
        s.update(mod=a["bytes"] / MB, mod_blocks=a["blocks"], heap_used=a["heap_used"] / MB, heap=a["heap_committed"] / MB)
    return s


def in_world(g):
    s = play.state(g)
    return s["phase"] == "world" and s["in"]


def do(g, what, n):
    if what == "stand":
        time.sleep(n)
    elif what == "walk":
        end, way = time.time() + n, 0.0
        while time.time() < end:
            play.pad(g, buttons="x", ms=250)        # who stood for minutes has sat down and sleeps
            put(g, *YARD)
            time.sleep(0.5)
            for x, y in CORNERS:
                p = play.pos(g)
                play.walk_to(g, x, y, seconds=15)
                way += math.dist(p[:2], play.pos(g)[:2])
        print("%s walked %.0f m" % (g, way))
    elif what == "tour":
        for x, y, z in PLACES * int(n):
            teleport(g, x, y, z)
            time.sleep(12)
    elif what == "reload":
        for _ in range(int(n)):
            before = play.state(g)["serial"]
            if not ask(g, "save")["ok"] or not until(lambda: ask(g, "status")["transfer"]["make"] == "idle", 30, 0.5):
                return print("FAIL", g, "made no save")
            if not ask(g, "save load")["ok"] or not until(lambda: play.state(g)["serial"] > before and in_world(g), 120, 0.5):
                return print("FAIL", g, "did not load")
            time.sleep(15)


def main():
    games = sorted(p.rsplit("-", 1)[1] for p in os.listdir(r"\\.\pipe") if p.startswith("st2-") and p.count("-") == 2 and p.split("-")[1].isdigit())
    if not games:
        sys.exit("no game is running")
    if not all(until(lambda: in_world(g), 240, 1) for g in games):
        sys.exit("not all games are in the world")

    def together(f):
        t = [threading.Thread(target=f, args=(g,)) for g in games]
        [x.start() for x in t]
        [x.join() for x in t]
    together(lambda g: teleport(g, *YARD))
    rows, phase, stop, t0 = [], ["arrive"], [], time.time()

    def watch():
        while not stop:
            began = time.time()
            for g in games:
                try:
                    rows.append({"t": round(time.time() - t0), "game": g, "phase": phase[0], "free_gb": psutil.virtual_memory().available / 2**30, **sample(g)})
                except play.Gone:
                    print("FAIL", g, "does not answer")
            time.sleep(max(0, EVERY - (time.time() - began)))
    w_ = threading.Thread(target=watch)
    w_.start()
    try:
        for i, step in enumerate(sys.argv[1:] or ["stand 600", "walk 600", "reload 4"]):
            what, n = step.split()
            phase[0] = "%d %s" % (i + 1, what)
            if what == "reload" and "g1" in games:
                do("host", what, float(n))          # a guest follows his host
            else:
                together(lambda g: do(g, what, float(n)))
    finally:
        stop.append(1)
        w_.join()
        with open(os.path.join(play.run_dir(), "memory.json"), "w") as f:
            json.dump(rows, f)
    show(rows)


def show(rows):
    keys = ["private", "here", "big", "small", "mapped", "image", "gpu", "gpu_shared", "mod", "mod_blocks", "heap_used", "heap"]
    for g in sorted({r["game"] for r in rows}):
        for p in dict.fromkeys(r["phase"] for r in rows):
            v = [r for r in rows if r["game"] == g and r["phase"] == p]
            if len(v) < 2:
                continue
            print("%s, %s, %d s, %.1f GB free at least" % (g, p, v[-1]["t"] - v[0]["t"], min(r["free_gb"] for r in v)))
            for k in keys:
                x = [(r["t"] / 60, r[k]) for r in v if k in r]
                if len(x) < 4:
                    continue
                n = max(1, len(x) // 4)
                quarters = [statistics.mean(y for _, y in x[i * n:(i + 1) * n]) for i in range(4)]
                late = x[len(x) // 2:]
                print("   %-11s %s   second half %+.1f a minute" % (k, " ".join("%8.0f" % q for q in quarters), statistics.linear_regression(*zip(*late)).slope if len(late) > 1 else 0))


if __name__ == "__main__":
    if sys.argv[1:2] == ["show"]:
        with open(sys.argv[2]) as f:
            show(json.load(f))
    else:
        main()
