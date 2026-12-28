# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A body let go while the game still makes it, around the dark moments of a load, does not stay in the world. Its character is given back only once nothing made from it is left."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import threading, time

from common import *

NEEDS = dict(games=1, spot="yard", minutes=7)
WHO = "heartman"                    # nobody else here is drawn as him


def test(t):
    g = t.games[0]
    path = os.path.join(t.play.run_dir(), g, "st2.log")
    start = os.path.getsize(path)

    def lines(what):
        with open(path, encoding="utf-8", errors="replace") as f:
            f.seek(start)
            return [l for l in f if what in l]

    asked, over = [0], threading.Event()

    def on_and_off():
        while not over.is_set():
            try:
                t.ask(g, "self as " + WHO)
                asked[0] += 1
                time.sleep(0.04)
                t.ask(g, "self as sam")
                time.sleep(0.04)
            except Exception:       # the game does not answer in the middle of a load
                time.sleep(0.2)

    for _ in range(3):
        over.clear()
        worker = threading.Thread(target=on_and_off)
        worker.start()
        try: save_and_load(t)
        finally:
            over.set()
            worker.join()
    t.ask(g, "self as sam")
    came = len(lines("one that nobody wanted any more was taken out"))
    back = t.until(lambda: lines("bodies: %s given back" % WHO), 120, 1)
    t.say("asked for", asked[0], "times, came late and taken out", came)
    t.shot("nobody")
    t.expect(asked[0] >= 30, "asked for only %d times" % asked[0])
    t.expect(back, "%s is not given back: something made from him is still in the world" % WHO)
    t.ask(g, "self as picked")
