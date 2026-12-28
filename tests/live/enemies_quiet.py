# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A camp taken quietly: who is tied up by one player is tied up for all, nobody is alarmed by it; and an alarm that one player sets off is everybody's."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, spot="camp", minutes=4)


def mood(t, g):
    """The camp's phase in this game, and as the table has it: 0 calm .. 4 alarmed."""
    c = min(t.ask(g, "enemies camps").get("camps", []), key=lambda c: c["dist"], default=None)
    return (c["phase"], c["table"]) if c else None


def test(t):
    me = {g: number(t, g) for g in t.games}
    t.need(t.until(lambda: all(len(standing(enemies(t, g))) >= 8 for g in t.games), 40), "no bandits awake")
    time.sleep(3)
    t.say("calm", {g: mood(t, g) for g in t.games})
    used = set()
    for g in t.games:
        for own in (True, False):
            v = [e for i, e in standing(enemies(t, g)).items() if i not in used and (e["owner"] == me[g]) == own and e.get("seat", 0) == 0]
            if not v:
                t.say("%s: nobody he %s" % (g, "leads" if own else "does not lead"))
                continue
            key = max(v, key=lambda e: e["dist"])["id"]
            used.add(key)
            r = t.ask(g, "enemies tie %s" % key)
            ok = everywhere(t, lambda o: (enemies(t, o, 250).get(key) or {}).get("defeat") == 3, 8)
            t.say("%s ties up %s (%s): %s" % (g, key, "his" if own else "another's", {o: [(enemies(t, o, 250).get(key) or {}).get(k) for k in ("defeat", "table", "owner")] for o in t.games}), r)
            t.expect(ok, "tied up by %s, and not everywhere" % g)
    time.sleep(12)
    t.expect(all((enemies(t, g, 250).get(k) or {}).get("defeat") == 3 for g in t.games for k in used), "one of the tied got up again in some game")
    t.say("after the ropes", {g: mood(t, g) for g in t.games})
    t.expect(same_enemies(t), "the tables differ")
    # Only the last player walks in. The others stay where they are, out of sight.
    last = t.games[-1]
    v = [e for e in standing(enemies(t, last)).values() if e.get("seat", 0) == 0]
    e = min(v, key=lambda e: e["dist"])
    t.play.teleport(last, e["x"] + 8 * math.cos(e["yaw"]), e["y"] + 8 * math.sin(e["yaw"]), e["z"] + 1)
    t0, seen = time.time(), {}
    while time.time() - t0 < 40 and len(seen) < len(t.games):
        for g in t.games:
            m = mood(t, g)
            if m and m[0] == 4 and g not in seen:
                seen[g] = round(time.time() - t0, 1)
        time.sleep(0.2)
    t.say("alarmed after", seen)
    if t.expect(last in seen, "the camp does not notice %s" % last):
        t.expect(len(seen) == len(t.games), "the alarm is not in every game")
    t.shot("alarm")
    t.say("alert", {g: [(x["owner"], x.get("alert")) for x in standing(enemies(t, g)).values()][:12] for g in t.games})
    if t.play.state(last)["phase"] == "dead":
        t.expect(t.play.repatriate(last), "%s does not come back" % last)
    settled(t, "the quiet camp")
