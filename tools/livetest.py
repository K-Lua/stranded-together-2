# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""One live test in games that run already, and the session of games that tools/testq.py plays its queue in. Started by tools/testq.py only:

    python tools/livetest.py test|make <file> <folder for out.json> <run folder> host,g1 <phantoms> <where the file came from>

A test file has a docstring, test(t) and, if the defaults are not right, NEEDS = dict(games=2, phantoms=0, spot="start", touches=True, minutes=3).
A spot (tests/live/spots/<name>.py) has make(t) and perhaps FROM = "<other spot>". What t offers: class T below."""
import ast, collections, contextlib, hashlib, importlib.util, json, os, re, subprocess, sys, time, traceback

import psutil

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import play

FAKE = os.environ.get("ST2_TESTQ_FAKE")         # tests/testq_tests.py: a folder that stands for the repository, and games that are none
HOME = FAKE or play.ROOT
LIVE = os.path.join(HOME, "tests", "live")
SPOTS = os.path.join(HOME, "testenv-saves", "spots")
TESTENV = [os.path.join(play.ROOT, "build", "tools", "st2-testenv.exe")]
NO_WINDOW = subprocess.CREATE_NO_WINDOW | subprocess.CREATE_NEW_PROCESS_GROUP
DEFAULTS = dict(games=2, phantoms=0, spot="start", touches=True, minutes=3, errors_ok=False)
WAIT = dict(up=180, load=120, save=25, hang=45, end=100, phantoms=40)       # seconds
if FAKE:
    sys.path.insert(0, os.path.join(play.ROOT, "tests"))
    import testq_tests
    testq_tests.install(play, TESTENV, WAIT)


# ---------------------------------------------------------------- files

def again(f, seconds=3):
    """Windows refuses to replace or delete a file while somebody reads it: a moment later it works."""
    end = time.time() + seconds
    while True:
        try:
            return f()
        except PermissionError:
            if time.time() > end:
                raise
            time.sleep(0.02)


def write_json(file, data):
    part = "%s.%d.tmp" % (file, os.getpid())
    with open(part, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=1)
    again(lambda: os.replace(part, file))


def read_json(file, default=None):
    def read():
        with open(file, encoding="utf-8") as f:
            return json.load(f)
    try:
        return again(read)
    except (OSError, ValueError):
        return default


def look(file, function):
    """What a test or a spot says about itself, without running it. ValueError: what is wrong with it."""
    try:
        with open(file, encoding="utf-8-sig") as f:
            tree = ast.parse(f.read())
    except (OSError, SyntaxError) as e:
        raise ValueError("%s: %s" % (file, e))
    if not any(isinstance(n, ast.FunctionDef) and n.name == function for n in tree.body):
        raise ValueError("%s has no %s(t)" % (file, function))
    out = {"FROM": "start", "NEEDS": {}}
    for n in tree.body:
        if isinstance(n, ast.Assign) and getattr(n.targets[0], "id", "") in out:
            try:
                v = n.value
                out[n.targets[0].id] = {k.arg: ast.literal_eval(k.value) for k in v.keywords} if isinstance(v, ast.Call) else ast.literal_eval(v)
            except ValueError:
                raise ValueError("%s: %s must be plain values, it is read without running the file" % (file, n.targets[0].id))
    needs = dict(DEFAULTS, **out["NEEDS"])
    if set(needs) != set(DEFAULTS):
        raise ValueError("%s: NEEDS knows only %s" % (file, ", ".join(DEFAULTS)))
    return needs, out["FROM"]


def chain(spot, below=()):
    """[(name, file)] of what has to be played from the start to get to a spot."""
    if spot == "start":
        return []
    if spot in below:
        raise ValueError("the spot %s is FROM itself" % spot)
    file = os.path.join(LIVE, "spots", spot + ".py")
    return chain(look(file, "make")[1], below + (spot,)) + [(spot, file)]


def spot_file(spot, version):
    """Where a spot is kept. Another recipe, also of one it is FROM, another common.py or another game version: another file."""
    h = hashlib.sha256(version.encode())
    common = os.path.join(LIVE, "common.py")
    for name, file in chain(spot) + [("", common)] * os.path.exists(common):
        with open(file, encoding="utf-8-sig") as f:
            h.update(f.read().encode())
    return os.path.join(SPOTS, "%s-%s.st2" % (spot, h.hexdigest()[:12]))


def kill_tree(pid):
    with contextlib.suppress(psutil.Error):
        p = psutil.Process(pid)
        for x in p.children(recursive=True) + [p]:
            with contextlib.suppress(psutil.Error):
                x.kill()


# ---------------------------------------------------------------- the games

class Refused(Exception):
    """The test environment does not start games now: memory, Steam, somebody's own game."""


