# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""A guest: nothing he does writes into his own saves, nobody takes his number away while he plays, a full session gives a lost place away only
after two minutes, and after a crash he comes back into the same place, by an invitation that arrives the way Steam brings it."""
import glob, hashlib, os, shutil, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from common import *

NEEDS = dict(games=2, phantoms=5, spot="yard", minutes=9)
SAVE_BY_SCRIPT, START_SAVE = 0x14074EAD0, 0x1406BB130     # (type, 0, 0, 0, 0, 0); (system, type, slot, 1, 0, title, id, 0, mode, 0)
SAVE_TITLE, NO_TEXT, GAME_MODULE = 0x140B65890, 0x143B34CA0, 0x14623E338
NOBODY = "00000000000000000000"             # a secret that no session has


def files(folder):
    out = {}
    for f in glob.glob(os.path.join(folder, "**", "*"), recursive=True):
        if os.path.isfile(f):
            with open(f, "rb") as h:
                out[os.path.relpath(f, folder)] = hashlib.sha256(h.read()).hexdigest()
    return out


def log(t, g):
    with open(os.path.join(t.play.run_dir(), g, "st2.log"), encoding="utf-8", errors="replace") as f:
        return [x.strip() for x in f]


def seats(t):
    """{number: (name, state)} as the host sees them, without himself."""
    return {p["id"]: (p["name"], p["state"]) for p in t.ask(t.games[0], "status")["players"]}


def code(secret, address):
    """A join code, as FormatCode in native/net/join_code.cpp makes it."""
    d = hashlib.sha256(("DST2|%s|%s" % (secret, address)).encode()).digest()
    letters = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
    return "DST2-%s-%s@%s" % ("-".join(secret[i:i + 5] for i in range(0, 20, 5)), letters[d[0] >> 3] + letters[(d[0] & 7) << 2 | d[1] >> 6], address)


def ghost(t, n):
    return next(p for p in t.phantoms.all() if p["n"] == n)


def saves(t, g, sandbox):
    """Every kind of save the game knows, asked for in the guest's game: by its own script and at the one place where all saves begin."""
    before = files(sandbox)
    own = [f for f in before if f.lower().endswith("save4.dat")]
    t.expect(own, "the guest's own save is not in his folder: %s" % list(before))
    m = t.play._scratch(g)
    base = t.play._ptr(g, 0x140000000 + (t.play._ptr(g, 0x14000003C) & 0xFFFFFFFF) + 0x30)      # where the game really is: its header, as Windows corrected it
    no_text = (base + NO_TEXT - 0x140000000).to_bytes(8, "little").hex()
    system = t.play._ptr(g, GAME_MODULE) + 0x298
    at = len(log(t, g))
    for kind in (4, 2):
        t.need(t.ask(g, "call 0x%x %d 0 0 0 0 0" % (SAVE_BY_SCRIPT, kind))["ok"], "the script function failed")
        time.sleep(4)
    for kind in (1, 2, 4, 8):
        t.ask(g, "write 0x%x %s" % (m + 0x800, no_text + "00" * 24))
        t.ask(g, "call 0x%x 0x%x" % (SAVE_TITLE, m + 0x800))
        t.need(t.ask(g, "call 0x%x 0x%x %d %d 1 0 0x%x 0x%x 0 3 0" % (START_SAVE, system, kind, 4 if kind == 1 else 0, m + 0x800, m + 0x810))["ok"], "the save function failed")
        time.sleep(4)
    said = [x for x in log(t, g)[at:] if "the game saves" in x]
    t.say("the guest's game began %d saves:" % len(said), [x.split("transfer: ")[-1] for x in said])
    t.expect(len(said) >= 5 and all("slot -2" in x for x in said), "not every save went into memory: %s" % said)
    after = files(sandbox)
    changed = [f for f in set(before) | set(after) if before.get(f) != after.get(f)]
    t.say("%d files in his folder, changed: %s; his own save %s" % (len(after), changed, after.get(own[0], "gone")[:12] if own else "-"))
    t.expect(not [f for f in changed if "save" in f.lower()], "a file of saves changed: %s" % changed)


