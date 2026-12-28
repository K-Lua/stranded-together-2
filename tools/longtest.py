"""The standard long test: one session with everything that players do, checked in every game after every step.
Normally it goes through the test queue: python tools/testq.py submit long --label <you> (tests/live/long.py). By hand, with a turn of your own:

    python -u tools/longtest.py 2            starts host + g1 (tools/live2.sh), plays, stops them. 3: host + g1 + g2
    python -u tools/longtest.py 3 --attach   uses the run that is going on, and leaves it running
        --only orders,fight                  only these steps (names: STEPS below)
        --minutes 15                         walks on at the end until the session is that old
        --phantoms 6                         and that many players without a game (tests/phantoms.cpp), who hold the table and carry cargo too:
                                             the PC has the memory for two or three real games, a session can have eight players

Everything is done by every player in turn, never "host and guest". Each step ends with a check: all tables equal in all games, nothing
open, every type confirmed by everybody. What does not hold is printed as FAIL and counted; the exit code is 0 only when nothing failed.
The numbers of the whole time (frame time, memory, what stayed unconfirmed) come at the end, and in longtest.json in the run's folder.
The save is the test save complete-100; the places and orders below are of that save."""
import argparse, collections, itertools, json, os, random, re, statistics, subprocess, sys, threading, time

import psutil

from play import *

TERMINAL = (-497.4, 132.66)                 # The Metagenomicist; the cabin is entered from the north east
YARD = (-484.0, 146.0, 277.0)               # open ground in front of it
CAMP = (-945.0, 462.0, 200.0)               # a bandit camp
RECOVERIES = ["000003120003707a", "0000031200037085"]   # orders whose pieces lie in the open and end at that terminal
KINDS = ["6eb6c15d", "62a3e56f"]            # cargo whose model is always loaded
BUILDINGS = ["postbox", "generator", "watchtower"]
RESTLESS = {"body", "presence", "enemies", "enemy views"}   # types with something on its way at any moment

STILL = {1, 10, 11, 20, 21, 22, 23, 25, 32, 40, 43}     # cargo, orders, facts, corpus, buildings, roads: equal when nobody does anything

G = []                                      # the games that should run now
T0 = time.time()
fails = []
ghosts = None


def say(*a):
    print("%5.0f" % (time.time() - T0), *a, flush=True)


def fail(what):
    fails.append((round(time.time() - T0), what))
    say("FAIL", what)


def expect(ok, what):
    if not ok:
        fail(what)
    return ok


def everywhere(f, seconds=12, games=None):
    """True as soon as f(game) is true in every game."""
    return until(lambda: all(f(g) for g in games or G), seconds) is not None


def together(f, games=None):
    """f(game) in all of them at the same time; {game: result}."""
    out = {}

    def one(g):
        try:
            out[g] = f(g)
        except Gone:
            fail("%s does not answer" % g)
        except Exception as e:              # a step that breaks for one player must not hide what the others do
            fail("%s: %s: %r" % (g, getattr(f, "__name__", "step"), e))
    t = [threading.Thread(target=one, args=(g,)) for g in games or list(G)]
    [x.start() for x in t]
    [x.join() for x in t]
    return out


def number(g):
    return ask(g, "status")["self"]


