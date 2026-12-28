# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""What several tests in tests/live need. t is what tools/testq.py hands a test (docs/testenv.md, "The queue")."""
import math, struct, time

from longtest import KINDS, RECOVERIES, TERMINAL, YARD              # places, cargo and orders of the save complete-100


def everywhere(t, f, seconds=12, games=None):
    """True as soon as f(game) is true in every game."""
    return bool(t.until(lambda: all(f(g) for g in games or t.games), seconds))


def number(t, g):
    return t.ask(g, "status")["self"]


def line_up(t, x=YARD[0], y=YARD[1], step=(4, 0)):
    """Everybody side by side on the ground, in the yard if nothing else is said."""
    t.together(lambda g: t.play.teleport(g, x + step[0] * t.games.index(g), y + step[1] * t.games.index(g), YARD[2]))


def settled(t, what, seconds=30):
    t.say("all games equal after " + what + "?")
    ok = t.settled(seconds)                 # it records by itself what differs
    if not ok:                              # of the campaign only that something does: these say what
        for g in t.games:
            t.say(g, *(str(t.ask(g, "campaign " + x))[:900] for x in ("facts differ", "missions differ")))
    return ok


# ---------------------------------------------------------------- cargo

def piece(t, g, key):
    r = t.ask(g, "cargo show " + key)
    return r["piece"] if r["ok"] else {"where": "none", "here": "none"}


def held(t, g, player):
    return {p["id"] for p in t.ask(g, "cargo held %d" % player)["pieces"]}


def make(t, g, kind=0):
    """A new piece in this player's hands: its id, or None."""
    me = number(t, g)
    before = held(t, g, me)
    t.ask(g, "cargo make %s 1" % KINDS[kind % len(KINDS)])
    new = t.until(lambda: held(t, g, me) - before, 15)
    return new.pop() if new else None


def held_by(t, key, who, games=None):
    """who: a game, or the number of a player without one."""
    me = who if isinstance(who, int) else number(t, who)

    def right(g):
        p = piece(t, g, key)
        return p["where"] == "player" and p["holder"] == me and p["here"] in (("player",) if g == who else ("parked", "absent"))
    return everywhere(t, right, games=games)


def on_ground(t, key):
    return everywhere(t, lambda g: piece(t, g, key)["where"] == "ground" == piece(t, g, key)["here"])


def take(t, g, key):
    """As a player would: when the game says no, again a moment later."""
    r = {}
    return bool(t.until(lambda: r.update(t.ask(g, "cargo take " + key)) or r["ok"], 5)) and held_by(t, key, g)


def order_with_cargo(t):
    """Takes on an order that has pieces of its own: they are there from then on. Its number, or None."""
    for m in RECOVERIES:
        if t.ask(t.games[0], "campaign start " + m)["ok"] and t.until(lambda: t.ask(t.games[0], "cargo order " + m)["pieces"], 15):
            time.sleep(2)
            return m


def delete(t, keys):
    for k in keys:
        p = piece(t, t.games[0], k)             # who holds it takes it away, else the host
        t.ask(next((g for g in t.games if p["where"] == "player" and p["holder"] == number(t, g)), t.games[0]), "cargo delete " + k)
    t.expect(everywhere(t, lambda g: all(piece(t, g, k)["where"] in ("gone", "none") for k in keys)), "pieces taken away are left")


def save_and_load(t):
    """The host's save, loaded again for everybody."""
    n = {g: t.play.state(g)["serial"] for g in t.games}
    made = lambda: t.ask(t.games[0], "status")["transfer"]
    before = made()["serial"]
    t.need(t.until(lambda: t.ask(t.games[0], "save")["ok"], 20) and t.until(lambda: made()["serial"] > before and made()["make"] == "idle", 60), "the host cannot save")
    t.need(t.until(lambda: t.ask(t.games[0], "save load")["ok"], 20), "the host cannot load")
    t.need(t.until(lambda: all(t.play.state(g)["serial"] > n[g] and t.play.in_world(g) for g in t.games), 150), "not everybody is back after the load")
    time.sleep(10)


# ---------------------------------------------------------------- buildings, vehicles

def shown(t, g, i):
    """A building as one game has it: (level, materials, removing), or None."""
    r = t.ask(g, "structures show %d" % i)
    return (r["level"], r["materials"], r["removing"]) if r["ok"] else None


def rows(t, g):
    return {x["key"]: x for x in t.ask(g, "vehicles table")["table"]}


def spawn(t, g, kind, metres):
    """A vehicle of the player's own, as a garage gives it: its key, or None."""
    host = t.games[0]
    old = set(rows(t, host))
    t.expect(t.ask(g, "vehicles spawn %s %d" % (kind, metres))["ok"], "%s gets no %s" % (g, kind))
    new = t.until(lambda: set(rows(t, host)) - old, 25)
    return new.pop() if new else None


# ---------------------------------------------------------------- enemies

