# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One real game and a player without one who leads enemies: a drone, alone with him, and a bandit of a camp turn to the real player who stands
before them, and attack him as soon as one who was his own all the time; a boss turns to him as well; what the other's game made in the middle of
play stands here too, and stays with this game when he has it no more."""
import os, sys, uuid
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npcs
from common import *

NEEDS = dict(games=1, phantoms=1, spot="camp", minutes=9)
AWAY = (-960, 470, 200)                    # out of the camp's sight
FAR = (-960, 560, 205)


def bits(metres, more=0):
    """As ViewBit in enemies.cpp; never 0, which would say that he has it no more."""
    return more | max(1, min(15, int(metres / 12))) << 5


def mood(t, g):
    c = min(t.ask(g, "enemies camps").get("camps", []), key=lambda c: c["dist"], default=None)
    return c["phase"] if c else 0


def knocked_out(t, g):
    s = t.play.state(g)
    return s["phase"] != "world" or any("aint" in b for b in s["bits"])


def before(t, g, key, metres, name, seconds=45):
    """This player stands before him from now on: seconds from setting out until he leads him, until the camp is alarmed, until he is hit."""
    heal(t, g)
    senses(t, g, fill=True)
    full, clear, t0, got, alarm, hit, was, way = health(t, g)[0], senses(t, g)[1], time.time(), None, None, None, None, []
    t.play.teleport(g, *in_front(enemies(t, g, 400)[key], metres))
    there = round(time.time() - t0, 1)
    while time.time() - t0 < seconds and (got is None or hit is None):
        s = round(time.time() - t0, 1)
        x = enemies(t, g).get(key) or {}
        now = tuple(x.get(k) for k in ("owner", "frozen", "defeat", "alert")) + (round(x.get("dist", -1)),)
        if now != was:
            way.append((s,) + now)
            was = now
        if x.get("owner") == number(t, g) and got is None:
            got = s
        if alarm is None and mood(t, g) == 4:
            alarm = s
        if hit is None and (health(t, g)[0] < full - 1 or senses(t, g)[0] < clear - 1 or knocked_out(t, g)):
            hit = s
        time.sleep(0.1)
    t.shot(name)
    t.say("%s: there after %s s, led by this game after %s s, camp alarmed after %s s, hit after %s s, life %.0f of %.0f, awake %.0f of %.0f" % ((name, there, got, alarm, hit) + health(t, g) + senses(t, g)))
    t.say("%s (s, owner, frozen, defeat, alert, m)" % name, way[:40])
    return got, alarm, hit


def away_again(t, g, seconds):
    if t.play.state(g)["phase"] == "dead":
        t.expect(t.play.repatriate(g), "%s does not come back" % g)
    t.play.teleport(g, *AWAY)
    time.sleep(seconds)                                     # they calm down


def given(t, g, ph, key, metres, seen, name):
    """Led by the other player, who stays where this one is now, until this one comes."""
    p = next(x["id"] for x in ph.all())
    ph.ask("stay 1 1")
    ph.ask("see 1 %s %d" % (key, bits(metres, seen)))
    time.sleep(1)
    t.need(t.ask(g, "enemies own %s %d" % (key, p)).get("ok"), "%s cannot be given away" % name)
    time.sleep(3)
    now = enemies(t, g, 400).get(key)
    t.need(now and now["owner"] == p and now["frozen"], "%s: the other player does not keep him while nobody is near: %s" % (name, now))


def compared(t, name, own, turned):
    """own, turned: (led, alarmed, hit) of one who was this game's all the time and of one who came from the other."""
    t.expect(turned[0] is not None and turned[0] < 6, "%s stays with the player who is further away" % name)
    if t.expect(own[2] is not None, "%s does not attack even as this game's own: nothing to compare with" % name):
        t.expect(turned[2] is not None and turned[2] < own[2] + 10, "%s attacks after %s s, one of this game's own after %s s" % (name, turned[2], own[2]))


def made(t, g, kind, metres):
    x, y, z = t.play.pos(g)
    if not t.expect(npcs.spawn(t, g, kind, str(uuid.uuid4()), x + metres, y, z + 1), "%s: not made" % kind):
        return None
    e = t.until(lambda: next((e for e in enemies(t, g).values() if e["type"] == kind and e["defeat"] == -1), None), 10)
    return t.need(e, "the mod does not see the %s" % kind)["id"]


