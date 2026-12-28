"""Scenes that need a look from outside: what one player does is photographed in all games at the same moment.

    python -u tools/scenes.py 3 --attach death ride        in the run that is going on (tools/live2.sh explore3); without a name: all
    python -u tools/scenes.py 3                            starts host + g1 + g2, plays every scene, stops them

Each scene also checks the tables (tools/longtest.py) and prints FAIL where something does not hold; the exit code is 0 only when nothing failed.
The pictures of a scene come as one sheet, shots/sheet_<scene>.png in the run's folder. In turn every guest is the one who is looked at."""
import argparse, math, os, subprocess, sys, time

import longtest as lt
from longtest import G, KINDS, RECOVERIES, YARD, at_terminal, check, everywhere, expect, held_by, number, on_ground, open_terminal, order, piece, say, show, take, together
from play import *

EDGE = (YARD[0] + 4, YARD[1] + 21, YARD[2])     # level ground where weapons are allowed
view = {}                                       # game -> where its camera looks, radians
pictures = []


class Nobody:
    """longtest asks for the players without a game."""
    n = 0

    def wrong(self):
        return []


def others(g):
    return [o for o in G if o != g]


def look(g):
    """The camera looks where "forward" on the stick leads."""
    for _ in range(3):
        p = pos(g)
        pad(g, 0, 1, 500)
        time.sleep(0.4)
        q = pos(g)
        if math.dist(p, q) > 0.3:
            break
    view[g] = math.atan2(q[1] - p[1], q[0] - p[0])


def turn(g, to):
    for _ in range(6):
        look(g)
        d = (to - view[g] + math.pi) % (2 * math.pi) - math.pi
        if abs(d) < 0.15:
            return
        pad(g, ms=int(min(1500, abs(d) * 620)), rx=-0.6 if d > 0 else 0.6)
        time.sleep(0.3)


def around(place, who, r=3.0, side=2.2, turning=True):
    """`who` look at the place from different sides, past their own Sam: it is in the right half of the picture."""
    def one(g):
        if turning:
            turn(g, 2 * math.pi * who.index(g) / max(2, len(who)) + 0.4)
        a = view[g]
        put(g, place[0] - r * math.cos(a) - side * math.sin(a), place[1] - r * math.sin(a) + side * math.cos(a), place[2] + 0.5, a)
    together(one, who)
    time.sleep(1.5)


ACROSS = 0.4 + math.pi / 2                      # who stands like this is seen from the side by both others


def shots(name, games=None):
    games = games or list(G)
    together(lambda g: ask(g, "shot %s_%s" % (name, g)), games)
    time.sleep(0.6)
    pictures.extend(os.path.join(run_dir(), "shots", "%s_%s.png" % (name, g)) for g in games)


def gather(place=YARD, apart=4):
    together(stand_up)
    together(lambda g: teleport(g, place[0] + apart * G.index(g), place[1], place[2]))
    together(look)


def head(g, by):
    """How high the name of g is above his feet, in the game of `by`."""
    z = [x["pos"][2] for x in ask(by, "names state")["labels"] if x["who"] == number(g)]
    return z[0] - pos(g)[2] if z else 0


def stand_up(g):
    """Who crouches gets up with a."""
    return until(lambda: head(g, others(g)[0]) > 1.6 or pad(g, buttons="a", ms=150), 12, 2)


def armed(g):
    """A weapon in the right hand (joint 27)."""
    return any(p.get("joint") == 27 for p in ask(g, "gear list")["pieces"])


def make(g, kind=0):
    before = {p["id"] for p in ask(g, "cargo held %d" % number(g))["pieces"]}
    ask(g, "cargo make %s 1" % KINDS[kind % len(KINDS)])
    new = until(lambda: {p["id"] for p in ask(g, "cargo held %d" % number(g))["pieces"]} - before, 15)
    key = new.pop() if new else ""
    expect(key and held_by(key, g), "%s has no new piece of cargo" % g)
    return key


def die(g):
    p = pos(g)
    for up in (110, 140, 170):
        put(g, p[0], p[1], p[2] + up, exact=True)
        if until(lambda: state(g)["phase"] == "dead", 12, 0.05):
            return True
    return expect(False, "%s survived" % g)