def health(t, g):
    """This player's own life, as his game has it (docs/re/player-entity.md, 8)."""
    p = t.play._ptr
    entity = p(g, p(g, p(g, p(g, 0x14623DF40) + 0x40)) + 0x48)
    return struct.unpack("<ff", bytes.fromhex(t.ask(g, "read %d 8" % (p(g, entity + 0x56E8) + 0xD8))["hex"]))


def heal(t, g):
    p = t.play._ptr
    entity = p(g, p(g, p(g, p(g, 0x14623DF40) + 0x40)) + 0x48)
    life = p(g, entity + 0x56E8)
    t.ask(g, "write %d %s" % (life + 0xD8, struct.pack("<f", health(t, g)[1]).hex()))


def senses(t, g, fill=False):
    """How awake this player is, and at most: electric weapons take no life, they empty this, and at 0 he is knocked out."""
    p = t.play._ptr
    entity = p(g, p(g, p(g, p(g, 0x14623DF40) + 0x40)) + 0x48)
    at = p(g, entity + 0x56E8) + 0x104
    v = struct.unpack("<ff", bytes.fromhex(t.ask(g, "read %d 8" % at)["hex"]))
    if fill:
        t.ask(g, "write %d %s" % (at, struct.pack("<f", v[1]).hex()))
    return v


def enemies(t, g, metres=200):
    return {e["id"]: e for e in t.ask(g, "enemies near %d" % metres).get("enemies", [])}


def standing(all, kinds=("bandit",)):
    return {i: e for i, e in all.items() if e["defeat"] == -1 and e["table"] == -1 and e["type"] in kinds and e["awake"]}


def same_enemies(t):
    return everywhere(t, lambda g: t.ask(g, "enemies hash")["hash"] == t.ask(t.games[0], "enemies hash")["hash"], 15)


def down_everywhere(t, key, metres=250, seconds=6):
    """Seconds until it is down in every game, or None."""
    t0 = time.time()
    ok = everywhere(t, lambda g: (enemies(t, g, metres).get(key) or {"defeat": 0})["defeat"] != -1, seconds)
    return round(time.time() - t0, 2) if ok else None


def open_map(t, g):
    """The ring terminal, which begins with the map."""
    on = lambda: int(t.ask(g, "read %d 1" % (t.play._ptr(g, 0x14623E4C0) + 0x160))["hex"], 16) >> 5 & 1
    for button, ms in (("start", 120), ("back", 120), ("back", 900)):
        t.play.pad(g, buttons=button, ms=ms)
        if t.until(on, 2.5):
            return True
    return t.expect(False, "%s has no map" % g)


def in_front(e, metres):
    """The place so far in front of him, looking at him."""
    fx, fy = math.cos(e["yaw"]), math.sin(e["yaw"])
    return e["x"] + metres * fx, e["y"] + metres * fy, e["z"] + 1, math.atan2(-fy, -fx)

def seen_from(t, g, e, metres):
    """The place from which this player's camera, which keeps its direction, has him in the picture, a little beside Sam."""
    c = struct.unpack("<3d9f", bytes.fromhex(t.ask(g, "read %d 60" % (t.play._ptr(g, 0x14623DEB0) + 0xA0))["hex"]))
    n = math.hypot(c[6], c[7]) or 1
    fx, fy = c[6] / n, c[7] / n
    return e["x"] - metres * fx + 1.5 * fy, e["y"] - metres * fy - 1.5 * fx, e["z"] + 1, math.atan2(fy, fx)


# ---------------------------------------------------------------- two in one truck

LEFT = 2.1                                  # metres from the truck's middle to somebody who stands at its left door


def the_truck(t):
    """The truck of the spot, once the host has it: its key."""
    host = t.games[0]
    return t.need(t.until(lambda: next((k for k, r in rows(t, host).items() if r["kind"] == "truck" and r["here"] and not r["gone"] and t.play.vehicle(host, k, 60)), None), 10), "no truck near the host")


def ride(t, g):
    return t.ask(g, "vehicles state").get("ride") or {}


def drives(t, g, key):
    return (t.ask(g, "vehicles state").get("seat") or {}).get("key") == key and not ride(t, g).get("passenger")


def axes(t, g, key):
    """Where a vehicle is in one game, and its axes: right, ahead, up."""
    b = bytes.fromhex(t.ask(g, "read %s 64" % hex(int(t.play.vehicle(g, key, 200)["at"], 16) + 0xE8))["hex"])
    return struct.unpack("3d", b[:24]), struct.unpack("9f", b[24:60])


def beside_it(t, g, key, right, ahead, up=0.5):
    """This player to a place in the vehicle's own frame, looking at it."""
    p, r = axes(t, g, key)
    x, y, z = (p[i] + right * r[i] + ahead * r[3 + i] for i in range(3))
    t.play.put(g, x, y, z + up, math.atan2(p[1] - y, p[0] - x))


