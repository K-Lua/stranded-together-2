# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What two in a truck have with them, and one who dies there: cases on back, hips and in the hands while they sit, seen from both games, and again on
the ground; the sounds of the engine in the driver's game and in the other; then the driver dies, then the passenger."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import math, re, struct, time

from common import *

NEEDS = dict(games=2, spot="truck", minutes=10)
POST = 0x142868110                          # inside AK::SoundEngine::PostEvent(event, object, ...), whose beginning the voice feature has hooked


def log_of(t, g):
    with open(os.path.join(t.play.run_dir(), g, "st2.log"), encoding="utf-8", errors="replace") as f:
        return f.read().splitlines()


def die(t, g):
    p = t.play._ptr
    entity = p(g, p(g, p(g, p(g, 0x14623DF40) + 0x40)) + 0x48)
    t.ask(g, "write %d %s" % (p(g, entity + 0x56E8) + 0xD8, struct.pack("<f", 0).hex()))


def pieces(t):
    """Who has what where, as each game says it."""
    return {g: {n: sorted((p["id"][-4:], p.get("slot", p.get("where")), p.get("here")) for p in t.ask(g, "cargo held %d" % n)["pieces"]) for n in (number(t, x) for x in t.games)} for g in t.games}


def test(t):
    host, guest = t.games[:2]
    truck = the_truck(t)
    made = [make(t, g, k) for g in (host, guest) for k in (0, 1, 2)]
    t.need(all(made), "not all cases were made: %s" % made)
    time.sleep(3)
    before = pieces(t)
    t.say("on foot", before)
    t.shot("foot")
    for driver, rider in ((host, guest), (guest, host)):
        both_in(t, truck, driver, rider)
        time.sleep(3)
        t.shot("load_%s_%s" % (driver, rider))
        t.say("%s drives" % driver, pieces(t))
        t.expect(pieces(t)[host].keys() == before[host].keys() and all(len(pieces(t)[g][n]) == len(before[g][n]) for g in t.games for n in before[g]), "a case is lost in the truck")
        if driver == host:                  # what is heard: the same events in both games
            n = {g: len(log_of(t, g)) for g in t.games}
            for g in t.games:
                t.ask(g, "trace 0x%x 3000" % POST)
            t.play.pad(driver, 0.1, 0, 3500, rt=1.0)
            t.play.pad(driver, 0, 0, 2500, lt=1.0)
            heard = {}
            for g in t.games:
                t.ask(g, "untrace 0x%x" % POST)
                heard[g] = {}
                for x in log_of(t, g)[n[g]:]:
                    m = re.search(r"trace %x #\d+ from (\S+): (\S+) (\S+) " % POST, x)
                    if m:
                        heard[g].setdefault(m[2], set()).add(m[1])
            for e in sorted(set(heard[driver]) | set(heard[rider])):
                t.say("event %s: %s" % (e, {g: sorted(heard[g].get(e, ())) for g in t.games}))
        for g in (rider, driver):
            t.expect(not t.play.seated(g) or t.play.get_off(g), "%s does not get off" % g)
        time.sleep(3)
        t.shot("ground_%s_%s" % (driver, rider))
        now = pieces(t)
        t.expect(all(len(now[g][n]) == len(before[g][n]) for g in t.games for n in before[g]), "a case is lost after the ride: %s" % now)
    t.expect(settled(t, "the cases"), "not equal after the cases")
    delete(t, made)
    for driver, rider, dies in ((host, guest, "driver"), (guest, host, "rider")):
        who = driver if dies == "driver" else rider
        both_in(t, truck, driver, rider)
        die(t, who)
        gone = t.until(lambda: t.play.state(who)["phase"] != "world", 15)
        t.say("%s of %s dies: %s, %s" % (dies, driver, bool(gone), {g: (t.play.state(g)["phase"], t.play.seated(g)) for g in t.games}))
        time.sleep(2)
        t.shot("dead_%s" % dies)
        t.expect(everywhere(t, lambda g: rows(t, g)[truck]["rider"] == -1, 15), "somebody is still beside the driver after a death")
        if dies == "driver":
            t.expect(t.until(lambda: not t.play.seated(rider), 15), "the passenger sits on beside a dead driver")
            t.expect(everywhere(t, lambda g: rows(t, g)[truck]["driver"] == -1, 15), "a dead player is still at the wheel")
        else:
            t.expect(drives(t, driver, truck), "the driver lost his seat when his passenger died")
            t.play.get_off(driver)
        t.expect(t.play.repatriate(who, 90), "%s does not come back" % who)
        time.sleep(4)
        t.need(everywhere(t, lambda g: rows(t, g).get(truck, {}).get("here"), 40), "the truck is not everywhere after a death")
        for g in t.games:
            t.expect(walks(t, g), "%s does not walk after a death" % g)
        t.shot("back_%s" % dies)