def leave(t, g, ph, key):
    ph.ask("see 1 %s 0" % key)
    ph.ask("stay 1 0")
    t.ask(g, "enemies kill %s" % key)
    t.expect(down_everywhere(t, key) is not None, "%s does not fall" % key)


def drone(t, g, ph):
    """Alone with him, so whoever is hit was hit by it."""
    t.play.teleport(g, *AWAY)
    time.sleep(4)
    key = made(t, g, "dron", 12)
    if key:
        own = before(t, g, key, 8, "drone_own")
        away_again(t, g, 0)
        t.play.teleport(g, *FAR)
        given(t, g, ph, key, 90, 0, "drone")
        compared(t, "drone", own, before(t, g, key, 8, "drone_turned"))
        leave(t, g, ph, key)


def samurai(t, g, ph):
    """Without his mission he only stands there, but whose he is follows who is near him."""
    t.play.teleport(g, *AWAY)
    time.sleep(3)
    key = made(t, g, "red_samurai", 12)
    if key:
        t.play.teleport(g, *FAR)
        given(t, g, ph, key, 90, 0, "samurai")
        got, _, _ = before(t, g, key, 6, "samurai", 12)
        t.expect(got is not None and got < 8, "the samurai stays with the player who is far away")
        leave(t, g, ph, key)


def bandit(t, g, ph):
    near = lambda: min((e for e in standing(enemies(t, g)).values() if e.get("seat", 0) == 0), key=lambda e: e["dist"])
    away_again(t, g, 4)
    own = before(t, g, near()["id"], 8, "bandit_own")
    away_again(t, g, 25)
    t.say("the camp's mood before the second", mood(t, g))
    key = near()["id"]
    given(t, g, ph, key, 90, 0, "bandit")
    compared(t, "bandit", own, before(t, g, key, 8, "bandit_turned"))
    ph.ask("see 1 %s 0" % key)
    ph.ask("stay 1 0")
    away_again(t, g, 4)


def test(t):
    g, ph = t.games[0], t.phantoms
    t.need(t.until(lambda: len(ph.all()) == 1 and not ph.wrong(), 40), "the phantom is not there: %s" % ph.wrong())
    t.need(t.until(lambda: len(standing(enemies(t, g))) >= 8, 40), "no bandits awake")
    drone(t, g, ph)
    samurai(t, g, ph)
    bandit(t, g, ph)

    # Made by the phantom's game, near the player here.
    t.need(npcs.ready(t, g, "mech_dog"), "the setup does not load")
    x, y, z = t.play.pos(g)
    setup = npcs._guid(npcs.SETUPS["mech_dog"][1])
    t.need(ph.ask("made 1 %s 36 %f %f %f" % (setup, x + 8, y, z + 1))["ok"], "not told")
    row = t.need(t.until(lambda: next((m for m in t.ask(g, "enemies made").get("made", []) if m["by"] != number(t, g)), None), 5), "the host has no row for it")
    ph.ask("see 1 %s %d" % (row["id"], bits(8)))
    dog = lambda: enemies(t, g, 300).get(row["id"])
    t0 = time.time()
    t.expect(t.until(dog, 20), "made in the other game, and not here: %s" % t.ask(g, "enemies made"))
    t.say("the copy stands here after %.1f s" % (time.time() - t0), dog(), t.ask(g, "enemies made")["made"])
    time.sleep(3)
    t.shot("copy")
    if dog():
        t.expect(dog()["frozen"] and dog()["off"] < 1, "it is no copy of his: %s" % dog())
    t.ask(g, "enemies own %s %d" % (row["id"], number(t, g)))
    ph.ask("see 1 %s 0" % row["id"])                        # his player goes away: it is this game's now
    time.sleep(4)
    d = dog()
    t.say("left to this game", d)
    if t.expect(d and not d["frozen"] and d["owner"] == number(t, g), "it does not live on here"):
        t.ask(g, "enemies kill %s" % d["id"])
        t.expect(down_everywhere(t, d["id"]) is not None, "it does not fall")
        time.sleep(2)
        t.shot("copy_dead")
    t.say("counters", {k: v for k, v in t.ask(g, "status")["features"]["enemies"]["counters"].items() if v and k in ("made_here", "copies_made", "copies_failed", "made_gone", "nameless", "defeat_failed", "handovers", "taken_over", "slowest_us")})
