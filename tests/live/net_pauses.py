# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A copy of the world that cannot be made, or arrives damaged, is tried again after longer and longer pauses, and in the end all stand in the same world."""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="yard", minutes=6, errors_ok=True)       # each failure is an ERROR line, as it should be


def times(t, g, text, since):
    """When (in seconds of the day) the log of a game says so, from the mark on."""
    with open(os.path.join(t.play.run_dir(), g, "st2.log"), encoding="utf-8", errors="replace") as f:
        lines = f.read().splitlines()
    lines = lines[max(i for i, x in enumerate(lines) if since in x):]
    out = []
    for x in lines:
        m = re.match(r"(\d+):(\d+):([\d.]+)", x)
        if m and text in x:
            out.append(int(m[1]) * 3600 + int(m[2]) * 60 + float(m[3]))
    return out


def gaps(v):
    return [round(b - a, 1) for a, b in zip(v, v[1:])]


def again(t, mark, spoil):
    """The host loads his last save; spoil: whose copies go wrong, and how many."""
    host = t.games[0]
    before = {g: t.play.state(g)["serial"] for g in t.games}
    for g in t.games:
        t.ask(g, "log " + mark)
    t.need(t.until(lambda: t.ask(host, "save load")["ok"], 20), "the host cannot load")
    t.need(t.until(lambda: t.play.state(host)["serial"] > before[host], 60), "the host does not load")
    t.ask(spoil[0], "save spoil %d" % spoil[1])
    return before


def test(t):
    host, guest = t.games[:2]
    made = lambda: t.ask(host, "status")["transfer"]
    n = made()["serial"]
    t.need(t.until(lambda: t.ask(host, "save")["ok"], 20) and t.until(lambda: made()["serial"] > n and made()["make"] == "idle", 60), "the host cannot save")

    before = again(t, "mark-guest", (guest, 4))
    t.expect(t.until(lambda: t.play.state(guest)["serial"] > before[guest] and t.play.in_world(guest), 170), "the guest does not get in after four damaged copies")
    asked = times(t, guest, "none -> asked", "mark-guest")
    t.say("the guest asked %d times, pauses %s" % (len(asked), gaps(asked)))
    t.expect(len(asked) == 5, "asked %d times, not 5" % len(asked))
    if len(asked) == 5:
        g = gaps(asked)
        t.expect(g[0] < 8 and 9 < g[1] < 18 and 19 < g[2] < 28 and 39 < g[3] < 48, "the pauses are not at once, 10, 20, 40 s: %s" % g)
    t.ask(guest, "save spoil 0")
    settled(t, "damaged copies", 60)

    before = again(t, "mark-host", (host, 4))
    t.expect(t.until(lambda: t.play.state(guest)["serial"] > before[guest] and t.play.in_world(guest), 120), "the guest does not get in after four copies that failed")
    failed, done = times(t, host, "snapshot failed", "mark-host"), times(t, host, "transfer: packed to", "mark-host")
    t.say("the host failed at pauses %s, then packed %s s later" % (gaps(failed), [round(x - failed[-1], 1) for x in done[:1]] if failed else "never"))
    g = gaps(failed)
    t.expect(len(failed) == 4 and 1.9 < g[0] < 4 and 3.9 < g[1] < 6 and 7.9 < g[2] < 10, "the pauses are not 2, 4, 8 s: %s" % g)
    t.ask(host, "save spoil 0")
    settled(t, "copies that failed", 60)
