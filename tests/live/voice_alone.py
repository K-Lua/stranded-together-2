# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One game and seven players without one: Sam is heard and told to all, Tomorrow runs her lines in silence and tells nobody, a harmonica and what one does sound
for everybody, and seven friends are heard at once without cutting each other or him."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import time

from common import *
from voice import OWN, became, brief, check_own, counters, lines_of, posts, voice

NEEDS = dict(games=1, phantoms=7, spot="yard", minutes=8)


def told(ph, what="lines"):
    """{player without a game: [id of what the host's game told him]}, the last 60."""
    return {x["n"]: [tuple(y) for y in x[what]] for x in ph.all()}


def check_told(t, ph, what, said, before):
    time.sleep(1)
    want = sorted(x["sentence"] for x, _ in said if x["tell"])
    for n, v in told(ph).items():
        got = v[len(before[n]):] if len(v) < 60 else v
        ids = sorted(i for i, _ in got if set(i) != {"0"} and i in {x["sentence"] for x, _ in said})
        t.expect(ids == want and all(a < 500 for _, a in got), "%s: p%d was told %s of %s" % (what, n, got, want))
    t.say("   told to each: %d of %d lines" % (len(want), len(said)))
    return want


def test(t):
    host, ph = t.games[0], t.phantoms
    t.need(ph, "no players without a game")
    t.need(t.until(lambda: len(ph.all()) == NEEDS["phantoms"] and not ph.wrong(), 40), "the phantoms are not all there: %s" % ph.wrong())
    t.need(voice(t, host, "state")["lines"] > 1000, "the voice is not ready: %s" % voice(t, host, "state"))
    t.need(voice(t, host, "state")["friends"], "friends are not heard: [voice] friends=1 is missing in st2.ini")
    t.say("sounds of moving known: %s" % counters(t, host).get("sounds"))

    said = {}
    for who in ("sam", "tomorrow", "sam"):
        silent = who != "sam"
        became(t, host, who)
        for kinds in (("breath",), ("spoken",)):
            before = told(ph)
            now = lines_of(t, host, kinds, 3, 30)
            check_own(t, "%s, %s" % (who, kinds[0]), host, now, silent)
            want = check_told(t, ph, who, now, before)
            t.expect(bool(want) != silent or not now, "%s: told %s" % (who, want))
            said.setdefault((who, kinds[0]), []).extend(now)
        t.shot(who)

    # Tunes: she does not whistle, and her harmonica sounds.
    for who in ("sam", "tomorrow"):
        became(t, host, who)
        for kind in ("whistle", "harmonica"):
            before = told(ph)
            now = [(x, p) for x, p in lines_of(t, host, (kind,), 1, 12)]
            t.say("%s, %s: %s, told %s" % (who, kind, [(x["sentence"][:8], x["kind"], brief([p]) if p else None) for x, p in now], {n: len(v) - len(before[n]) for n, v in told(ph).items()}))
            for x, p in now:
                if x["kind"] == 2:
                    t.expect(p and p["loudest"] > 0 and x["tell"], "%s: the harmonica is not heard" % who)
    became(t, host, "sam")

    # All at once, with the lines of the players without a game: breaths, words and a harmonica, two of them the very same. p1 and p5 play Tomorrow as
    # they come, p2 does from now on: only the harmonica is heard from them.
    ph.ask("stand 1")
    ph.ask("model 2 tomorrow")
    time.sleep(6)
    ids = {x["n"]: x["id"] for x in ph.all()}
    breath, spoken, tune = (voice(t, host, "ids %s 12" % k)["ids"] for k in ("breath", "spoken", "harmonica"))
    t.say("to say: %d breaths, %d with words, %d tunes" % (len(breath), len(spoken), len(tune)))
    t.need(len(breath) == len(spoken) == 12 and tune, "too few lines to say")

    def all_say(what, lines, own=False):
        """Everybody at once; own: while he breathes himself."""
        voice(t, host, "trace on")
        if own:
            stop, i = time.time() + 45, 0
            while time.time() < stop and not any(p["ms"] < 0 and p["length"] > 700 for p in posts(t, host, OWN)):
                voice(t, host, "say breath %d" % i)
                i += 1
                time.sleep(0.05)
        for n, line in lines.items():
            ph.ask("say %d %s" % (n, line))
        time.sleep(1)
        t.until(lambda: all(p["ms"] >= 0 for i in (*ids.values(), OWN) for p in posts(t, host, i)), 20)
        for n, line in lines.items():
            p = posts(t, host, ids[n])
            t.say("%s, p%d: %s" % (what, n, brief(p)))
            if n in (1, 2, 5) and line not in tune:
                t.expect(not p, "%s: p%d is heard as Tomorrow" % (what, n))
            else:
                t.expect(len(p) == 1 and p[0]["loudest"] > 0 and p[0]["mixed"] > 0 and p[0]["ms"] > p[0]["length"] - 400, "%s: p%d is not heard to the end: %s" % (what, n, brief(p)))
        if own:
            mine = posts(t, host, OWN)
            t.say("%s, his own: %s" % (what, brief(mine)))
            t.expect(mine and all(p["ms"] > p["length"] - 400 for p in mine), "%s: the others cut his own: %s" % (what, brief(mine)))

    all_say("all the same breath", dict.fromkeys(ids, breath[3]))
    all_say("each another breath", {n: breath[n] for n in ids})
    all_say("each other words", {n: spoken[n] for n in ids})
    all_say("a harmonica", {n: tune[0] for n in (1, 3)})
    all_say("while he breathes", {3: breath[5], 4: breath[6], 6: spoken[2]}, own=True)

    # What he does: told to all, whoever he is, and theirs is played here.
    for who in ("sam", "tomorrow"):
        became(t, host, who)
        voice(t, host, "trace on")
        c0 = counters(t, host)["moves_told"]
        t.play.pad(host, 0, 1, 2000)
        t.play.pad(host, buttons="b", ms=150)
        time.sleep(1.5)
        t.play.pad(host, buttons="b", ms=150)
        time.sleep(1.5)
        n = {k: len(v) for k, v in told(ph, "moves").items()}
        t.say("%s moves: told %d, held by each (60 at most) %s" % (who, counters(t, host)["moves_told"] - c0, n))
        t.expect(counters(t, host)["moves_told"] > c0 and all(n.values()), "%s moves without a sound for the others" % who)
    move = next((i for i, _ in reversed(told(ph, "moves")[1])), None)
    if move:
        c0 = counters(t, host)
        for n in ids:
            ph.ask("move %d %s" % (n, move))
        time.sleep(3)
        c1 = counters(t, host)
        d = {k: c1.get(k, 0) - c0.get(k, 0) for k in ("moves_heard", "moves_played", "moves_unknown", "moves_far", "moves_too_late")}
        t.say("their moves here: %s" % d)
        t.expect(d["moves_played"] == len(ids), "not all are heard to move: %s" % d)
    voice(t, host, "trace off")
    t.say("counters: %s" % counters(t, host))
    ph.ask("stand 0")
    t.ask(host, "self as picked")
