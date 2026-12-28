# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Tests of tools/testq.py and tools/livetest.py, without a game and without the real turn:   python tests/testq_tests.py [-v] [name]

Three layers: the rules by themselves; the service in this process with games that are only a class; and client, service and tests as processes of their
own, in a folder that stands for the repository (ST2_TESTQ_FAKE), where this file is also the st2-testenv, the games behind it and the build."""
import contextlib, glob, importlib, json, msvcrt, os, shutil, subprocess, sys, tempfile, threading, time, unittest, unittest.mock
from multiprocessing.connection import Client, Listener

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(ROOT, "tools")
sys.path.insert(0, TOOLS)
FAKE = os.environ.get("ST2_TESTQ_FAKE")
SHORT = dict(quiet=0.3, late=600, idle=2, turn=1500, gone=3, build=900, refused=900, retry=0.3, patience=0.6, poll=0.05)


# ---------------------------------------------------------------- what the processes see instead of the game (livetest.py calls this)

def install(play, testenv, wait):
    play.RUNS = os.path.join(FAKE, "testenv-runs")
    play.turn._lock = os.path.join(FAKE, "build", "turn.lock")
    testenv[:] = [sys.executable, os.path.abspath(__file__), "testenv"]
    wait.update(up=10, load=5, save=3, hang=3, end=10, phantoms=2)

    def ask(g, line, patience=0.5):
        end = time.time() + patience
        while True:
            play.turn.check()
            try:
                with open(os.path.join(play.run_dir(), "run.json")) as f:
                    pid = json.load(f)["pid"]
                with Client(r"\\.\pipe\st2testq-%d-%s" % (pid, g)) as c:
                    c.send(line)
                    return c.recv()
            except (OSError, EOFError):
                if os.path.exists(os.path.join(play.run_dir(), "result.json")):
                    raise SystemExit("the run is over")
                if time.time() > end:
                    raise play.Gone(g)
                time.sleep(0.02)
    play.ask = ask


def count(name, text):
    with open(os.path.join(FAKE, name), "a") as f:
        f.write(text + "\n")


def fake_testenv(args):
    """st2-testenv run queue<n> --bin <folder> | stop <id>"""
    runs = os.path.join(FAKE, "testenv-runs")
    if args[0] == "stop":
        d = os.path.join(runs, args[1])
        open(os.path.join(d, "stop"), "w").close()
        while not os.path.exists(os.path.join(d, "result.json")):
            time.sleep(0.02)
        count("stops.txt", args[1])
        return print("stopped", args[1])
    one = open(os.path.join(FAKE, "running"), "a+")
    try:
        one.seek(0)
        msvcrt.locking(one.fileno(), msvcrt.LK_NBLCK, 1)
    except OSError:
        print("another run is going on (st2-testenv list, st2-testenv stop)")
        return 2
    if os.path.exists(os.path.join(FAKE, "refuse")):
        print("12:00:00.000 refused: not enough free memory")
        return 2
    n = int(args[1][-1])
    me = "2026%s-%06d-%s" % (time.strftime("%m%d"), time.time() * 100 % 1e6, args[1])
    d = os.path.join(runs, me)
    games = ["host", "g1", "g2"][:n]
    for g in games:
        os.makedirs(os.path.join(d, g))
        open(os.path.join(d, g, "st2.log"), "w").close()
        with open(os.path.join(d, g, "st2.ini"), "w") as f:
            f.write("[session]\nrole=host\nsecret=fake\nport=9\nhost=127.0.0.1:9\n[game]\nstart=continue\n")
    os.makedirs(os.path.join(d, "shots"))
    count("starts.txt", "%d %s" % (n, os.path.basename(os.path.dirname(args[3]))))
    old = os.path.exists(os.path.join(FAKE, "old"))         # a build that does not know `save keep` and `save from`
    w = dict(world=[], serial=1, saved=1, end=None, hung=False)
    lock = threading.Lock()

    def answer(g, line):
        a = line.split()
        if a[0] == "status":
            return dict(state="up", self=games.index(g), game="1.0", players=[dict(id=i, state="here", synced=True) for i in range(n) if games[i] != g],
                        game_state=dict(phase="world", **{"in": True}, in_session=True, serial=w["serial"], bits=[]), transfer=dict(serial=w["saved"], make="idle"),
                        features=dict(players=dict(state="ok", counters=dict(drawn=n - 1))))
        if a[0] == "log":
            return {"ok": not w["hung"]}
        if a[0] == "mark":
            w["world"].append(a[1])
        elif a[0] == "world":
            return dict(ok=True, world=w["world"])
        elif a[0] == "error":
            with open(os.path.join(d, g, "st2.log"), "a") as f:
                f.write("12:00:00.%03d 1 ERROR %s\n" % (time.time() * 1000 % 1000, line[6:]))
        elif a[0] == "shot":
            with open(os.path.join(d, "shots", a[1] + ".png"), "w") as f:
                f.write("a picture")
        elif a[0] == "hang":
            w["hung"] = True
            threading.Timer(0.3, lambda: w.update(end="%s hangs: no new status.json for 30 s" % g)).start()
        elif a[0] == "crash":
            w["end"] = "%s crashed (0xC0000005)" % g
            raise EOFError
        elif line == "save" or old and a[0] == "save":
            w["saved"] += 1
        elif a[:2] == ["save", "keep"]:
            with open(a[2], "w") as f:
                json.dump(w["world"], f)
        elif a[:2] == ["save", "from"]:
            with open(a[2]) as f:
                w["world"] = json.load(f)
            w["serial"] += 1
            count("loads.txt", os.path.basename(a[2]))
        elif a[-1] == "hash":
            return dict(ok=True, hash="1", table={"all": "1"} if a[0] == "campaign" else "1", here={"all": "1"}, open=0, wrong=0)
        return {"ok": True}

    def serve(g):
        with Listener(r"\\.\pipe\st2testq-%d-%s" % (os.getpid(), g), backlog=8) as l:
            while True:
                c = l.accept()
                with contextlib.suppress(EOFError, OSError):
                    line = c.recv()
                    with lock:
                        c.send(answer(g, line))
                c.close()
    for g in games:
        threading.Thread(target=serve, args=(g,), daemon=True).start()
    with open(os.path.join(d, "run.json"), "w") as f:
        json.dump(dict(pid=os.getpid(), timeout=3600), f)
    while not w["end"] and not os.path.exists(os.path.join(d, "stop")):
        time.sleep(0.02)
    bad = w["end"] and w["end"].split()[0]
    with open(os.path.join(d, "supervisor.log"), "w") as f:
        f.write("12:00:00.000 %s: %s\n" % ("fail" if bad else "stopped", w["end"] or "asked to stop"))
    time.sleep(0.1)
    with open(os.path.join(d, "result.part"), "w") as f:
        json.dump(dict(reason=w["end"] or "asked to stop", games={bad: dict(state="crashed", crash_dumps=[bad + "/crash/x.dmp"], last_log=["the last line"])} if bad else {}), f)
    os.rename(os.path.join(d, "result.part"), os.path.join(d, "result.json"))
    return 1 if bad else 3


def fake_build():
    """native/a.cpp decides: "error" does not compile, anything else is the mod."""
    home = os.getcwd()
    with open(os.path.join(home, "native", "a.cpp")) as f:
        text = f.read()
    with open(os.path.join(home, "builds.txt"), "a") as f:
        f.write(text + "\n")
    if "error" in text:
        print("native/a.cpp(1): error C2065: " + text)
        return 1
    put(home, "build-testq/Release/winhttp.dll", text)
    put(home, "build-testq/tests/Release/st2_phantoms.exe", text)


def put(home, name, text=""):
    f = os.path.join(home, *name.split("/"))
    os.makedirs(os.path.dirname(f), exist_ok=True)
    with open(f, "w") as o:
        o.write(text)
    return f


def lines(home, name):
    f = os.path.join(home, name)
    if not os.path.exists(f):
        return []
    with open(f) as o:
        return o.read().split("\n")[:-1]


def wait_for(f, seconds=10):
    end = time.time() + seconds
    while not (v := f()):
        if time.time() > end:
            raise AssertionError("it did not happen in time")
        time.sleep(0.03)
    return v


# ---------------------------------------------------------------- the rules

NOW = 1_000_000.0


def J(name="a", ago=0.0, **k):
    return dict(dict(id=name, name=name, label="me", kind="test", build="shared", sha="A", games=2, spot="start", touches=True, urgent=False, max_wait=10, minutes=3,
                     submitted=NOW - ago, state="waiting", restarts=0, file="", needs={}), **k)


class Rules(unittest.TestCase):
    up = dict(sha="A", shared=True, games=2, spot="start")

    def test_when_a_batch_begins(self):
        due = lambda jobs, expected={}, session=None: bool(testq.due(jobs, expected, session, NOW))
        self.assertFalse(due([]))
        self.assertFalse(due([J(ago=44)]))
        self.assertTrue(due([J(ago=45)]))
        self.assertFalse(due([J(ago=300), J("b", ago=10)]), "the last one counts")
        self.assertTrue(due([J(urgent=True)]))
        self.assertFalse(due([J(ago=100)], {"suit": NOW + 60}), "somebody is expected")
        self.assertTrue(due([J(ago=100)], {"suit": NOW - 1}), "he did not come")
        self.assertTrue(due([J(ago=601)], {"suit": NOW + 60}), "waited long enough")
        self.assertTrue(due([J()], {"suit": NOW + 60}, self.up), "the games are up")
        self.assertFalse(due([J(sha="B")], {}, self.up))
        self.assertFalse(due([J(games=3)], {}, self.up))
        self.assertTrue(due([J(games=1)], {}, self.up))
        self.assertTrue(due([J(sha=None)], {}, self.up), "not built yet: the build may be the same")
        self.assertFalse(due([J(sha=None)], {}, dict(self.up, shared=False)))

    def names(self, jobs, session=None):
        return "".join(j["id"] for j in testq.order(jobs, session, NOW))

    def test_order(self):
        self.assertEqual(self.names([J("a", sha="A"), J("b", sha="B"), J("c", sha="A")], dict(self.up, sha="B")), "bac")
        self.assertEqual(self.names([J("a", games=1), J("b", games=3), J("c", games=2)]), "bca", "most games first: the others find room there")
        self.assertEqual(self.names([J("a", games=3), J("b", games=1)], self.up), "ba", "first who fits into the games that are up")
        self.assertEqual(self.names([J("a", spot="x"), J("b", spot="y"), J("c", spot="x"), J("d", spot="y", touches=False)], dict(self.up, spot="y")), "dbac")
        self.assertEqual(self.names([J("h", kind="hands"), J("a", sha="B"), J("b")]), "bah")
        self.assertEqual(self.names([J("a"), J("u", sha="B", urgent=True)], self.up), "ua")

    def test_nobody_starves(self):
        self.assertEqual(self.names([J("a", 5), J("b", 601, sha="B"), J("h", 602, kind="hands", sha="B")], self.up), "bha")
        self.assertEqual(self.names([J("a", 1250), J("b", 1300, sha="B")], self.up), "ba", "long past its time: by age alone")
        self.assertEqual(self.names([J("a", 5000), J("c", crash={"why": ""})]), "ca", "the second try is the very first")

    def test_reading_a_test(self):
        with tempfile.TemporaryDirectory() as d:
            f = put(d, "x.py", 'import nothing\nNEEDS = dict(games=1, spot="yard")\ndef test(t): pass\n')
            self.assertEqual(testq.look(f, "test")[0], dict(livetest.DEFAULTS, games=1, spot="yard"))
            for bad in ("def tset(t): pass", "def test(t) pass", "NEEDS = dict(game=1)\ndef test(t): pass", "NEEDS = dict(games=N)\ndef test(t): pass"):
                put(d, "x.py", bad)
                self.assertRaises(ValueError, testq.look, f, "test")

    def test_every_test_and_spot_of_the_repository_can_be_read(self):
        for f in glob.glob(os.path.join(ROOT, "tests", "live", "*.py")):
            if os.path.basename(f) != "common.py":
                livetest.chain(testq.look(f, "test")[0]["spot"])
        for f in glob.glob(os.path.join(ROOT, "tests", "live", "spots", "*.py")):
            self.assertTrue(livetest.spot_file(os.path.basename(f)[:-3], "1").endswith(".st2"))


# ---------------------------------------------------------------- the turn, against the script the others use

class Turns(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.home, True)
        os.makedirs(os.path.join(self.home, "build"))
        self.t = testq.Turn(os.path.join(self.home, "build"))

    def sh(self, *a):
        return subprocess.run([testq.BASH, "build/turn.sh", *a], cwd=self.home, capture_output=True, text=True).stdout.strip()

    @unittest.skipUnless(os.path.exists(os.path.join(ROOT, "build", "turn.sh")), "there is no build/turn.sh")
    def test_with_turn_sh(self):
        shutil.copy(os.path.join(ROOT, "build", "turn.sh"), os.path.join(self.home, "build"))
        t = self.t
        self.assertTrue(t.take())
        self.assertRegex(self.sh("who"), r"^testq since \d\d:\d\d:\d\d$")
        with unittest.mock.patch.dict(os.environ, TURN_GAME=os.path.basename(sys.executable)):
            self.assertIn("a game is still running", self.sh("take", "other", "1"))
            self.assertTrue(t.game())
        self.sh("leave", "other")
        self.assertIn("busy: testq", self.sh("take", "suit", "1"))
        self.assertEqual(t.others(), ["suit"])
        self.assertIn("not yours", self.sh("give", "suit"))
        t.give()
        self.assertEqual(self.sh("who"), "free")
        self.assertFalse(t.take(), "suit asked first, a moment ago")
        self.assertEqual(self.sh("queue").split(), ["suit", "testq"])
        self.assertIn("your turn", self.sh("take", "suit", "1"))
        self.assertFalse(t.take())
        self.assertFalse(t.hand("testq", "x"))
        t.give()
        self.assertEqual(self.sh("give", "suit"), "given")
        self.assertTrue(t.take())
        self.assertEqual(self.sh("queue"), "")
        self.assertTrue(t.hand("testq", "suit"))        # a slot for somebody's hands
        self.assertIn("you have it already", self.sh("take", "suit", "1"))
        self.assertEqual(self.sh("give", "suit"), "given")
        self.assertFalse(t.hand("suit", "testq"), "he gave it away")

    def test_the_check_before_every_command(self):
        check = "import sys; sys.path.insert(0, %r); import turn; turn._lock = %r; turn.check()" % (TOOLS, self.t.lock)
        self.t.take()
        go = lambda who: subprocess.run([sys.executable, "-c", check], env=dict(os.environ, ST2_TURN=who), capture_output=True).returncode
        self.assertEqual((go("testq"), go("suit")), (0, 1))
        self.t.hand("testq", "suit")
        self.assertEqual((go("testq"), go("suit")), (1, 0))

    def test_who_stopped_asking_is_passed_over(self):
        old = put(self.home, "build/turn.queue/0_suit")
        os.utime(old, (time.time() - 30,) * 2)
        self.assertEqual(self.t.others(), ["suit"])
        self.assertTrue(self.t.take())
        os.utime(old, (time.time() - 1000,) * 2)
        self.assertEqual(self.t.others(), [])


# ---------------------------------------------------------------- the service, with games that are only this class

class Games:
    """What a job's name begins with is what happens: crash1 (the first time only), crash, spotless, fail. refuse, dead: no games."""
    made, refuse, dead = [], "", False

    def __init__(self, n, sha, bins, note, output):
        if Games.refuse:
            raise testq.Refused(Games.refuse)
        if Games.dead:
            raise testq.Crashed(dict(why="host crashed", run="r", dumps=[], tail=[]))
        self.n, self.sha, self.games, self.ran = n, sha, ["host", "g1", "g2"][:n], []
        self.at, self.touched, self.broken, self.start, self.ended = "start", False, None, "s", False
        self.best_before = time.time() + 3000
        Games.made.append(self)
        self.dir = "run%d" % len(Games.made)
        note(run=self.dir)

    def over(self):
        return self.ended

    def goto(self, spot, folder):
        if spot == "bad":
            raise ValueError("the spot bad could not be made")
        self.at, self.touched = spot, False

    def run(self, file, folder, name, needs, origin, stop):
        first = os.path.join(folder, "seen")
        if name == "crash" or name == "crash1" and not os.path.exists(first):
            open(first, "w").close()
            self.ended = True
            raise testq.Crashed(dict(why="g1 crashed", run=self.dir, dumps=["x.dmp"], tail=["last"]))
        self.ran.append(name)
        self.touched = True
        return dict(verdict="fail" if name == "fail" else "pass", failures=["no"] if name == "fail" else [], pictures=[], seconds=1, errors={})

    def stop(self):
        self.ended = True
        return "stopped"


