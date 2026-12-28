# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What one player breaks of the level is broken for all, stays so over a load, and is whole again for all after five deliveries by anybody."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *

NEEDS = dict(games=2, spot="yard", minutes=6)


def test(t):
    host, guest = t.games[0], t.games[1]
    state = lambda g: t.ask(g, "broken state")
    alike = lambda s=12: everywhere(t, lambda g: state(g)["hash"] == state(host)["hash"] and not state(g)["unconfirmed"], s)
    near = lambda g, m=700: {x["key"]: x for x in t.ask(g, "broken near %d" % m)["things"]}

    def now(what):
        t.expect(alike(), "%s: not alike: %s" % (what, {g: state(g) for g in t.games}))
        t.say(what, {g: {k: v for k, v in state(g).items() if k != "ok"} for g in t.games})

    t.expect(alike(20), "the games remember different things from the start")
    now("at the start")
    all = {g: near(g) for g in t.games}
    t.say("loaded around: %s" % {g: len(a) for g, a in all.items()}, sorted({(x["type"], round(x["metres"])) for x in all[host].values()})[:40])
    whole = sorted((k for k, x in all[host].items() if not x["broken"] and x["remembered"] < 0 and k in all[guest]), key=lambda k: (all[host][k]["type"] != 5, all[host][k]["metres"]))      # lamps first: one sees them go out
    t.need(len(whole) >= 4, "too few whole things near: %d" % len(whole))
    a, b, c, d = whole[:4]
    t.say({k: all[host][k] for k in whole[:4]})
    x, y, z = all[host][a]["pos"]
    t.together(lambda g: t.play.teleport(g, x + 1.5 + 2 * t.games.index(g), y - 5, z))
    time.sleep(4)
    t.shot("whole")
    broken = lambda keys, yes=True: everywhere(t, lambda g: (n := near(g)) and [n[k]["broken"] for k in keys if k in n] == [yes] * len(keys), 12)

    t.expect(t.ask(guest, "broken break " + a)["ok"], "the guest cannot break it")
    t.expect(broken([a]), "what the guest broke: %s" % {g: near(g).get(a) for g in t.games})
    now("the guest broke one")
    t.shot("one_broken")
    t.expect(t.ask(host, "broken break " + b)["ok"], "the host cannot break it")
    t.expect(broken([a, b]), "what the host broke: %s" % {g: near(g).get(b) for g in t.games})
    now("the host broke one")
    t.together(lambda g: t.ask(g, "broken break " + (c if g == host else d)))
    t.expect(broken([a, b, c, d]), "two at one moment")
    now("each broke one at one moment")
    t.shot("four_broken")

    # ---- deliveries make it older, whoever hands in
    t.ask(guest, "broken deliver")
    t.ask(host, "broken deliver")
    t.expect(everywhere(t, lambda g: (near(g).get(a) or {}).get("remembered", -1) >> 1 == 2, 10), "two deliveries: %s" % {g: near(g).get(a) for g in t.games})
    now("one delivery each")

    save_and_load(t)
    now("after the host's save and load")
    t.expect(broken([a, b, c, d]), "after the load: %s" % {g: [near(g).get(k) for k in (a, b, c, d)] for g in t.games})

    t.together(lambda g: t.ask(g, "broken deliver"))
    t.expect(everywhere(t, lambda g: (near(g).get(a) or {}).get("remembered", -1) >> 1 == 4, 10), "four deliveries: %s" % {g: near(g).get(a) for g in t.games})
    t.ask(guest, "broken deliver")
    t.expect(broken([a, b, c, d], False), "after five deliveries: %s" % {g: [near(g).get(k) for k in (a, b, c, d)] for g in t.games})
    now("five deliveries: whole again")
    time.sleep(2)
    t.shot("whole_again")
    t.say({g: t.ask(g, "status")["features"]["broken"]["counters"] for g in t.games})
    settled(t, "the broken things")