def gets_beside(t, g, key):
    beside_it(t, g, key, -LEFT, 1)
    time.sleep(2.4)                         # a press right after the jump is lost
    t.play.pad(g, buttons="x", ms=200)
    return bool(t.until(lambda: ride(t, g).get("passenger") and ride(t, g)["beside"] < -0.79, 8))


def both_in(t, key, driver, rider):
    t.need((drives(t, driver, key) or t.play.get_on(driver, key)) and drives(t, driver, key), "%s is not at the wheel" % driver)
    time.sleep(2)
    t.need(gets_beside(t, rider, key), "%s does not get in beside %s" % (rider, driver))
    t.expect(everywhere(t, lambda g: rows(t, g)[key]["rider"] == number(t, rider)), "not everybody knows that %s sits there" % rider)


def walks(t, g):
    """He stands on his own feet and goes where the stick says."""
    def goes():
        p = t.play.pos(g)
        t.play.pad(g, 0, 1, 900)
        return math.dist(p[:2], t.play.pos(g)[:2]) > 1
    return any(goes() or t.play.pad(g, 1, 0, 600) for _ in range(4))

# ---------------------------------------------------------------- what a player earned (docs/re/progress.md)

EARNED = ("points", "since", "likes", "skills", "active", "music", "training", "presets")       # of `progress state`


def earn(t, g):
    """Something of everything, as if he had played for it: what of EARNED is another now. In a finished save every skill is unlocked already."""
    ptr = t.play._ptr
    peek = lambda g, at, n: bytes.fromhex(t.ask(g, "read %d %d" % (at, n))["hex"])
    poke = lambda g, at, data: t.ask(g, "write %d %s" % (at, data.hex()))
    s = t.ask(g, "progress state")
    for line in ("points 0 %d" % abs(s["points"][0] - 1234), "points 3 %d" % abs(s["points"][3] - 77),          # a finished save has the most there is
                 "count 0 7", "count 40 %d" % (s["counts"][40] + 5), "sum 1 %f" % (s["sums"][1] + 5000),
                 "like 0 %d" % (s["likes"][0] + 4321), "like 10 %d" % (s["likes"][10] + 21), "like 40 %d" % (s["likes"][40] + 3), "preset 1 Guest"):
        t.expect(t.ask(g, "progress " + line)["ok"], line)
    locked = [i for i in range(4, 55) if i not in s["skills"]]
    unlocked = next((i for i in locked if t.ask(g, "progress unlock %d" % i)["ok"]), None)
    t.say("unlocked", unlocked, "of", locked)
    if s["active"]:                             # one off and on again: the same skills in another order, and the last one off
        t.expect(t.ask(g, "progress switch %d 0" % s["active"][0])["ok"] and t.ask(g, "progress switch %d 1" % s["active"][0])["ok"], "a skill cannot be switched")
        if len(s["active"]) > 1:
            t.expect(t.ask(g, "progress switch %d 0" % s["active"][1])["ok"], "a skill cannot be switched off")
    else:
        t.expect(any(t.ask(g, "progress switch %d 1" % i)["ok"] for i in s["skills"]), "no skill can be switched on")
    music = ptr(g, 0x14623E630)
    volume = struct.unpack("<I", peek(g, music + 0x1908, 4))[0]
    t.say("volume of the music", volume)
    poke(g, music + 0x1908, struct.pack("<I", volume // 2 if volume > 1 else 50))
    results = ptr(g, 0x14623E498)
    table, places = ptr(g, results + 0x3A0), struct.unpack("<i", peek(g, results + 0x3AC, 4))[0]
    for i in range(places):
        key, value, n, mark = struct.unpack("<QIiI", peek(g, table + i * 24, 20))
        if mark and n:
            t.say("a training result of", hex(key), value)
            poke(g, table + i * 24 + 8, struct.pack("<I", value - 1 if value else 1))
            break
    return [k for k in EARNED if k != "since" and (k != "skills" or unlocked is not None)]


def free_hands(t, g):
    """What he holds goes on his back: with a weapon in his hands LB aims and scans nothing."""
    armed = lambda: any(x.get("joint") in (27, 28) for x in t.ask(g, "gear list")["pieces"])
    for _ in range(4):
        if not armed():
            return True
        t.play.pad(g, buttons="right", ms=120)
        time.sleep(1.5)
    return not armed()


def switch_lamp(t, g, picture=None):
    """The Odradek's light has no button of its own on the pad: it is in the wheel of the left button, below on the left."""
    t.play.pad(g, buttons="left", ms=900, wait=False)
    time.sleep(0.6)
    t.play.pad(g, buttons="left", rx=-0.87, ry=-0.5, ms=1400, wait=False)
    time.sleep(1)
    if picture:
        t.shot(picture)
    t.play.pad(g, buttons="left+a", rx=-0.87, ry=-0.5, ms=200)
    t.play.pad(g, buttons="b", ms=120)
    time.sleep(0.5)