# ---------------------------------------------------------------- the scenes

def scene_death(g):
    """He falls and lies there with his load until he is in the Seam; what he put down before is for the next one to take."""
    o = others(g)[-1]
    gather()
    worn, left = make(g), make(g, 1)
    ask(g, "cargo drop " + left)
    expect(on_ground(left), "the piece of %s does not lie there everywhere" % g)
    put(g, *YARD)
    around(YARD, others(g))
    if not die(g):
        return
    shots("death_%s_1falls" % g)
    time.sleep(0.5)
    around(pos(g), others(g), turning=False)
    low = {w: head(g, w) for w in others(g)}
    expect(all(0 < h < 1.2 for h in low.values()), "the dead %s does not lie there with his name: %s" % (g, low))
    shots("death_%s_2lies" % g)
    expect(until(lambda: in_seam(g), 20), "%s is not in the Seam" % g)
    time.sleep(0.3)
    expect(everywhere(lambda w: head(g, w) == 0, 3, others(g)), "%s is in the Seam and still seen" % g)
    shots("death_%s_3gone" % g, others(g))
    q = piece(o, left)["pos"]
    put(o, q[0] + 1, q[1], q[2] + 0.5)
    time.sleep(1)
    expect(take(o, left), "%s cannot take what the dead %s left" % (o, g))
    expect(repatriate(g), "%s does not come back" % g)
    expect(held_by(worn, g) and held_by(left, o), "the cargo changed hands when %s came back" % g)
    ask(g, "cargo delete " + worn)
    ask(o, "cargo delete " + left)


def scene_load(g):
    """Eight pieces on his back."""
    gather()
    keys = [make(g, n) for n in range(8)]
    put(g, *YARD, ACROSS)
    around(YARD, others(g), 3.5, 1.8)
    shots("load_" + g)
    for k in keys:
        ask(g, "cargo delete " + k)
    expect(everywhere(lambda w: all(piece(w, k)["where"] in ("gone", "none") for k in keys)), "pieces taken away are left")


def scene_hands(g):
    """He crouches, walks like that, gets up, takes out his weapon, aims, shoots into the sky and reloads."""
    gather(EDGE)
    around(EDGE, others(g), 2.6, 1.6)
    put(g, *EDGE, ACROSS)
    time.sleep(1.2)
    pad(g, buttons="rb", ms=1200)
    time.sleep(0.6)
    pad(g, 0, 1, 600)
    time.sleep(0.8)
    low = {w: head(g, w) for w in others(g)}
    expect(all(0 < h < 1.6 for h in low.values()), "%s crouches and is not seen low: %s" % (g, low))
    shots("hands_%s_1crouches" % g)
    expect(stand_up(g), "%s does not get up" % g)
    put(g, *EDGE, ACROSS)
    expect(until(lambda: armed(g) or pad(g, buttons="right", ms=120), 12, 3), "%s has no weapon in his hand" % g)
    pad(g, ry=1, ms=700)
    time.sleep(1)
    shots("hands_%s_2weapon" % g)
    pad(g, lt=1, ms=2500, wait=False)
    time.sleep(1.2)
    shots("hands_%s_3aims" % g)
    pad(g, lt=1, rt=1, ms=250)
    pad(g, ms=100)
    time.sleep(1)
    pad(g, buttons="b", ms=150, wait=False)
    time.sleep(0.5)
    shots("hands_%s_4reloads" % g)
    time.sleep(2)
    pad(g, ry=-1, ms=500)


def scene_postbox(g):
    """He builds one, the next puts a piece in, he takes it out."""
    o = others(g)[-1]
    gather((YARD[0] + 6, YARD[1] + 22, YARD[2]))
    old = {x["id"] for x in ask(o, "cargo carriers 60")["carriers"]}
    i = ask(g, "structures build postbox 9").get("id")
    if not expect(everywhere(lambda w: show(w, i) and ask(w, "structures show %d" % i)["usable"], 40), "the postbox of %s is not everywhere" % g):
        return
    box = until(lambda: [x["id"] for x in ask(o, "cargo carriers 60")["carriers"] if x["type"] == 7 and x["id"] not in old], 15)
    key = make(o)
    if expect(box and ask(o, "cargo load %s %s 28" % (key, box[0]))["ok"], "%s cannot put a piece in" % o):
        expect(everywhere(lambda w: piece(w, key)["where"] == "carrier" == piece(w, key)["here"]), "the piece is not in the postbox everywhere")
        expect(take(g, key), "%s cannot take it out" % g)
    s = ask(g, "structures show %d" % i)
    around((s["x"], s["y"], s["z"]), list(G), 6, 2)
    shots("postbox_" + g)
    ask(g, "cargo delete " + key)
    ask(o, "structures remove %d" % i)
    expect(everywhere(lambda w: show(w, i) is None or show(w, i)[2], 25), "the postbox is left")