class Crashed(Exception):
    """The run is over though nobody ended it. args[0]: dict(why, run, dumps, tail)."""


class Restart(Exception):
    """This place can only be reached by new games."""


def run_of(pid):
    """The folder of the run that this st2-testenv does, or None."""
    for d in sorted((d for d in os.listdir(play.RUNS) if d[:2] == "20"), reverse=True)[:5] if os.path.isdir(play.RUNS) else []:
        if (read_json(os.path.join(play.RUNS, d, "run.json")) or {}).get("pid") == pid:
            return os.path.join(play.RUNS, d)


def stop_run(run):
    """Ends this run and no other. What st2-testenv says about it."""
    if os.path.exists(os.path.join(run, "result.json")):
        return "it was over"
    r = subprocess.run(TESTENV + ["stop", os.path.basename(run)], capture_output=True, text=True, creationflags=NO_WINDOW)
    return r.stdout.strip()


class Session:
    """Games that stay up for many tests. note(**): what the service has to know if it is killed."""

    def __init__(self, n, sha, bins, note, output):
        self.n, self.sha, self.bins = n, sha, bins
        self.games = ["host"] + ["g%d" % i for i in range(1, n)]
        self.note = note
        self.ran = []                           # the names of the tests that ran in these games
        self.at, self.touched, self.broken = "start", False, None
        self.start = None                       # the world as it came up; None: this build cannot go back to it
        self.dir = None
        self.since = time.time()
        with open(output, "w") as o:
            self.p = subprocess.Popen(TESTENV + ["run", "queue%d" % n, "--bin", os.path.join(bins, "Release")], cwd=HOME, stdin=subprocess.DEVNULL,
                                      stdout=o, stderr=subprocess.STDOUT, creationflags=NO_WINDOW)
        note(sup=self.p.pid, run=None)
        while not self.dir:
            time.sleep(0.05)
            ended = self.p.poll() is not None
            self.dir = run_of(self.p.pid)
            if ended and not self.dir:
                raise Refused(self.said(output))
        note(run=self.dir)
        play.run_dir = lambda: self.dir         # not the newest folder: this one
        try:
            if not self.until(self.together, WAIT["up"]):
                raise play.Gone("not everybody was in the world after %d s" % WAIT["up"])
            self.version = play.ask("host", "status").get("game", "")
            limit = (read_json(os.path.join(self.dir, "run.json")) or {}).get("timeout", 3600)
            self.best_before = self.since + limit - 300     # the scenario ends by itself
            self.seen = {g: collections.Counter() for g in self.games}
            start = os.path.join(self.dir, "start.st2")
            if self.keep(start):
                self.start = start
        except Crashed:
            if self.p.wait(WAIT["end"]) == 2:
                raise Refused(self.said(output))
            raise
        except (play.Gone, SystemExit) as e:
            self.stop()
            raise Crashed(dict(why="the games did not come up: %s" % e, run=self.dir, dumps=[], tail=[]))
        except BaseException:
            self.stop()
            raise

    def said(self, output):
        """Why st2-testenv did not begin."""
        with open(output, encoding="utf-8", errors="replace") as f:
            lines = [x.strip() for x in f if x.strip()]
        return next((x for x in lines if "refused:" in x), lines[-1] if lines else "st2-testenv ended with %s and said nothing" % self.p.returncode)

    def over(self):
        """The run has ended or is ending."""
        if self.p.poll() is not None:
            return True
        try:
            with open(os.path.join(self.dir, "supervisor.log"), encoding="utf-8", errors="replace") as f:
                return bool(re.search(r"^[\d:.]+ (fail|stopped|refused|pass): ", f.read(), re.M))
        except OSError:
            return False

    def until(self, f, seconds):
        """Like play.until, but it ends with Crashed as soon as the run is over."""
        end = time.time() + seconds
        while True:
            if self.over():
                raise Crashed(self.crash())
            try:
                v = f()
                if v:
                    return v
            except (play.Gone, KeyError, TypeError, SystemExit):
                pass
            if time.time() > end:
                return None
            time.sleep(0.25)

    def crash(self):
        """What is known about the end of the run, once it has written that down."""
        end = time.time() + WAIT["end"]
        while not (r := read_json(os.path.join(self.dir, "result.json"))) and time.time() < end and self.p.poll() is None:
            time.sleep(0.2)
        r = r or read_json(os.path.join(self.dir, "result.json")) or {"reason": "the run ended without a result", "games": {}}
        bad = {g: x for g, x in r["games"].items() if x.get("state") in ("crashed", "hung")}
        return dict(why=r["reason"], run=self.dir, dumps=[os.path.join(self.dir, d) for x in bad.values() for d in x.get("crash_dumps", [])],
                    tail=["%s: %s" % (g, x) for g, v in bad.items() for x in v.get("last_log", [])[-15:]])

    def together(self):
        """All in the world, and every guest has the whole table."""
        if not all(play.in_world(g) for g in self.games):
            return False
        here = [p for p in play.ask("host", "status")["players"] if p.get("state") == "here"]
        return len(here) >= self.n - 1 and all(p.get("synced") for p in here)

    def tell(self, line, seconds=15):
        """The host does it, perhaps not at once: while it saves or loads it refuses. "": done."""
        last = {}
        self.until(lambda: last.update(play.ask("host", line)) or last["ok"], seconds)
        return "" if last.get("ok") else last.get("error", "no answer")

    def keep(self, file):
        """The world as it is now into a file. False: this build of the mod cannot do that (an older one answers ok and writes nothing)."""
        n = play.ask("host", "status")["transfer"]["serial"]
        self.tell("save")
        t = lambda: play.ask("host", "status")["transfer"]
        if not self.until(lambda: t()["serial"] > n and t()["make"] == "idle", WAIT["save"]):
            return False
        os.makedirs(os.path.dirname(file), exist_ok=True)
        part = file[:-4] + ".new.st2"
        if self.tell("save keep " + part.replace("\\", "/")) or not os.path.exists(part):
            return False
        again(lambda: os.replace(part, file))
        return True

    def load(self, file):
        before = {g: play.state(g)["serial"] for g in self.games}
        why = self.tell("save from " + file.replace("\\", "/"))
        if why or not self.until(lambda: all(play.state(g)["serial"] > before[g] for g in self.games) and self.together(), WAIT["load"]):
            raise Restart("the world of %s was not loaded: %s" % (os.path.basename(file), why or "not everybody was back in time"))

    def goto(self, spot, folder):
        """The world stands at the spot afterwards. Restart: only new games help. ValueError: the spot cannot be made."""
        if self.at == spot and not self.touched and self.until(self.together, 10):
            return
        kept = self.start if spot == "start" else spot_file(spot, self.version)
        if kept and self.start and os.path.exists(kept):
            try:
                self.load(kept)
            except Restart:
                if spot != "start":
                    os.remove(kept)             # it is made anew next time
                raise
        elif spot == "start":
            raise Restart("this build cannot go back to the start")
        else:
            name, file = chain(spot)[-1]
            needs, below = look(file, "make")
            self.goto(below, folder)
            self.touched = True
            r = self.play("make", file, folder, dict(needs, phantoms=0), file)
            if r["verdict"] != "pass":
                raise ValueError("the spot %s could not be made: %s" % (spot, "; ".join(r["failures"]) or r["verdict"]))
            self.until(self.together, 30)
            if self.start:
                self.keep(kept)
        self.at, self.touched = spot, False

    def errors(self):
        """The ERROR lines in the logs of each game, also of its earlier starts."""
        out = {}
        for g in self.games:
            out[g] = collections.Counter()
            for f in os.listdir(os.path.join(self.dir, g)):
                if re.fullmatch(r"st2(\.start\d+)?\.log", f):
                    with open(os.path.join(self.dir, g, f), encoding="utf-8", errors="replace") as h:
                        out[g].update(x.strip() for x in h if " ERROR " in x)
        return out

    def play(self, what, file, folder, needs, origin, stop=lambda: False):
        """A test or a recipe in a process of its own. {verdict, failures, pictures, seconds, errors}"""
        out = os.path.join(folder, "out.json")
        with contextlib.suppress(OSError):
            os.remove(out)
        before = self.errors()
        t = time.time()
        end = t + needs["minutes"] * 60 + (WAIT["phantoms"] if needs["phantoms"] else 0)
        verdict = None
        with open(os.path.join(folder, "log.txt"), "a", encoding="utf-8") as log:
            p = subprocess.Popen([sys.executable, "-u", os.path.abspath(__file__), what, file, folder, self.dir, ",".join(self.games), str(needs["phantoms"]), origin],
                                 env=dict(os.environ, BUILD=self.bins, PYTHONIOENCODING="utf-8"), stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, creationflags=NO_WINDOW)
            self.note(tester=p.pid)
            while p.poll() is None:
                time.sleep(0.05)
                if stop():
                    verdict = "cancelled"
                elif time.time() > end:
                    verdict = "timeout"
                elif self.over():
                    end = min(end, time.time() + 15)    # it notices by itself, and can say what it was doing
                if verdict:
                    kill_tree(p.pid)
                    p.wait()
            self.note(tester=None)
        r = dict({"verdict": "error", "failures": [], "pictures": []}, **(read_json(out) or {"failures": ["its process ended with %s and left no result" % p.returncode]}))
        if verdict:
            r.update(verdict=verdict, failures=["still running after its %g minutes" % needs["minutes"]] if verdict == "timeout" else [])
        r["seconds"] = round(time.time() - t, 1)
        if self.over():
            raise Crashed(dict(self.crash(), failures=r["failures"]))
        between, self.seen = {g: list((c - self.seen[g]).elements()) for g, c in before.items()}, self.errors()
        r["notes"] = ["%s: %d new ERROR lines before it began (start, reset): %s" % (g, len(x), x[0][:200]) for g, x in between.items() if x]
        r["errors"] = {g: list((c - before[g]).elements()) for g, c in self.seen.items() if c - before[g]}
        if r["errors"] and r["verdict"] == "pass" and not needs["errors_ok"]:
            r["verdict"] = "fail"
            r["failures"] = r["failures"] + ["%d new ERROR lines in the log of %s" % (len(x), g) for g, x in r["errors"].items()]
        return r

    def run(self, file, folder, name, needs, origin, stop=lambda: False):
        """A test, and whether the games are still well after it."""
        for g in self.games:
            with contextlib.suppress(play.Gone, SystemExit):
                play.ask(g, "log testq: %s begins" % name)
        self.touched = True
        r = self.play("test", file, folder, needs, origin, stop)
        for g in self.games:                    # `status` is answered by a game that hangs too, `log` is not
            try:
                if not play.ask(g, "log testq: %s ended, %s" % (name, r["verdict"])).get("ok"):
                    raise play.Gone(g)
            except (play.Gone, SystemExit):
                self.until(lambda: False, WAIT["hang"])     # Crashed, if the run ends over it
                self.broken = "%s does not answer after %s" % (g, name)
        self.ran.append(name)
        self.touched = needs["touches"] or r["verdict"] != "pass"
        return r

    def stop(self):
        said = stop_run(self.dir) if self.dir else "it had not begun"
        try:
            self.p.wait(WAIT["end"])
        except subprocess.TimeoutExpired:
            said += "; its supervisor did not end and was killed: Windows ends the games with it"
            self.p.kill()
            self.p.wait()
        self.note(sup=None, run=None)
        return said