class Services(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.home, True)
        self.q, self.jobs, _ = testq.paths(self.home)
        put(self.home, "native/a.cpp", "one")
        put(self.home, "CMakeLists.txt")
        for d in (testq.TIMES, testq.BUILD):
            self.addCleanup((lambda d, was: (d.clear(), d.update(was) if isinstance(d, dict) else d.extend(was))), d, d.copy())
        testq.TIMES.update(SHORT)
        testq.BUILD[:] = [sys.executable, os.path.abspath(__file__), "build"]
        Games.made, Games.refuse, Games.dead = [], "", False
        self.s = testq.Service(self.home, Games)

    def add(self, name="a", **k):
        k = dict({"build": "own", "sha": "A", "submitted": time.time() - 1}, **k)
        i = "%d-%s" % (len(os.listdir(self.jobs)), name)
        os.makedirs(os.path.join(self.jobs, i))
        testq.write_json(os.path.join(self.jobs, i, "job.json"), J(name, **dict(k, id=i)))
        return i

    def result(self, i):
        return testq.read_json(os.path.join(self.jobs, i, "result.json"))

    def steps(self, *ids, seconds=8):
        """Until all these have a result."""
        def one():
            self.assertTrue(self.s.step())
            return all(self.result(i) for i in ids)
        wait_for(one, seconds)
        return [self.result(i)["verdict"] for i in ids]

    def log(self):
        with open(os.path.join(self.q, "service.log")) as f:
            return f.read()

    def test_one_session_for_all(self):
        ids = [self.add("a", games=1), self.add("fail"), self.add("b", spot="x"), self.add("c", spot="bad")]
        self.assertEqual(self.steps(*ids), ["pass", "fail", "pass", "error"])
        self.assertEqual([g.n for g in Games.made], [2])
        self.assertEqual(self.result(ids[0])["before"], ["fail", "b"][:len(self.result(ids[0])["before"])])
        self.assertEqual(self.s.turn.who(), "testq")

    def test_a_crash_is_tried_again_alone(self):
        a, b, c = self.add("a"), self.add("crash1", submitted=time.time() - 0.9), self.add("b", submitted=time.time() - 0.8)
        self.assertEqual(self.steps(a, b, c), ["pass", "pass", "pass"])
        self.assertEqual(len(Games.made), 2)
        r = self.result(b)
        self.assertRegex(r["notes"][0], r"crashed the first time: g1 crashed \(run run1, x.dmp\). Before it ran in those games: a")
        self.assertEqual((r["before"], self.result(c)["before"]), ([], ["crash1"]))

    def test_a_second_crash_is_the_result(self):
        a, b = self.add("crash"), self.add("b")
        self.assertEqual(self.steps(a, b), ["crash", "pass"])
        self.assertEqual(self.result(a)["failures"], ["g1 crashed", "x.dmp"])

    def test_games_that_never_come_up(self):
        Games.dead = True
        ids = [self.add("a"), self.add("b"), self.add("c", sha="B")]
        for _ in range(50):
            if self.result(ids[1]):
                Games.dead = False
            self.s.step()
        self.assertEqual([self.result(i)["verdict"] for i in ids], ["crash", "crash", "pass"])

    def test_the_turn_goes_to_who_waits(self):
        a = self.add()
        self.steps(a)
        self.s.step()
        self.assertEqual((self.s.turn.who(), Games.made[0].ended), ("testq", False), "nobody waits: the games stay up")
        b = self.add("b", submitted=time.time())
        self.steps(b)
        self.assertEqual(len(Games.made), 1)
        put(self.home, "build/turn.queue/0_suit")
        self.s.step()
        self.assertEqual((self.s.turn.who(), Games.made[0].ended), ("", True))

    def test_idle_games_are_stopped(self):
        testq.TIMES["idle"] = 0.3
        self.steps(self.add())
        wait_for(lambda: self.s.step() and Games.made[0].ended)
        self.assertEqual(self.s.turn.who(), "")

    def test_waits_for_the_turn_and_not_longer_than_allowed(self):
        os.makedirs(self.s.turn.lock)
        put(self.home, "build/turn.lock/who", "suit\n")
        a, b, c = self.add(), self.add("b"), self.add("c")
        for _ in range(8):
            self.s.step()
        self.assertEqual((Games.made, len(os.listdir(self.s.turn.queue))), ([], 1))
        shutil.rmtree(self.s.turn.lock)
        self.steps(a)
        other = put(self.home, "build/turn.queue/0_suit")
        os.utime(os.path.join(self.s.turn.lock, "since"), (time.time() - 1400,) * 2)     # with another 3 minutes it is more than 25
        self.s.step()
        self.assertEqual((self.s.turn.who(), Games.made[0].ended, self.result(b)), ("", True, None))
        self.s.step()
        self.assertIsNone(self.result(b), "suit is before us now")
        os.remove(other)
        self.steps(b, c)
        self.assertEqual(len(Games.made), 2)

    def test_the_turn_is_lost(self):
        self.steps(self.add())
        put(self.home, "build/turn.lock/who", "suit\n")
        self.s.step()
        self.assertTrue(Games.made[0].ended)
        self.assertEqual(self.s.turn.who(), "suit")

    def test_refused_games(self):
        Games.refuse = "not enough free memory"
        a = self.add()
        for _ in range(10):
            self.s.step()
            time.sleep(0.05)
        self.assertIsNone(self.result(a))
        self.assertIn("not enough free memory", self.s.state["now"])
        testq.TIMES.update(retry=0, refused=0.1)
        self.assertEqual(self.steps(a), ["error"])
        self.assertIn("not enough free memory", self.result(a)["failures"][0])

    def test_refused_for_three_does_not_stop_two(self):
        was = Games.__init__

        def init(self, n, *a):
            if n == 3:
                raise testq.Refused("memory")
            was(self, n, *a)
        Games.__init__ = init
        self.addCleanup(setattr, Games, "__init__", was)
        a, b = self.add("a", games=3), self.add("b")
        self.assertEqual(self.steps(b), ["pass"])
        self.assertIsNone(self.result(a))

    def test_builds_once_and_again_for_newer_ones(self):
        ids = [self.add(n, build="shared", sha=None) for n in "abc"]
        self.steps(*ids)
        self.assertEqual((lines(self.home, "builds.txt"), len(Games.made)), (["one"], 1))
        self.steps(self.add("d", build="shared", sha=None, submitted=time.time()))
        self.assertEqual((lines(self.home, "builds.txt"), len(Games.made)), (["one", "one"], 1), "the same mod: the same games")
        put(self.home, "native/a.cpp", "two")
        self.steps(self.add("e", build="shared", sha=None, submitted=time.time()))
        self.assertEqual(len(Games.made), 2)

    def test_a_build_that_fails(self):
        put(self.home, "native/a.cpp", "error here")
        a, b = self.add("a", build="shared", sha=None), self.add("own")
        self.steps(b)
        wait_for(lambda: self.s.step() and self.s.builder.error)
        for _ in range(10):
            self.s.step()
        self.assertIsNone(self.result(a))
        self.assertEqual(len(lines(self.home, "builds.txt")), 1, "not again before something changes")
        self.assertIn("C2065", testq.read_json(os.path.join(self.q, "state.json"))["build_error"])
        put(self.home, "native/a.cpp", "good again")
        self.assertEqual(self.steps(a), ["pass"])

    def test_a_build_that_fails_for_too_long(self):
        put(self.home, "native/a.cpp", "error here")
        testq.TIMES["build"] = 0.5
        a = self.add("a", build="shared", sha=None)
        self.assertEqual(self.steps(a), ["build"])
        self.assertIn("C2065", self.result(a)["failures"][0])

    def test_hands(self):
        i = self.add("hands", kind="hands", label="suit", minutes=1)
        t = threading.Thread(target=lambda: self.steps(i))
        t.start()
        wait_for(lambda: self.s.turn.who() == "suit")
        job = wait_for(lambda: (j := testq.read_json(os.path.join(self.jobs, i, "job.json")))["state"] == "live" and j)
        self.assertEqual(job["run"], "run1")
        put(self.jobs, i + "/cancel")
        t.join()
        self.assertEqual((self.result(i)["verdict"], self.s.turn.who(), Games.made[0].touched, Games.made[0].ended), ("done", "testq", True, False))
        i = self.add("hands", kind="hands", label="suit", minutes=0.005)
        self.steps(i)
        self.assertEqual(self.result(i)["notes"], ["the time is up"])

    def test_after_a_kill(self):
        stopped = []
        was, livetest.stop_run = livetest.stop_run, lambda run: stopped.append(run) or "stopped"
        self.addCleanup(setattr, livetest, "stop_run", was)
        self.s.turn.take()
        self.s.turn.hand("testq", "suit")
        testq.write_json(os.path.join(self.q, "state.json"), dict(who="suit", taken=self.s.turn.taken(), run="runX", tester=None))
        a, b, c = self.add("a", state="running"), self.add("b", state="running", restarts=1), self.add("h", state="live", kind="hands")
        self.s.recover()
        self.assertEqual((stopped, self.s.turn.who()), (["runX"], "testq"))
        self.assertEqual(self.steps(a, b, c), ["pass", "error", "stopped"])

    def test_somebody_else_took_the_turn_after_a_kill(self):
        self.s.turn.take()
        self.s.turn.hand("testq", "suit")
        testq.write_json(os.path.join(self.q, "state.json"), dict(who="suit", taken=1.0))
        self.s.recover()
        self.assertEqual(self.s.turn.who(), "suit")

    def test_cancel_and_stop(self):
        a, b = self.add("a", submitted=time.time() + 100), self.add("b", submitted=time.time() + 100)
        put(self.jobs, a + "/cancel")
        self.assertTrue(self.s.step())
        self.assertEqual((self.result(a)["verdict"], self.result(b)), ("cancelled", None))
        self.steps(self.add("c", urgent=True))
        put(self.q, "stop")
        self.assertFalse(self.s.step())
        self.assertEqual((self.s.turn.who(), Games.made[0].ended), ("", True))