def scene_ride(g):
    """A bike and a truck: he gets on, drives, gets off; seen where he has it."""
    for kind in ("bike", "truck"):
        gather((YARD[0] + 4, YARD[1] + 10, YARD[2]), 5)
        put(g, YARD[0] + 4, YARD[1] + 10, YARD[2] + 0.5, math.pi / 2)
        time.sleep(1.5)
        old = {x["key"] for x in ask("host", "vehicles table")["table"]}
        ask(g, "vehicles spawn %s 9" % kind)
        new = until(lambda: [x["key"] for x in ask("host", "vehicles table")["table"] if x["key"] not in old], 25)
        if not expect(new and everywhere(lambda w: vehicle(w, new[0], 60), 25), "the %s of %s is not everywhere" % (kind, g)):
            continue
        key = new[0]
        if expect(get_on(g, key), "%s cannot get on the %s" % (g, kind)):
            v = vehicle(g, key, 60)
            around((v["x"], v["y"], v["z"]), others(g), 7, 3)
            shots("ride_%s_%s_1sits" % (kind, g))
            off, way, last = [], 0, (v["x"], v["y"])
            for n in range(9):
                pad(g, 0.5, 0, 700, rt=0.6, wait=False)
                time.sleep(0.5)
                at = together(lambda w: vehicle(w, key, 300))
                at = {w: (x["x"], x["y"]) for w, x in at.items() if x}
                off += [math.dist(at[g], at[w]) for w in others(g) if g in at and w in at]
                way += math.dist(at.get(g, last), last)
                last = at.get(g, last)
                if n == 3:
                    shots("ride_%s_%s_2drives" % (kind, g))
            say(g, "drove the %s %.0f m; seen by the others %.1f m off at most" % (kind, way, max(off or [99])))
            expect(way > 5 and sorted(off)[len(off) // 2] < 2, "the %s of %s is seen elsewhere, or did not move" % (kind, g))
            time.sleep(2)
            expect(get_off(g), "%s cannot get off" % g)
        time.sleep(3)                           # his game lets go of it first
        ask("host", "vehicles remove " + key)
        expect(everywhere(lambda w: not vehicle(w, key, 300)), "the %s of %s is left" % (kind, g))


def scene_desk(g):
    """He accepts an order and carries one half, the next carries the other half and hands all of it in, while he stands at the same terminal."""
    o = others(g)[-1]
    m = next((m for m in RECOVERIES if order(g, m).get("run") not in (20, 40)), None)
    if not m:
        return say("no order is left for", g)
    done = order(g, m).get("successes", 0)
    ask(g, "campaign start " + m)
    ids = until(lambda: [p["id"] for p in ask(g, "cargo order " + m)["pieces"] if p["where"] == "ground"], 20)
    if not expect(ids and everywhere(lambda w: order(w, m).get("run") == 20), "order %s, accepted by %s, does not run everywhere" % (m, g)):
        return

    def fetch(w):
        for key in ids[(g, o).index(w)::2]:
            q = piece(w, key)["pos"]
            if math.dist(q, pos(w)) < 1200:
                teleport(w, q[0] + 1, q[1] + 1, q[2])
            expect(take(w, key), "%s cannot take %s of the order" % (w, key))
        teleport(w, YARD[0] + 5 * G.index(w), YARD[1] + 3, YARD[2])
    together(fetch, [g, o])
    for key in ids[::2]:
        ask(g, "cargo drop " + key)
        expect(on_ground(key) and take(o, key), "%s of the order did not go from %s to %s" % (key, g, o))
    expect(open_terminal(g), "%s cannot open the terminal" % g)
    if not expect(open_terminal(o), "%s cannot open the terminal, with %s at it" % (o, g)):
        return
    expect(at_terminal(g), "%s was thrown out of the terminal" % g)
    shots("desk_%s_1both" % g)
    for wait in (3, 2, 3):                      # Deliver and Report, the order, yes
        pad(o, buttons="a", ms=120)
        time.sleep(wait)
    expect(until(lambda: not at_terminal(o) or pad(o, buttons="a", ms=120), 90, 1), "%s does not get out of the terminal" % o)
    expect(everywhere(lambda w: order(w, m).get("successes") == done + 1 and order(w, m).get("run") == 40), "order %s, handed in by %s, is not done everywhere" % (m, o))
    shots("desk_%s_2done" % g)
    expect(until(lambda: not at_terminal(g) or pad(g, buttons="b", ms=120), 40, 1), "%s does not get out of the terminal" % g)
    expect(everywhere(lambda w: all(piece(w, k)["where"] in ("gone", "none") for k in ids), 30), "pieces of the finished order are left")


def scene_story(g):
    """The others see a scene of the story while he is on the other map. His own game is stepped into the dark of a scene that cannot load there: he must come out of it by himself."""
    story = lambda w: ask(w, "campaign state")["scene"]
    gather()
    home = ask(g, "structures travel 101")
    expect(home["ok"] and until(lambda: state(g)["area"] == 100 and state(g)["phase"] == "world", 40), "%s does not get to the other map" % g)
    time.sleep(3)
    before = story("host")["serial"]
    ask(others(g)[0], "campaign scene 00745a3081214157bbc65ee802819b35 fb4e77bb9ccf4d70a8eba1601f3b9433")
    expect(until(lambda: story(g)["serial"] > before, 5) and story(g)["me"] == "cannot" and state(g)["phase"] == "world", "%s on the other map is drawn into the scene" % g)
    shots("story_%s_1on" % g)
    ask(g, "campaign scene a8616d49a4884a3780646f890a79c768 a2deb503ff40410ead7c20383509b28b")
    expect(until(lambda: state(g)["phase"] == "cutscene", 5, 0.1), "%s is not in the dark" % g)
    expect(until(lambda: state(g)["phase"] == "world", 16), "%s stays in the dark" % g)
    p = pos(g)
    pad(g, 0, -1, 1200)
    expect(math.dist(p, pos(g)) > 0.5, "%s cannot walk after the dark" % g)
    shots("story_%s_2after" % g)
    expect(until(lambda: all(state(w)["phase"] == "world" or not ask(w, "campaign skip") for w in others(g)), 40, 1), "the scene does not end for the others")
    ask(g, "structures travel %d" % home["from"])
    expect(until(lambda: state(g)["area"] != 100 and state(g)["phase"] == "world", 40), "%s does not get back" % g)


SCENES = {n[6:]: f for n, f in list(globals().items()) if n.startswith("scene_")}


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("players", type=int)
    a.add_argument("scenes", nargs="*", metavar="scene", help=", ".join(SCENES))
    a.add_argument("--attach", action="store_true")
    o = a.parse_args()
    if not o.attach:
        lt.start(o.players)
    G.extend(["host"] + ["g%d" % i for i in range(1, o.players)])
    lt.ghosts = Nobody()
    expect(everywhere(in_world, 120), "not everybody is in the world")
    ask("host", "weather time 11")
    for n in o.scenes or SCENES:
        for g in G[:0:-1]:
            say("---", n, g)
            try:
                SCENES[n](g)
            except Exception as e:
                lt.fail("%s stopped: %r" % (n, e))
            check("%s of %s" % (n, g), 45)
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "sheet.py"), os.path.join(run_dir(), "shots", "sheet_%s.png" % n)] + pictures)
        pictures.clear()
    say("%d failed" % len(lt.fails))
    if not o.attach:
        subprocess.run([os.path.join(ROOT, "build", "tools", "st2-testenv.exe"), "stop", os.path.basename(run_dir())])
    sys.exit(1 if lt.fails else 0)


if __name__ == "__main__":
    main()