def test(t):
    host, g = t.games[:2]
    run = t.play.run_dir()
    me = number(t, g)
    ini = os.path.join(run, g, "st2.ini")
    with open(ini, encoding="utf-8-sig", newline="") as f:
        text = f.read()
    token = int(next(x[6:] for x in text.splitlines() if x.startswith("token=")))
    invite = t.ask(host, "status")["invite"]
    sandbox = os.path.dirname(glob.glob(os.path.join(run, g, "sandbox", "**", "profile.dat"), recursive=True)[0])
    theirs = glob.glob(os.path.join(run, host, "sandbox", "**", "manualsave4.dat"), recursive=True)
    t.need(theirs, "the host has no save file to give the guest one of his own")

    # Somebody has got a copy of the guest's folder, and his token with it, and comes while he plays.
    t.phantoms.ask("twin 5 %x" % token)
    twin = t.until(lambda: ghost(t, 5) if ghost(t, 5).get("state") == 2 else None, 20)
    away = time.time()
    t.need(twin, "who has the same token does not get in")
    t.say("the guest is number %d, the one with his token got %d; players: %s" % (me, twin["id"], seats(t)))
    t.expect(twin["id"] != me and seats(t)[me][1] == "here" and number(t, g) == me and t.ask(g, "status")["session"]["players"] == 8, "the guest lost his place")

    # Now all eight places are taken, one of them by nobody: he was cut off just now (the phantom that came back as somebody else).
    lost = next((n for n, s in seats(t).items() if s == ("p5", "away")), None)
    t.need(lost is not None, "the lost place is not kept: %s" % seats(t))
    t.phantoms.ask("twin 4 abcd")
    time.sleep(8)
    t.expect(ghost(t, 4).get("state") != 2, "a full session let somebody in at once")

    # The guest's own save, as every player has one, and then all kinds of saves in his game.
    shutil.copy(theirs[0], os.path.join(sandbox, os.path.basename(theirs[0])))
    saves(t, g, sandbox)

    new = t.until(lambda: ghost(t, 4) if ghost(t, 4).get("state") == 2 else None, 150)
    t.need(new, "the lost place was not given away after two minutes")
    t.say("after %.0f s number %d, lost by p5, went to p4" % (time.time() - away, new["id"]))
    t.expect(new["id"] == lost and time.time() - away > 110, "the wrong place, or too early")

    # His game crashes, and comes back without knowing the host: only the invitation leads there.
    try:
        with open(ini, "w", encoding="utf-8", newline="") as f:
            f.write("".join("secret=" + NOBODY + x[len(x.rstrip("\r\n")):] if x.startswith("secret=") else x for x in text.splitlines(True)))
        t.need(t.play.run_step({"kill": g}) and t.play.run_step({"start": g}), "the guest's game was not started again")
        t.need(t.until(lambda: t.ask(g, "status")["state"] == "rejected", 120), "without the secret he is not turned away: %s" % t.ask(g, "status")["state"])
        time.sleep(15)
        t.shot("alone", [g])
        t.need(t.ask(g, "presence steam +st2_join " + invite)["ok"], "no invitation")
        t.need(t.until(lambda: t.ask(g, "status")["state"] == "up", 20), "the invitation does not lead to the host: %s" % t.ask(g, "status")["state"])
        t.say("back as number %d, was %d" % (number(t, g), me))
        t.expect(number(t, g) == me, "he got another place")
        t.need(t.until(lambda: t.play.in_world(g), 150), "he does not get into the world")
    finally:
        with open(ini, "w", encoding="utf-8", newline="") as f:
            f.write(text)
    t.shot("back")
    n = len(log(t, g))
    t.ask(g, "presence steam +st2_join " + invite)
    t.expect(t.until(lambda: any("the session this game asks for already" in x for x in log(t, g)[n:]), 10), "the same invitation again was not recognised")
    n = len(log(t, g))
    t.ask(g, "presence steam +st2_join " + code("ABCDEFGH0123456789JK", "127.0.0.1:27999"))
    t.expect(t.until(lambda: any("it has to be quit first" in x for x in log(t, g)[n:]), 10), "an invitation to somebody else is not answered while he plays")
    time.sleep(1)
    t.shot("quit first", [g])
    t.expect(t.ask(g, "status")["state"] == "up", "an invitation threw him out of his session")
    settled(t, "all this", 60)