# ---------------------------------------------------------------- everything as processes

class Processes(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.mkdtemp()
        for name, text in {"native/a.cpp": "one", "CMakeLists.txt": "", "times.json": json.dumps(SHORT), "own/Release/winhttp.dll": "own"}.items():
            put(self.home, name, text)
        os.makedirs(os.path.join(self.home, "testenv-runs"))
        self.env = {k: v for k, v in dict(os.environ, ST2_TESTQ_FAKE=self.home).items() if k not in ("ST2_TURN", "BUILD")}
        self.jobs = testq.paths(self.home)[1]
        self.addCleanup(self.away)

    def away(self):
        self.q("stop")
        shutil.rmtree(self.home, True)

    def start(self, *a):
        return subprocess.Popen([sys.executable, os.path.join(TOOLS, "testq.py"), *a], env=self.env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

    def q(self, *a):
        p = self.start(*a)
        return p.communicate(timeout=40)[0], p.returncode

    def file(self, name, body, needs=""):
        return put(self.home, "mine/%s.py" % name, "import helper, time\nNEEDS = dict(%s)\ndef test(t):\n    %s\n" % (needs, body.replace("\n", "\n    ")))

    def submit(self, *files, more=()):
        """All at the same time: [(output, exit code)]."""
        p = [self.start("submit", f, "--label", "me", *more) for f in files]
        return [(x.communicate(timeout=40)[0], x.returncode) for x in p]

    def test_verdicts(self):
        put(self.home, "mine/helper.py")
        good, bad, need, late, broken, error, thread = self.submit(
            self.file("good", 't.need(t.games == ["host", "g1"] and t.settled(5), "no")\nt.shot("here")\nt.say("all is well")'),
            self.file("bad", 't.expect(False, "first")\nt.expect(False, "second")\nt.ask("host", "mark x")'),
            self.file("need", 'try: t.need(False, "enough")\nexcept Exception: pass\nt.expect(False, "never")'),
            self.file("late", 'time.sleep(60)', "minutes=0.02"),
            self.file("broken", 'pass\nimport nothing_like_it'),
            self.file("error", 't.ask("g1", "error the hook is lost")'),
            self.file("thread", 't.together(lambda g: t.need(g == "host", "only the host"))\nt.expect(False, "never")'))
        self.assertEqual([x[1] for x in (good, bad, need, late, broken, error, thread)], [0, 1, 1, 1, 1, 1, 1], good[0])
        self.assertIn("all is well", good[0])
        self.assertRegex(good[0], r"picture: .*good_here_\d+_g1\.png")
        self.assertRegex(bad[0], r"(?s)FAILED: first.*FAILED: second")
        self.assertIn("FAILED: enough", need[0])
        self.assertNotIn("never", need[0] + thread[0])
        self.assertIn("TIMEOUT", late[0])
        self.assertIn("nothing_like_it", broken[0])
        self.assertRegex(error[0], r"g1: 12:.* ERROR the hook is lost")
        self.assertEqual(lines(self.home, "starts.txt"), ["2 " + os.listdir(os.path.join(self.home, "build", "testq", "bins"))[0]], "one start for all")
        self.assertEqual(self.q("status")[1], 0)

    def test_not_possible(self):
        f = put(self.home, "mine/x.py", "def test(t) pass")
        self.assertEqual(self.submit(f, os.path.join(self.home, "none.py"))[0][1], 2)
        f = self.file("x", "pass", 'spot="nowhere"')
        out, code = self.q("submit", f, "--label", "me")
        self.assertEqual(code, 2)
        self.assertIn("nowhere", out)
        out, code = self.q("submit", self.file("x", "pass", "phantoms=2"), "--label", "me", "--build", "own")
        self.assertEqual((code, "st2_phantoms" in out), (2, True))

    def test_spots(self):
        put(self.home, "mine/helper.py")
        put(self.home, "tests/live/spots/yard.py", '"""x"""\ndef make(t): t.ask("host", "mark yard")\n')
        put(self.home, "tests/live/spots/hut.py", '"""x"""\nFROM = "yard"\ndef make(t): t.ask("host", "mark hut")\n')
        at = lambda name, spot, world, more="": self.file(name, 't.need(t.ask("host", "world")["world"] == %r, "elsewhere")\n%s' % (world, more), 'spot="%s"%s' % (spot, "" if more else ", touches=False"))
        a, b = at("a", "hut", ["yard", "hut"], 't.ask("host", "mark mess")'), at("b", "start", [])
        for out, code in self.submit(a, a, b, b):
            self.assertEqual(code, 0, out)
        kept = os.listdir(os.path.join(self.home, "testenv-saves", "spots"))
        self.assertEqual((sorted(x.split("-")[0] for x in kept), len(lines(self.home, "starts.txt"))), (["hut", "yard"], 1))
        self.assertEqual(sum(x.startswith("hut") for x in lines(self.home, "loads.txt")), 1, "made for one, loaded for the other")
        self.assertLessEqual(lines(self.home, "loads.txt").count("start.st2"), 1)
        put(self.home, "tests/live/spots/yard.py", '"""x"""\ndef make(t): t.ask("host", "mark lawn")\n')
        out, code = self.submit(at("c", "hut", ["lawn", "hut"]))[0]
        self.assertEqual(code, 0, out)
        self.assertEqual(len(os.listdir(os.path.join(self.home, "testenv-saves", "spots"))), 4)

    def test_an_older_build_gets_new_games(self):
        put(self.home, "old")
        put(self.home, "mine/helper.py")
        put(self.home, "tests/live/spots/yard.py", '"""x"""\ndef make(t): t.ask("host", "mark yard")\n')
        f = self.file("a", 't.need(t.ask("host", "world")["world"] == ["yard"], "elsewhere")\nt.ask("host", "mark mess")', 'spot="yard"')
        for out, code in self.submit(f, f, more=("--build", "own")):
            self.assertEqual(code, 0, out)
        self.assertEqual(len(lines(self.home, "starts.txt")), 2)

    def test_crash_and_hang(self):
        put(self.home, "mine/helper.py")
        once = 'import os\nif not os.path.exists(%r):\n    open(%r, "w").close()\n    t.ask("g1", "%s")\n    time.sleep(0.2)'
        seen = [os.path.join(self.home, x) for x in "xyz"]
        crash, hang, always = self.submit(self.file("crash", once % (seen[0], seen[0], "crash")), self.file("hang", once % (seen[1], seen[1], "hang")), self.file("always", 't.ask("host", "crash")'))
        self.assertEqual([x[1] for x in (crash, hang, always)], [0, 0, 1], crash[0] + hang[0])
        self.assertIn("note: the games crashed the first time: g1 crashed", crash[0])
        self.assertIn("first time: g1 hangs", hang[0])
        self.assertRegex(always[0], r"(?s)CRASH .*FAILED: host crashed.*x\.dmp.*the last line")

    def test_killed_and_started_again(self):
        put(self.home, "mine/helper.py")
        flag = os.path.join(self.home, "began")
        p = self.start("submit", self.file("a", 'import os\nfirst = not os.path.exists(%r)\nopen(%r, "w").close()\nif first: time.sleep(30)' % (flag, flag)), "--label", "me", "--urgent")
        wait_for(lambda: os.path.exists(flag))
        state = testq.read_json(os.path.join(self.home, "build", "testq", "state.json"))
        testq.psutil.Process(state["pid"]).kill()       # only the service: its games and its test go on
        self.assertTrue(testq.psutil.pid_exists(state["sup"]))
        out = p.communicate(timeout=30)[0]
        self.assertEqual(p.returncode, 0, out)
        self.assertEqual(lines(self.home, "stops.txt")[:1], [os.path.basename(state["run"])])
        self.assertFalse(testq.psutil.pid_exists(state["tester"]))

    def test_expect_hands_and_stop(self):
        put(self.home, "mine/helper.py")
        self.q("expect", "suit", "5")
        p = self.start("submit", self.file("a", "pass"), "--label", "me")
        time.sleep(1.5)
        self.assertFalse(lines(self.home, "starts.txt"), "suit is expected")
        out, code = self.q("hands", "3", "--label", "suit")
        self.assertEqual((code, "ST2_TURN=suit" in out), (0, True), out)
        self.assertIn("PASS", p.communicate(timeout=20)[0])
        self.assertEqual(testq.Turn(os.path.join(self.home, "build")).who(), "suit")
        self.assertIn("ended: ", self.q("done", "suit")[0])
        wait_for(lambda: testq.Turn(os.path.join(self.home, "build")).who() != "suit")
        self.assertIn("stopped", self.q("stop")[0])
        self.assertEqual(testq.Turn(os.path.join(self.home, "build")).who(), "")
        self.assertEqual(len(lines(self.home, "starts.txt")), len(lines(self.home, "stops.txt")))

    @unittest.skipUnless(os.path.exists(os.path.join(ROOT, "build", "tests", "Release", "st2_phantoms.exe")), "st2_phantoms is not built")
    def test_players_without_a_game_read_the_settings_of_a_lone_host(self):
        put(self.home, "mine/helper.py")
        os.makedirs(os.path.join(self.home, "own", "tests", "Release"))
        shutil.copy(os.path.join(ROOT, "build", "tests", "Release", "st2_phantoms.exe"), os.path.join(self.home, "own", "tests", "Release"))
        out, code = self.submit(self.file("a", "pass", "games=1, phantoms=2"), more=("--build", "own"))[0]
        self.assertIn("FAILED: not all players without a game are there", out)      # they run and answer; there is no host
        with open(glob.glob(os.path.join(self.home, "testenv-runs", "*", "g1", "st2.ini"))[0]) as f:
            self.assertEqual(f.read().split("\n")[:5], ["[session]", "role=guest", "host=127.0.0.1:9", "secret=fake", "port=9"])


if __name__ == "__main__":
    if sys.argv[1:2] == ["testenv"]:
        sys.exit(fake_testenv(sys.argv[2:]))
    if sys.argv[1:2] == ["build"]:
        sys.exit(fake_build())
    os.environ["TURN_GAME"] = "st2testq-game.exe"       # the real one may be running
    testq = importlib.import_module("testq")
    livetest = testq.livetest
    if sys.argv[1:]:
        unittest.main()
    # Whatever is a process of its own anyway goes on side by side; together that takes a third of the time.
    each = [t.id().split(".", 1)[1] for c in (Turns, Processes) for t in unittest.defaultTestLoader.loadTestsFromTestCase(c)]
    side = [(n, subprocess.Popen([sys.executable, os.path.abspath(__file__), n], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)) for n in each]
    ok = unittest.TextTestRunner().run(unittest.TestSuite(unittest.defaultTestLoader.loadTestsFromTestCase(c) for c in (Rules, Services))).wasSuccessful()
    for name, p in side:
        out = p.communicate()[0]
        print("ok     " + name if not p.returncode else "FAILED %s\n%s" % (name, out))
        ok = ok and not p.returncode
    sys.exit(not ok)
