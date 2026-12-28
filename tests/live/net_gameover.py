# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A mission of the host's fails, from the first moment of the game over to its end: all go on from the mod's last save, not from a file hours old."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=1, phantoms=2, spot="yard", minutes=6)
GAME_OVER = 0x1413AFC80                     # what the graph of a mission calls: (mission, reason, ...); mission 0: the one that runs
FAILED, DIED = 1, 7


def over(t, reason):
    host = t.games[0]
    say = "gameover-%d" % reason
    t.ask(host, "log " + say)
    made = lambda: t.ask(host, "status")["transfer"]
    n = made()["serial"]
    t.need(t.until(lambda: t.ask(host, "save")["ok"], 20) and t.until(lambda: made()["serial"] > n and made()["make"] == "idle", 60), "the host cannot save")
    house = t.ask(host, "structures build postbox 7").get("id")
    t.need(everywhere(t, lambda g: shown(t, g, house), 25), "the building made after the save is not everywhere")
    before = {g: t.play.state(g)["serial"] for g in t.games}
    t0 = time.time()
    t.need(t.ask(host, "call 0x%x 0 %d 0 0 0 0 0 0" % (GAME_OVER, reason))["ok"], "the call failed")
    seen, last = [], 0
    while time.time() - t0 < 120 and not (t.play.state(host)["serial"] > before[host] and t.play.in_world(host)):
        s = t.play.state(host)
        now = (s["phase"], tuple(b for b in s["bits"] if b in ("GameOver", "Result", "PlayerDied", "Loading", "PauseMenu")))
        if not seen or seen[-1][1:] != now:
            seen.append((round(time.time() - t0, 1),) + now)
            if len(seen) < 6:
                t.shot("%d_over%d" % (reason, len(seen)), [host])
        if time.time() - t0 > 12 and time.time() - last > 4:       # the game may ask whether to go on
            last = time.time()
            t.play.pad(host, buttons="a", ms=120)
        time.sleep(0.2)
    t.say("the host went through", seen)
    with open(os.path.join(t.play.run_dir(), host, "st2.log"), encoding="utf-8", errors="replace") as f:
        lines = [x.strip() for x in f]
    lines = lines[max(i for i, x in enumerate(lines) if x.endswith(say)):]
    for x in lines:
        if "game over" in x or "the game loads" in x or "the save loaded" in x:
            t.say(x)
    t.expect(any("GameOver" in s[2] for s in seen), "the game never was in its game over: %s" % seen)
    t.expect(any("the game loads" in x and "the session's world" in x for x in lines), "the session's last save was not taken")
    t.need(t.until(lambda: all(t.play.state(g)["serial"] > before[g] and t.play.in_world(g) for g in t.games), 120), "not all are back")
    t.say("all are back after %.0f s" % (time.time() - t0))
    time.sleep(4)
    t.expect(everywhere(t, lambda g: shown(t, g, house) is None, 20), "a building from after the save is still there")
    t.shot("%d_after" % reason)
    settled(t, "the game over", 60)


def test(t):
    for reason in (FAILED, DIED):           # they end in different ways: the mission's own, and that of every death
        over(t, reason)