# ---------------------------------------------------------------- one test, in its own process

class Ended(SystemExit):
    """need() was not met. As SystemExit it passes through `except Exception`, and ends a thread of together() in silence."""


class T:
    def __init__(self, lt, name, games, phantoms):
        self.lt, self.play, self.name = lt, play, name
        self.games = games                      # ["host", "g1", ...]
        self.phantoms = phantoms                # longtest.Phantoms, or None
        self.pictures = []
        self.ended = False
        self.ask, self.until, self.say = play.ask, play.until, lt.say

    def expect(self, ok, what):
        """Records a failure and goes on. ok."""
        return self.lt.expect(ok, what)

    def need(self, ok, what):
        """Records a failure and ends the test."""
        if not self.lt.expect(ok, what):
            self.ended = True
            raise Ended(what)
        return ok

    def together(self, f, games=None):
        """f(game) in all games at the same time: {game: result}."""
        out = self.lt.together(f, games)
        if self.ended:
            raise Ended()
        return out

    def settled(self, seconds=30):
        """All tables equal in all games, nothing open, everything confirmed, everybody drawn. What differs is recorded as a failure."""
        n = len(self.lt.fails)
        self.lt.check(self.name, seconds)
        return len(self.lt.fails) == n

    def shot(self, name, games=None):
        """A picture in each game, taken at the same moment; their paths, once they are written."""
        games = games or self.games
        base = re.sub(r"[^A-Za-z0-9_-]", "_", "%s_%s_%s" % (self.name, name, time.strftime("%H%M%S")))
        files = {g: os.path.join(play.run_dir(), "shots", "%s_%s.png" % (base, g)) for g in games}
        self.together(lambda g: play.ask(g, "shot %s_%s" % (base, g)), games)
        for g, f in files.items():
            size = lambda: os.path.exists(f) and os.path.getsize(f)
            self.expect(play.until(lambda: size() and not time.sleep(0.1) and size(), 15, 0.1), "no picture %s of %s" % (name, g))
        self.pictures += files.values()
        return list(files.values())


