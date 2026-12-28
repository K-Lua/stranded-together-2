# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The line goes while two ride in one truck: that of the passenger, then that of the driver, first by a game that stands still for 20 s, then by one that is
killed and joins again. Whoever is left sits or stands where he can go on, no table keeps somebody who is gone, and who comes back can get in again.
A player without a game sits beside the host when the guest joins: he sees both.
It ends games: not for the queue but for games of one's own (docs/testenv.md), after `tools/live2.sh` as
    python tools/livetest.py test tests/live/ride_cut.py <folder for out.json> <the run's folder> host,g1 1 tests/live/ride_cut.py"""
import ctypes, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, time

from common import *

NEEDS = dict(games=2, phantoms=1, spot="truck", minutes=14, errors_ok=True)


def still(t, g, seconds):
    """This game's process stands still, as one does that hangs or whose line is dead: nothing goes out, nothing comes in."""
    k, n = ctypes.WinDLL("kernel32"), ctypes.WinDLL("ntdll")
    k.OpenProcess.restype = ctypes.c_void_p
    p = ctypes.c_void_p(k.OpenProcess(0x0800, False, t.ask(g, "status")["pid"]))
    t.need(p.value, "the process of %s cannot be stopped" % g)
    n.NtSuspendProcess(p)
    try:
        time.sleep(seconds)
    finally:
        n.NtResumeProcess(p)
        k.CloseHandle(p)


def tell(t, key, games=None):
    out = {}
    for g in games or t.games:
        r = rows(t, g).get(key, {})
        v = t.play.vehicle(g, key, 300)
        out[g] = dict(driver=r.get("driver"), rider=r.get("rider"), owner=r.get("owner"), here=r.get("here"), seated=t.play.seated(g), passenger=ride(t, g).get("passenger"), engine=v and v["state"])
    return out


def back(t, key, what):
    t.need(t.until(lambda: all(t.play.in_world(g) for g in t.games) and all(rows(t, g).get(key, {}).get("here") for g in t.games), 150), "%s: not all are back" % what)
    time.sleep(4)
    t.say("%s, all back: %s" % (what, tell(t, key)))
    for g in t.games:
        t.expect(not t.play.seated(g) or t.play.get_off(g), "%s: %s does not get off" % (what, g))
    t.expect(everywhere(t, lambda g: (rows(t, g)[key]["driver"], rows(t, g)[key]["rider"]) == (-1, -1)), "%s: a table keeps somebody in the truck: %s" % (what, tell(t, key)))
    t.expect(everywhere(t, lambda g: (t.play.vehicle(g, key, 300) or {}).get("state") == 0, 15), "%s: an engine runs with nobody in it: %s" % (what, tell(t, key)))
    for g in t.games:
        t.expect(walks(t, g), "%s: %s does not walk" % (what, g))


def test(t):
    host, guest = t.games[:2]
    t.play.teleport(guest, YARD[0] - 4, YARD[1], YARD[2])
    t.play.teleport(host, YARD[0] + 4, YARD[1] + 10, YARD[2])
    t.play.put(host, YARD[0] + 4, YARD[1] + 10, YARD[2] + 0.5, math.pi / 2)
    time.sleep(2)
    key = t.need(spawn(t, host, "truck", 9), "no truck")
    t.need(everywhere(t, lambda g: rows(t, g).get(key, {}).get("here"), 25), "the truck is not everywhere")
    time.sleep(3)
    t.phantoms.stand(True)
    for how in ("still", "killed"):
        for driver, rider in ((host, guest), (guest, host)):
            what = "%s, the %s" % (how, "passenger" if rider == guest else "driver")
            both_in(t, key, driver, rider)
            t.play.pad(host if driver == host else guest, 0.1, 0, 1500, rt=0.5)
            t0 = time.time()
            if how == "still":
                still(t, guest, 20)
                t.say("%s, just after: %s" % (what, tell(t, key)))
            else:
                t.need(t.play.run_step({"kill": guest}), "%s was not killed" % guest)
                lost = lambda: rows(t, host)[key]["rider"] == -1 if rider == guest else rows(t, host)[key]["driver"] == -1 and not t.play.seated(host)
                t.expect(t.until(lost, 40), "%s: the host's game does not let go: %s" % (what, tell(t, key, [host])))
                t.say("%s: %.0f s after it %s" % (what, time.time() - t0, tell(t, key, [host])))
                t.shot("%s_%s" % (how, rider), [host])
                if rider == guest:
                    t.expect(drives(t, host, key), "%s: the host lost his seat" % what)
                    t.expect(t.phantoms.ask("beside 1 " + key)["ok"], "the player without a game cannot ask")
                    t.expect(t.until(lambda: rows(t, host)[key]["rider"] not in (-1, number(t, host)), 8), "the seat is not free")
                t.need(t.play.run_step({"start": guest}), "%s does not start" % guest)
                t.need(t.until(lambda: t.play.in_world(guest) and rows(t, guest).get(key, {}).get("here"), 180), "%s does not come back" % guest)
                if rider == guest:
                    time.sleep(4)
                    beside_it(t, guest, key, -5, 5)
                    time.sleep(2)
                    t.say("%s joined while two ride: %s" % (guest, tell(t, key)))
                    t.expect(rows(t, guest)[key]["driver"] == number(t, host) and rows(t, guest)[key]["rider"] == rows(t, host)[key]["rider"] != -1, "who joined does not know who sits in the truck")
                    t.shot("joined")
                    t.phantoms.ask("unbeside 1 " + key)
            back(t, key, what)
    t.expect(t.until(lambda: not t.phantoms.wrong(), 30), "the player without a game has another table")
    settled(t, "all of it")