class Phantoms:
    """Players 3 to 8 without a game of their own."""

    def __init__(self, n):
        self.n = n
        exe = os.path.join(ROOT, os.environ.get("BUILD", "build"), "tests", "Release", "st2_phantoms.exe")   # as old as the mod in the games: another version is turned away
        self.p = subprocess.Popen([exe, os.path.join(run_dir(), "g1", "st2.ini"), str(n)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) if n else None

    def ask(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        return json.loads(self.p.stdout.readline())

    def all(self):
        return self.ask("status")["phantoms"] if self.p else []

    def stand(self, on):
        if self.p:
            self.ask("stand %d" % on)

    def wrong(self):
        """Who has not the whole table, or another one than the rest. (That theirs is the host's he checks himself: confirmed().)"""
        a = self.all()
        v = ["p%d is not there" % x["n"] for x in a if x.get("state") != 2 or not x["synced"]]
        if v:
            return v
        return ["p%d: type %s differs" % (x["n"], t) for x in a for t in x["types"] if int(t) in STILL and x["types"][t] != a[0]["types"][t]]

    def end(self):
        if self.p:
            self.p.stdin.close()
            self.p.wait(10)


# ---------------------------------------------------------------- watching, all the time

class Watch(threading.Thread):
    """Reads what the games write once a second. Asks them nothing, so it does not disturb."""

    def __init__(self):
        super().__init__(daemon=True)
        self.rows = collections.defaultdict(list)       # game -> (t, fps, tick, tick_max, private MB)
        self.behind = collections.defaultdict(int)      # (seen by, player, type) -> longest wait in ms
        self.heals = collections.Counter()
        self.bad = {}
        self.errors = {}
        self.stop = False
        self.low = 1e9
        self.after = []                                 # [step, {game: private MB}]: a game that was started again begins anew, so quarters say little about growth

    def run(self):
        while not self.stop:
            time.sleep(1)
            free = psutil.virtual_memory().available / 2**30
            self.low = min(self.low, free)
            if free < 6:
                fail("only %.1f GB of memory left: the run is stopped" % free)
                subprocess.run([os.path.join(ROOT, "build", "tools", "st2-testenv.exe"), "stop", os.path.basename(run_dir())])
                os._exit(3)
            for g in list(G):
                try:
                    with open(os.path.join(run_dir(), g, "status.json"), encoding="utf-8") as f:
                        s = json.load(f)
                    if time.time() * 1000 - s["t"] > 4000:
                        continue
                    self.look(g, s)
                except (OSError, ValueError, KeyError, psutil.Error):
                    pass

    def look(self, g, s):
        w = s["game_state"]
        t = round(time.time() - T0)
        for e in s["errors"]:
            if (g, e["t"], e["text"]) not in self.errors:
                self.errors[g, e["t"], e["text"]] = t
                say("ERROR in", g + ":", e["text"][:200])
        for n, f in s["features"].items():
            if f["state"] not in ("ok", "waiting") and (g, n, f["state"]) not in self.bad:
                self.bad[g, n, f["state"]] = f["note"]
                fail("feature %s in %s is %s: %s" % (n, g, f["state"], f["note"]))
        if w["phase"] != "world" or not w["in_session"]:
            return
        self.rows[g].append((t, w["fps"], w["tick_ms"], w["tick_max_ms"], psutil.Process(s["pid"]).memory_info().private / 2**20))
        for p in s["players"]:
            if not p.get("synced") or p.get("phase") != "world":
                continue
            for n, x in p.get("types", {}).items():
                self.behind[g, p["id"], n] = max(self.behind[g, p["id"], n], x["behind_ms"])
                self.heals[g, p["id"], n] = max(self.heals[g, p["id"], n], x["heals"])

    def mark(self, step):
        self.after.append([step, {g: round(r[-1][4]) for g, r in list(self.rows.items()) if g in G}])

    def report(self):
        out = {"free_gb_least": round(self.low, 1), "games": {}, "private_mb_after": self.after, "waited_longest_ms": {}, "heals": {}}
        for g, r in self.rows.items():
            parts = [r[i * len(r) // 4:(i + 1) * len(r) // 4] for i in range(4)]
            o = out["games"][g] = {"seconds_in_world": len(r)}
            for name, i in (("fps", 1), ("tick_ms", 2), ("tick_max_ms", 3), ("private_mb", 4)):
                o[name + "_by_quarter"] = [round(statistics.mean(x[i] for x in p), 2) for p in parts if p]
            o["fps_least"] = min(x[1] for x in r)
            o["tick_max_ms_worst"] = max(x[3] for x in r)
            say(g, json.dumps(o))
        worst = collections.defaultdict(int)
        for (g, p, n), ms in self.behind.items():
            worst[n] = max(worst[n], ms)
        out["waited_longest_ms"] = dict(sorted(worst.items(), key=lambda x: -x[1]))
        out["heals"] = {"%s to %s %s" % k: v for k, v in self.heals.items() if v}
        say("longest wait for a confirmation, ms:", json.dumps(out["waited_longest_ms"]))
        say("types sent again because a copy differed:", json.dumps(out["heals"]))
        return out


# ---------------------------------------------------------------- is everything equal?

def tables(g):
    c = ask(g, "cargo hash")
    m = ask(g, "campaign hash")
    return {"structures": ask(g, "structures hash").get("hash"), "vehicles": ask(g, "vehicles hash").get("hash"), "enemies": ask(g, "enemies hash").get("hash"),
            "weather": ask(g, "weather hash").get("hash"), "cargo": c.get("table"), "cargo open": c.get("open"), "cargo wrong": c.get("wrong"),
            "campaign": m["table"]["all"], "campaign here": m["here"]["all"]}


def confirmed():
    """What some player has not confirmed though it stands still. Empty: all is well."""
    v = []
    for g in G:
        for p in ask(g, "status")["players"]:
            if not p.get("types"):
                continue                    # another guest, seen by a guest: the host speaks for him
            if not p["synced"]:
                v.append("%s: player %d has not the whole table" % (g, p["id"]))
            for n, x in p["types"].items():
                if x["behind"] and (n not in RESTLESS or x["behind_ms"] > 10000):
                    v.append("%s: player %d, %s: %d behind, %d ms" % (g, p["id"], n, x["behind"], x["behind_ms"]))
    return v


def check(name, seconds=30):
    """All games equal, within some seconds of standing still."""
    last = [None]

    def same():
        for g in G:
            if in_seam(g):                          # he fell somewhere on his way
                say(g, "died on the way")
                repatriate(g)
        if not all(in_world(g) for g in G):
            last[0] = {g: ask(g, "status")["game_state"]["phase"] for g in G}
            return False
        t = {g: tables(g) for g in G}
        a = t[G[0]]
        d = {k: {g: t[g][k] for g in G} for k in a if len({t[g][k] for g in G}) > 1 or t[G[0]][k] is None}
        for g in G:
            if t[g]["cargo open"] or t[g]["cargo wrong"]:
                d["cargo in " + g] = (t[g]["cargo open"], t[g]["cargo wrong"])
            if t[g]["campaign"] != t[g]["campaign here"]:
                d["campaign in " + g] = "here is not the table"
        c = confirmed() + ghosts.wrong()
        if c:
            d["unconfirmed"] = c
        if d:
            last[0] = d
        return not d
    t = time.time()
    if until(same, seconds, 0.5):
        say("same in all games after %s (%.1f s)" % (name, time.time() - t))
        if time.time() - t > 10:
            say("  what took so long:", json.dumps(last[0]))
    else:
        fail("after %s the games differ: %s" % (name, json.dumps(last[0])))
    n = {g: ask(g, "status")["features"].get("players", {}).get("counters", {}).get("drawn") for g in G}
    expect(until(lambda: all(ask(g, "status")["features"]["players"]["counters"].get("drawn") == len(G) - 1 + ghosts.n for g in G), 15), "bodies drawn after %s: %s" % (name, n))


def picture(name):
    """Everybody in a ring in the yard; each in turn steps back until his camera has all the others in front of him."""
    def spot(g, r=1.8):
        a = 2 * math.pi * G.index(g) / len(G)
        return YARD[0] + r * math.cos(a), YARD[1] + r * math.sin(a), YARD[2] + 0.5
    together(lambda g: teleport(g, *spot(g)))
    for g in G:
        for _ in range(3):                           # the camera looks where "forward" on the stick leads
            p = pos(g)
            pad(g, 0, 1, 500)
            time.sleep(0.4)
            q = pos(g)
            if math.dist(p, q) > 0.3:
                break
        a = math.atan2(q[1] - p[1], q[0] - p[0])
        put(g, YARD[0] - 5 * math.cos(a), YARD[1] - 5 * math.sin(a), YARD[2] + 0.5, a)
        time.sleep(1.5)
        ask(g, "shot %s_%s" % (name, g))
        time.sleep(0.4)
        put(g, *spot(g))


# ---------------------------------------------------------------- what players do

def wander(g, seconds, busy=None):
    """Walks about, now and then with a jump. busy(g, n): something to do between two walks."""
    r = random.Random(g)
    end = time.time() + seconds
    way = 0.0
    for n in itertools.count():
        if time.time() > end:
            return way
        p = pos(g)
        pad(g, r.uniform(-.6, .6), 1 if n % 4 != 3 else -1, 1500, "a" if n % 5 == 4 else "-")
        way += math.dist(p, pos(g))
        if busy:
            busy(g, n)


def piece(g, key):
    r = ask(g, "cargo show " + key)
    return r["piece"] if r["ok"] else {"where": "none", "here": "none"}


def held_by(key, who):
    me = who if isinstance(who, int) else number(who)

    def right(g):
        p = piece(g, key)
        return p["where"] == "player" and p["holder"] == me and p["here"] in (("player",) if g == who else ("parked", "absent"))
    return everywhere(right)


def on_ground(key, where=None):
    def right(g):
        p = piece(g, key)
        return p["where"] == "ground" and p["here"] == "ground" and (where is None or math.dist(p["pos"][:2], where[:2]) < 4)
    return everywhere(right)


def take(g, key):
    """As a player would: when the game says no, again a moment later."""
    r = {}
    if not until(lambda: r.update(ask(g, "cargo take " + key)) or r["ok"], 5, 0.5):
        say(g, "cannot take", key + ":", r.get("error"))
        return False
    return held_by(key, g)


def step_cargo():
    """Each makes a piece, puts it down, and the next player picks it up and carries it away: hand to hand, all round."""
    together(lambda g: teleport(g, YARD[0] + 4 * G.index(g), YARD[1], YARD[2]))
    before = {g: {p["id"] for p in ask(g, "cargo held %d" % number(g))["pieces"]} for g in G}
    for g in G:
        ask(g, "cargo make %s 1" % KINDS[G.index(g) % len(KINDS)])
    made = {}
    for g in G:
        new = until(lambda: {p["id"] for p in ask(g, "cargo held %d" % number(g))["pieces"]} - before[g], 15)
        if expect(new, "%s has no new piece of cargo" % g):
            made[g] = new.pop()
            expect(held_by(made[g], g), "the piece %s made by %s is not in his hands everywhere" % (made[g], g))
    for turn in range(len(G) + 1):
        def hand_on(g):
            key = made.get(G[(G.index(g) - turn) % len(G)])
            if not key:
                return
            wander(g, 6)
            expect(ask(g, "cargo drop " + key)["ok"], "%s cannot put down %s" % (g, key))
            expect(on_ground(key, pos(g)), "%s, put down by %s, does not lie there everywhere" % (key, g))
        together(hand_on)

        def pick_up(g):
            key = made.get(G[(G.index(g) - turn - 1) % len(G)])
            if key:
                q = piece(g, key)["pos"]
                teleport(g, q[0], q[1], q[2])
                expect(take(g, key), "%s, picked up by %s, is not his everywhere" % (key, g))
        together(pick_up)
    together(lambda g: [ask(g, "cargo drop " + k) for k in made.values() if piece(g, k)["where"] == "player" and piece(g, k)["holder"] == number(g)])
    # Everybody grabs for the same piece at the same moment: one has it, and all agree who.
    if made:
        key = next(iter(made.values()))
        for _ in range(5):
            if not expect(on_ground(key), "%s does not lie on the ground everywhere" % key):
                break
            q = piece(G[0], key)["pos"]
            together(lambda g: teleport(g, q[0] + G.index(g), q[1], q[2]))
            together(lambda g: ask(g, "cargo take " + key))
            one = until(lambda: len({(piece(g, key)["where"], piece(g, key).get("holder")) for g in G}) == 1 and piece(G[0], key)["where"] == "player" and
                        sum(piece(g, key)["here"] == "player" for g in G) == 1, 12)
            if not expect(one, "all grabbed %s at once: %s" % (key, {g: (piece(g, key)["where"], piece(g, key).get("holder"), piece(g, key)["here"]) for g in G})):
                break
            who = next(g for g in G if number(g) == piece(G[0], key)["holder"])
            ask(who, "cargo drop " + key)


def any_order(accept):
    """accept(id) for one open order after the other, until one runs in all games."""
    for m in ask("host", "campaign missions open")["missions"]:
        if m["type"] == 18 and m["run"] == 10 and m["id"] not in RECOVERIES:
            accept(m["id"])
            if everywhere(lambda g: order(g, m["id"]).get("run") == 20, 8):
                return m["id"]
    fail("no order could be accepted in all games")


def given_up(m, who):
    expect(everywhere(lambda g: order(g, m).get("run") not in (20, 90, 100)), "order %s, given up by %s, still runs somewhere" % (m, who))


def phantoms_do_the_rest(ids):
    """An order, a building and a bike, each by somebody who is neither the host nor the first guest."""
    last = ghosts.n
    m = any_order(lambda m: ghosts.ask("start %d %s" % (last, m)))
    if m:
        other = max(2, last - 1)
        ghosts.ask("cancel %d %s" % (other, m))
        given_up(m, "p%d" % other)
        say("order", m, "accepted by p%d and given up by p%d" % (last, other))
    i = ask("host", "structures build generator 9").get("id")
    expect(everywhere(lambda g: show(g, i), 25), "the building for the phantoms is not everywhere")
    first = show("host", i)
    if first:
        payers = [n for n in ids if n != 1]
        for n in payers:
            ghosts.ask("pay %d %x 6 %d" % (n, i, 10 + n))
        want = first[1][1] + sum(10 + n for n in payers)
        expect(everywhere(lambda g: show(g, i)[1][1] == want), "the phantoms paid at once, %d wanted: %s" % (want, {g: show(g, i) for g in G}))
        ask("host", "structures remove %d" % i)
    old = {x["key"] for x in ask("host", "vehicles table")["table"]}
    ask("host", "vehicles spawn bike 9")

    def row(g, key):
        return next((x for x in ask(g, "vehicles table")["table"] if x["key"] == key), None)
    key = until(lambda: [x["key"] for x in ask("host", "vehicles table")["table"] if x["key"] not in old], 25)
    if expect(key and everywhere(lambda g: row(g, key[0]) and row(g, key[0])["here"], 25), "the bike for the phantoms is not everywhere"):
        key = key[0]
        ghosts.ask("seat %d %s" % (last, key))
        expect(everywhere(lambda g: row(g, key)["driver"] == ids[last]), "p%d does not drive everywhere" % last)
        off = []
        way = {g: 0.0 for g in G}
        was = {}
        for _ in range(16):
            for g in G:
                x = row(g, key)
                off.append(x["off"])
                way[g] += math.dist(was.get(g, (x["x"], x["y"])), (x["x"], x["y"]))
                was[g] = (x["x"], x["y"])
            time.sleep(0.4)
        expect(min(way.values()) > 10 and statistics.median(off) < 1.5, "the bike p%d drives: moved %s m, off %s" % (last, way, off))
        for g in G:
            ask(g, "shot phantom_rides_%s" % g)
        ghosts.ask("left %d %s" % (last, key))
        expect(everywhere(lambda g: row(g, key)["owner"] == 0 and row(g, key)["off"] < 4.2), "p%d got off, and the bike is not the host's again" % last)
        ask("host", "vehicles remove " + key)


def step_phantoms():
    """Those without a game carry too. What they do has to reach every game; one goes with a piece in his hands, one loses the line."""
    if not ghosts.n:
        return
    together(lambda g: teleport(g, YARD[0] + 4 * G.index(g), YARD[1], YARD[2]))
    ids = {x["n"]: x["id"] for x in ghosts.all()}
    had = {p["id"] for p in ask("host", "cargo held 0")["pieces"]}
    pieces = {}
    for n in ids:
        ask("host", "cargo make %s 1" % KINDS[n % 2])
        new = until(lambda: {p["id"] for p in ask("host", "cargo held 0")["pieces"]} - had, 15)
        if not expect(new, "the host has no new piece of cargo"):
            return
        pieces[n] = new.pop()
        had.add(pieces[n])
        ask("host", "cargo drop " + pieces[n])
    expect(everywhere(lambda g: all(piece(g, k)["here"] == "ground" for k in pieces.values()), 20), "the pieces for the phantoms do not lie everywhere")
    time.sleep(2)
    for n, k in pieces.items():
        expect(ghosts.ask("take %d %s" % (n, k))["ok"], "p%d cannot take" % n)
    for n, k in pieces.items():
        expect(held_by(k, ids[n]), "%s, taken by p%d, is not his everywhere: %s" % (k, n, {g: piece(g, k) for g in G}))
    for n, k in pieces.items():
        if n > 2:
            ghosts.ask("drop %d %s" % (n, k))
            expect(on_ground(k), "%s, put down by p%d, does not lie there everywhere" % (k, n))
            g = G[n % len(G)]
            if expect(take(g, k), "%s, picked up by %s after p%d, is not his everywhere" % (k, g, n)):
                ask(g, "cargo drop " + k)
    ghosts.ask("leave 1")
    expect(on_ground(pieces[1]), "p1 left, and what he carried does not lie anywhere")
    if ghosts.n > 1:
        ghosts.ask("crash 2")
        time.sleep(12)
        expect(everywhere(lambda g: piece(g, pieces[2])["where"] == "player"), "p2 lost the line, and his cargo with it")
        ghosts.ask("join 2")
        expect(until(lambda: next(x for x in ghosts.all() if x["n"] == 2)["synced"], 40), "p2 is back and has not the whole table")
        expect(next(x for x in ghosts.all() if x["n"] == 2)["id"] == ids[2], "p2 is back under another number")
        ghosts.ask("drop 2 " + pieces[2])
        expect(on_ground(pieces[2]), "%s, put down by p2 after he was back, does not lie there everywhere" % pieces[2])
    phantoms_do_the_rest(ids)
    ghosts.ask("join 1")
    expect(until(lambda: not ghosts.wrong(), 40), "not all phantoms are back with the whole table: %s" % ghosts.wrong())


def at_terminal(g):
    s = state(g)
    return "TerminalOperation" in s["bits"] or s["phase"] != "world"


def open_terminal(g):
    """In at the door and up to the desk. The others must not stand there or on the way: bodies are solid."""
    r = random.Random(g)
    for _ in range(8):
        put(g, -489, 141, 278, math.atan2(-6.4, -5.9))
        time.sleep(1.2)
        walk_to(g, -494.0, 135.4, 0.7, 10)
        for _ in range(4):
            walk_to(g, r.uniform(-496.5, -495.6), r.uniform(132.7, 133.6), 0.45, 4)
            p = pos(g)                          # looking past the desk, x makes him sit down
            put(g, *p, math.atan2(TERMINAL[1] - p[1], TERMINAL[0] - p[0]), exact=True)   # not onto the roof
            time.sleep(0.4)
            pad(g, buttons="x", ms=1100)
            if until(lambda: at_terminal(g), 1.5):
                time.sleep(2.5)
                return True
    return False


def order(g, i):
    return ask(g, "campaign mission " + i).get("mission", {})


def step_orders():
    """Each order is accepted by one player, its pieces are carried by all, and another one hands it in at the real terminal."""
    ghosts.stand(True)
    for i, m in enumerate(RECOVERIES):
        taker, giver = G[(i + 1) % len(G)], G[(i + len(G) - 1) % len(G)] if len(G) > 2 else G[(i + 1) % len(G)]
        done = order(taker, m).get("successes", 0)
        expect(ask(taker, "campaign start " + m)["ok"], "%s cannot accept %s" % (taker, m))
        if not expect(everywhere(lambda g: order(g, m).get("run") == 20), "order %s, accepted by %s, does not run everywhere" % (m, taker)):
            continue
        ids = until(lambda: [p["id"] for p in ask(taker, "cargo order " + m)["pieces"] if p["where"] == "ground"], 20)
        if not expect(ids, "order %s has no pieces" % m):
            continue
        say("order", m, "accepted by", taker, "with", len(ids), "pieces")
        share = {g: ids[k::len(G)] for k, g in enumerate(G)}

        def fetch(g):
            for key in share[g]:
                q = piece(g, key)["pos"]
                if math.dist(q, pos(g)) < 1200:      # the farther ones are fetched without the way
                    teleport(g, q[0] + 1, q[1] + 1, q[2])
                expect(take(g, key), "%s does not have %s of the order everywhere" % (g, key))
            teleport(g, YARD[0] + 5 * G.index(g), YARD[1] + 3, YARD[2])
        together(fetch)
        for g in G:
            for key in share[g]:
                if g != giver:
                    ask(g, "cargo drop " + key)
                    expect(on_ground(key), "%s of the order, put down by %s, does not lie there everywhere" % (key, g))
                    expect(take(giver, key), "%s did not get %s of the order" % (giver, key))
        if not expect(open_terminal(giver), "%s cannot open the terminal" % giver):
            continue
        ask(giver, "shot terminal_%d_%s" % (i, giver))
        for wait in (3, 2, 3):                       # Deliver and Report, the order, yes
            pad(giver, buttons="a", ms=120)
            time.sleep(wait)

        def out():
            if not at_terminal(giver):
                return True
            pad(giver, buttons="a", ms=120)          # through the results
            return False
        expect(until(out, 90, 1.0), "%s does not get out of the terminal" % giver)
        expect(everywhere(lambda g: order(g, m).get("successes") == done + 1 and order(g, m).get("run") == 40), "order %s, handed in by %s, is not done everywhere: %s" % (m, giver, {g: order(g, m) for g in G}))
        expect(everywhere(lambda g: all(piece(g, key)["where"] in ("gone", "none") and piece(g, key)["here"] in ("gone", "absent", "none") for key in ids), 30), "pieces of the finished order are left")
        say("order", m, "handed in by", giver)
        teleport(giver, YARD[0], YARD[1], YARD[2])
    ghosts.stand(False)


built = {}


def show(g, i):
    r = ask(g, "structures show %d" % i)
    return (r["level"], r["materials"], r["removing"]) if r["ok"] else None


def step_buildings():
    """Each builds, pays for the next player's building, and takes down the one of the player before."""
    # They look away from the yard: who is put onto the ground where a watchtower stands comes out on its roof, 20 m up, and falls to death.
    def stand(g):
        put(g, YARD[0] + 14 * G.index(g), YARD[1] + 14, YARD[2] + 2, math.pi / 2)
    together(lambda g: teleport(g, YARD[0] + 14 * G.index(g), YARD[1] + 14, YARD[2]))
    together(stand)
    time.sleep(1.5)
    keep, away = {}, {}
    for g in G:
        k = G.index(g)
        away[g] = ask(g, "structures build %s 9" % BUILDINGS[k % 3]).get("id")
    expect(everywhere(lambda g: all(show(g, i) for i in away.values()), 25), "buildings %s are not everywhere" % away)
    together(lambda g: wander(g, 4))
    together(stand)
    time.sleep(1.5)
    for g in G:
        keep[g] = ask(g, "structures build %s 9" % BUILDINGS[(G.index(g) + 1) % 3]).get("id")
    expect(everywhere(lambda g: all(show(g, i) for i in keep.values()), 25), "buildings %s are not everywhere" % keep)
    target = keep[G[0]]
    first = show(G[0], target)
    if first:
        together(lambda g: ask(g, "structures pay %d 0 %d 0 0 0 0" % (target, 10 + number(g))))
        want = first[1][1] + sum(10 + number(g) for g in G)
        expect(everywhere(lambda g: show(g, target) and (show(g, target)[1][1] == want or show(g, target)[0] > first[0])), "all paid at once, %d wanted: %s" % (want, {g: show(g, target) for g in G}))
    together(lambda g: ask(g, "structures remove %d" % away[G[G.index(g) - 1]]))
    expect(everywhere(lambda g: all(show(g, i) is None or show(g, i)[2] for i in away.values()), 25), "buildings taken down are left: %s" % {g: [show(g, i) for i in away.values()] for g in G})
    built.update(keep)


def step_vehicles():
    """Each calls a bike and rides it, all at the same time; the others must see it where the rider has it."""
    ghosts.stand(True)                              # not between a player and his bike
    together(lambda g: teleport(g, YARD[0] + 16 * G.index(g), YARD[1] - 6 + 30 * (G.index(g) % 2), YARD[2]))
    old = {x["key"] for x in ask(G[0], "vehicles table")["table"]}
    mine = {}
    for g in G:
        expect(ask(g, "vehicles spawn bike 6")["ok"], "%s gets no bike" % g)
        new = until(lambda: [x["key"] for x in ask(G[0], "vehicles table")["table"] if x["key"] not in old], 25)
        if expect(new, "the bike of %s is not in the host's table" % g):
            mine[g] = new[0]
            old.add(new[0])
    expect(everywhere(lambda g: all(any(x["key"] == k and x["here"] for x in ask(g, "vehicles table")["table"]) for k in mine.values()), 25), "a bike is missing somewhere")
    on = together(lambda g: get_on(g, mine[g]), [g for g in G if g in mine])
    for g, ok in on.items():
        expect(ok, "%s cannot get on his bike" % g)
    off = collections.defaultdict(list)
    way = {g: 0.0 for g in G}
    stop = threading.Event()

    def ride(g):
        r = random.Random(g)
        end = time.time() + 45
        n = stuck = 0
        while time.time() < end:
            p = pos(g)
            if stuck:
                pad(g, -.9, 0, 1300, lt=.9)
            else:
                pad(g, r.uniform(-.5, .5), 0, 1500, rt=.7)
            m = math.dist(p, pos(g))
            way[g] += m
            stuck = m < 1 and not stuck
            n += 1

    def place(g, key):
        x = next((x for x in ask(g, "vehicles near 60")["near"] if x.get("key") == key), None)
        return x and (x["x"], x["y"], x["z"])

    def compare():
        while not stop.is_set():
            for g in list(mine):
                a = place(g, mine[g])
                for o in G:
                    b = place(o, mine[g])
                    if a and b and o != g:
                        off[g].append(math.dist(a, b))
            time.sleep(0.5)
    c = threading.Thread(target=compare)
    c.start()
    together(ride, [g for g in mine if on.get(g)])
    for g in G:
        ask(g, "shot ride_%s" % g)
    time.sleep(2)
    stop.set()
    c.join()
    for g in mine:
        if off[g]:
            s = sorted(off[g])
            say(g, "rode %d m; seen by the others %.1f m off in the middle, %.1f at most" % (way[g], s[len(s) // 2], s[-1]))
            expect(s[len(s) // 2] < 4, "the bike of %s is seen %.1f m off" % (g, s[len(s) // 2]))
    together(lambda g: expect(get_off(g), "%s cannot get off" % g), [g for g in mine if on.get(g)])
    time.sleep(3)
    for g in mine:
        a = place(g, mine[g])
        d = {o: round(math.dist(a, place(o, mine[g])), 1) for o in G if a and place(o, mine[g])}
        expect(len(d) == len(G) and max(d.values()) < 1, "the parked bike of %s stands elsewhere: %s" % (g, d))
    for g in mine:                                  # the next one is put down at the same place, and would stand on it
        expect(ask("host", "vehicles remove " + mine[g])["ok"], "the bike of %s cannot be taken away" % g)
    expect(everywhere(lambda g: all(x["gone"] or not x["here"] for x in ask(g, "vehicles table")["table"] if x["key"] in mine.values()), 25), "a bike taken away is left somewhere")
    ghosts.stand(False)


def enemies_near(g, r=300):
    return {x["id"]: x for x in ask(g, "enemies near %d" % r)["enemies"]}


def step_fight():
    """All in one camp: wounded by one, killed by another; everybody kills somebody he does not own."""
    together(lambda g: teleport(g, CAMP[0] - 8 * (G.index(g) % 3), CAMP[1] + 6 * G.index(g), CAMP[2]))
    time.sleep(8)

    def standing():
        n = {g: enemies_near(g) for g in G}
        return [i for i in n[G[0]] if all(i in n[g] and n[g][i]["defeat"] == -1 for g in G)]
    # The game itself never brings the dead of a camp back while one plays on, so an earlier fight leaves an empty camp: a mission's revival fills it.
    camps = {x["camp"] for x in enemies_near("host").values() if x["defeat"] != -1 and "camp" in x}
    if len(standing()) < 2 * len(G) and camps:
        for c in camps:
            expect(ask("host", "enemies revive %s" % c)["ok"], "the camp %s was not revived" % c)
        say("the camp was empty and is revived")
    ids = until(lambda: len(standing()) >= 2 * len(G) and standing(), 40)
    if not expect(ids, "too few enemies stand at the camp: %d" % len(standing())):
        return
    ids = ids[:4 * len(G)]
    for k, i in enumerate(ids):
        ask(G[k % len(G)], "enemies hit %s 30" % i)
    walk = threading.Thread(target=lambda: together(lambda g: wander(g, 10)))
    walk.start()
    time.sleep(2)
    for k, i in enumerate(ids):
        ask(G[(k + 1) % len(G)], "enemies kill %s" % i)
    ok = everywhere(lambda g: all(enemies_near(g, 500).get(i, {"defeat": 0})["defeat"] == 0 for i in ids), 20)
    expect(ok, "not all of %d enemies are dead everywhere: %s" % (len(ids), {g: [i for i in ids if enemies_near(g, 500).get(i, {"defeat": 0})["defeat"] != 0] for g in G}))
    walk.join()
    for g in G:
        ask(g, "shot fight_%s" % g)
    say(len(ids), "enemies of the camp killed by turns")


def step_deaths():
    """Each falls to his death once and comes back through the Seam, while the others go on. Not in a camp: there the bandits carry him off and rob him."""
    together(lambda g: teleport(g, YARD[0] + 5 * G.index(g), YARD[1], YARD[2]))
    for g in list(G):
        q = pos(g)
        put(g, q[0], q[1], q[2] + 130, exact=True)
        others = [o for o in G if o != g]
        t = threading.Thread(target=lambda: together(lambda o: wander(o, 25), others))
        t.start()
        expect(until(lambda: state(g)["phase"] == "dead", 15, 0.1), "%s survived the fall" % g)
        expect(until(lambda: in_seam(g), 20), "%s died and is not in the Seam: %s" % (g, state(g)))
        expect(repatriate(g), "%s does not come back from the dead: %s" % (g, state(g)))
        t.join()
        expect(everywhere(in_world, 30), "somebody is not in the world after the death of %s" % g)
        say(g, "died and is back")
        together(lambda o: teleport(o, YARD[0] + 5 * G.index(o), YARD[1], YARD[2]))     # he comes back on a slope
        check("the death of " + g, 45)


def step_reload():
    """The host saves, all go on, the host loads: everybody stands in the older world again."""
    n = ask("host", "status")["transfer"]["serial"]
    ask("host", "save")
    expect(until(lambda: ask("host", "status")["transfer"]["serial"] > n and ask("host", "status")["transfer"]["make"] == "idle", 25), "the host does not save")
    late = ask(G[-1], "structures build postbox 7").get("id")
    expect(everywhere(lambda g: show(g, late), 25), "the building made after the save is not everywhere")
    serial = {g: state(g)["serial"] for g in G}
    expect(ask("host", "save load")["ok"], "the host does not load")
    expect(everywhere(lambda g: state(g)["serial"] > serial[g] and in_world(g), 120), "not all are back after the host's load: %s" % {g: state(g) for g in G})
    time.sleep(3)
    expect(everywhere(lambda g: show(g, late) is None, 20), "a building from after the save is still there")
    expect(everywhere(lambda g: all(show(g, i) for i in built.values()), 20), "a building from before the save is gone: %s" % {g: [show(g, i) for i in built.values()] for g in G})


def leave_and_return(g, how):
    """One leaves while the others go on; what they do meanwhile has to be there when he is back."""
    me = number(g)
    together(lambda o: teleport(o, YARD[0] - 4 * G.index(o), YARD[1] + 25, YARD[2], math.pi / 2))
    G.remove(g)
    expect(run_step({how: g}), "%s: %s failed" % (g, how))
    gone = everywhere(lambda o: all(p["id"] != me or p["state"] != "here" for p in ask(o, "status")["players"]), 40)
    expect(gone, "%s left (%s) and is still listed" % (g, how))
    walk = threading.Thread(target=lambda: together(lambda o: wander(o, 35)))
    walk.start()
    house = ask(G[0], "structures build generator 9").get("id")
    ask(G[-1], "vehicles spawn truck 9")
    accepted = any_order(lambda m: ask(G[-1], "campaign start " + m))
    time.sleep(8)
    t = time.time()
    expect(run_step({"start": g}), "%s does not start again" % g)
    expect(until(lambda: in_world(g), 150), "%s does not come back" % g)
    ask(g, "cargo tell 1")
    G.append(g)
    G.sort(key=lambda x: (x != "host", x))
    walk.join()
    say(g, "left (%s) and was back after %.0f s as player %d (before: %d)" % (how, time.time() - t, number(g), me))
    expect(everywhere(lambda o: show(o, house), 25), "%s does not have what was built while he was away" % g)
    if accepted:
        # Some orders fail by themselves soon after: what counts is that he has it as the others do.
        expect(until(lambda: len({order(o, accepted).get("run") for o in G}) == 1, 12), "%s does not have the order %s, accepted while he was away, as the others: %s" % (g, accepted, {o: order(o, accepted) for o in G}))
        if order(g, accepted).get("run") == 20:
            ask(g, "campaign cancel " + accepted)
            given_up(accepted, g)


def step_leave():
    leave_and_return(G[-1], "quit")


def step_crash():
    leave_and_return(G[1], "kill")


def step_walk():
    """Everybody on foot, with cargo picked up and put down on the way."""
    def busy(g, n):
        if n % 6 != 3:
            return
        near = [p["id"] for p in ask(g, "cargo near 12")["pieces"] if p["where"] == "ground"]
        if near:
            ask(g, "cargo take " + near[0])
            time.sleep(1)
            ask(g, "cargo drop " + near[0])
    way = together(lambda g: wander(g, 75, busy))
    say("walked", {g: round(m) for g, m in way.items()}, "m")


STEPS = collections.OrderedDict((n[5:], f) for n, f in list(globals().items()) if n.startswith("step_"))
ORDER = ["walk", "cargo", "phantoms", "orders", "buildings", "vehicles", "fight", "deaths", "reload", "leave", "cargo", "crash", "fight", "buildings", "vehicles", "phantoms", "leave", "walk"]


def start(players, slow=None):
    """A run of its own, up to the point where all stand in the world. slow: Mbit/s, ping in ms and loss in percent between the host and the others."""
    global T0
    scenario = "explore%d" % players
    if slow:
        from slowline import SlowLine
        with open(os.path.join(ROOT, "testenv", "scenarios", scenario + ".json"), encoding="utf-8") as f:
            s = json.load(f)
        for g in s["games"][1:]:
            g["set"].setdefault("session", {})["host"] = "127.0.0.1:27021"
        scenario = os.path.join(ROOT, "build", "slowline.json").replace("\\", "/")
        with open(scenario, "w", encoding="utf-8") as f:
            json.dump(s, f, indent=1)
        SlowLine(27021, 27020, *slow, out=open(os.path.join(ROOT, "build", "slowline.txt"), "w", encoding="utf-8")).start()
    sh = os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "Git", "bin", "bash.exe")
    if subprocess.run([sh, os.path.join(ROOT, "tools", "live2.sh"), scenario]).returncode:
        sys.exit("the run did not start")
    T0 = time.time()


def error_lines(g):
    """All ERROR lines in the logs of a game, also of its earlier starts."""
    out = []
    for f in sorted(os.listdir(os.path.join(run_dir(), g))):
        if re.fullmatch(r"st2(\.start\d+)?\.log", f):
            with open(os.path.join(run_dir(), g, f), encoding="utf-8", errors="replace") as h:
                out += [f + ": " + x.strip() for x in h if " ERROR " in x]
    return out


def play_through(steps, minutes=0):
    """The whole test in games that run already, G; `ghosts` are there. Its numbers go to longtest.json in the run's folder. Also played by tests/live/long.py."""
    began = time.time()
    games = list(G)
    old = {g: collections.Counter(error_lines(g)) for g in games}      # of tests before this one in the same games
    watch = Watch()
    watch.start()
    say(run_dir(), {g: number(g) for g in G})
    together(lambda g: ask(g, "cargo tell 1"))       # the logs say who moved which piece
    try:
        check("the start", 60)
        picture("start")
        for n in steps:
            say("---", n)
            try:
                STEPS[n]()
            except Gone as e:
                fail("%s stopped: %s does not answer" % (n, e))
            except Exception as e:
                fail("%s stopped: %r" % (n, e))
            check(n, 45)
            watch.mark(n)
        while time.time() - began < minutes * 60:
            step_walk()
        picture("end")
        check("the end")
        together(lambda g: ask(g, "cargo tell 0"))
    except Gone as e:
        fail("%s does not answer any more" % e)
    watch.stop = True
    watch.join()
    out = watch.report()
    logs = {}
    for g in games:
        new = list((collections.Counter(error_lines(g)) - old[g]).elements())
        logs[g] = len(new)
        for x in new[:6]:
            say(g, x[:220])
        expect(not new, "%d errors in the logs of %s" % (len(new), g))
    out.update(minutes=round((time.time() - began) / 60, 1), fails=fails, errors_in_logs=logs, steps=list(steps))
    with open(os.path.join(run_dir(), "longtest.json"), "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1)
    say("%.1f minutes, %d failed" % (out["minutes"], len(fails)))


def main():
    global ghosts
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("players", type=int)
    a.add_argument("--attach", action="store_true")
    a.add_argument("--only")
    a.add_argument("--minutes", type=float, default=0)
    a.add_argument("--phantoms", type=int, default=0)
    a.add_argument("--slow", type=lambda v: [float(x) for x in v.split(",")], help="Mbit/s,ping in ms,loss in percent: a slow line (tools/slowline.py; its numbers: build/slowline.txt)")
    o = a.parse_args()
    if not o.attach:
        start(o.players, o.slow)
    G.extend(["host"] + ["g%d" % i for i in range(1, o.players)])
    expect(everywhere(in_world, 120), "not everybody is in the world")
    ghosts = Phantoms(o.phantoms)
    play_through(o.only.split(",") if o.only else ORDER, o.minutes)
    ghosts.end()
    for t, w in fails:
        print("  %5d %s" % (t, w[:600]))
    if not o.attach:
        subprocess.run([os.path.join(ROOT, "build", "tools", "st2-testenv.exe"), "stop", os.path.basename(run_dir())])
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