def main():
    what, file, folder, run, games, phantoms, origin = sys.argv[1:]
    play.run_dir = lambda: run                  # before longtest and the test take it from there
    import longtest as lt
    name = os.path.basename(origin).removesuffix(".py")
    lt.G.extend(games.split(","))
    verdict, t = "error", None
    try:
        if int(phantoms) and len(lt.G) == 1:    # they join with the settings of a guest, and this run has none
            with open(os.path.join(run, "host", "st2.ini"), encoding="utf-8-sig") as f:
                ini = [x.strip() for x in f if not x.startswith(("role=", "host="))]
            port = next(x[5:] for x in ini if x.startswith("port="))
            ini.insert(ini.index("[session]") + 1, "role=guest\r\nhost=127.0.0.1:" + port)
            os.makedirs(os.path.join(run, "g1"), exist_ok=True)
            with open(os.path.join(run, "g1", "st2.ini"), "w", newline="", encoding="utf-8") as f:
                f.write("\r\n".join(ini) + "\r\n")
        lt.ghosts = lt.Phantoms(int(phantoms))
        t = T(lt, name, list(lt.G), lt.ghosts if int(phantoms) else None)
        sys.path[1:1] = [os.path.dirname(origin), LIVE]     # its neighbours: the file itself is a copy
        spec = importlib.util.spec_from_file_location("st2_live_test", file)
        m = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(m)
        lt.T0 = time.time()
        verdict = "fail"
        if t.phantoms:
            t.need(play.until(lambda: not lt.ghosts.wrong(), WAIT["phantoms"]), "not all players without a game are there")
        (m.test if what == "test" else m.make)(t)
        verdict = "fail" if lt.fails else "pass"
    except Ended:
        pass
    except BaseException as e:                  # SystemExit too: play.ask ends a program with it when the run is over
        traceback.print_exc()
        lt.fail("%s: %s" % ("it could not be loaded" if verdict == "error" else "it stopped", e if isinstance(e, SystemExit) else repr(e)))
    finally:
        if lt.ghosts and lt.ghosts.n:
            with contextlib.suppress(Exception):
                lt.ghosts.end()
    write_json(os.path.join(folder, "out.json"), dict(verdict=verdict, failures=[w for _, w in lt.fails], pictures=t.pictures if t else []))


if __name__ == "__main__":
    main()
