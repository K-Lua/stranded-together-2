# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The queue of live tests: one service plays them back to back in games that stay up, so that nobody starts games of his own for each.

    python tools/testq.py submit <file, or a name in tests/live> --label <who> [--build shared|<BUILD folder>] [--urgent] [--max-wait MIN] [--no-wait]
                                              waits for the result. Exit code: 0 pass, 1 fail, 2 it could not be run
    python tools/testq.py expect <label> [minutes]       "I submit soon": the others wait for it, 10 minutes at most; 0 takes it back
    python tools/testq.py hands <minutes> --label <who> [--build ..] [--spot ..] [--games ..]     games to play in by hand; prints what to set
    python tools/testq.py done <label>                   the hands are off again
    python tools/testq.py status | result <id> [--wait] | cancel <id> | stop
    python tools/testq.py serve                          the service; the commands above start it. It ends after half an hour without work

--build shared (the default) builds the tree as it is into build-testq, once for all who wait. A BUILD folder is copied when it is submitted.
What a test file looks like: tools/livetest.py. All state is in files under build/testq; why something was done is in build/testq/service.log."""
import argparse, contextlib, hashlib, msvcrt, os, re, shutil, subprocess, sys, time, traceback

import psutil

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import livetest
from livetest import HOME, NO_WINDOW, Crashed, Refused, Restart, again, look, read_json, write_json

ME = "testq"                                    # its label in the turns
TIMES = dict(quiet=45, late=600, idle=300, turn=1500, gone=1800, build=900, refused=900, retry=30, patience=120, poll=1.0)      # seconds
BASH = os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "Git", "bin", "bash.exe")
BUILD = [BASH, "tools/build.sh", "st2", "st2_phantoms"]
if livetest.FAKE:
    TIMES.update(read_json(os.path.join(HOME, "times.json"), {}))
    BUILD = [sys.executable, livetest.testq_tests.__file__, "build"]


# ---------------------------------------------------------------- the rules: nothing but their arguments counts

def fits(job, session):
    """session: dict(sha, shared, games, spot) of the games that are up, or None."""
    return bool(session) and job["games"] <= session["games"] and (job["sha"] == session["sha"] or not job["sha"] and session["shared"])


def due(jobs, expected, session, now):
    """Why the batch begins now, or "". expected: {label: until when}."""
    if not jobs:
        return ""
    if any(j["urgent"] for j in jobs):
        return "an urgent one"
    if any(fits(j, session) for j in jobs):
        return "the games for it are up"
    if any(now - j["submitted"] >= j["max_wait"] * 60 for j in jobs):
        return "one has waited long enough"
    if all(until <= now for until in expected.values()) and now - max(j["submitted"] for j in jobs) >= TIMES["quiet"]:
        return "nobody else is expected"
    return ""


def order(jobs, session, now):
    """The jobs as they should be played: few new games, few ways to other spots, and nobody waits for ever."""
    def key(j):
        late = now - j["submitted"] - j["max_wait"] * 60
        return (not j.get("crash"),                                             # the second try, in new games
                j["submitted"] if late > TIMES["late"] else float("inf"),       # long past its time: by age alone
                late < 0, not j["urgent"], j["kind"] == "hands",
                0 if fits(j, session) else 1 if session and j["sha"] == session["sha"] else 2, j["sha"] or "",
                -j["games"],                                                    # who needs one game can play where two are, not the other way round
                not session or j["spot"] != session["spot"], j["spot"], j["touches"], j["submitted"])
    return sorted(jobs, key=key)


# ---------------------------------------------------------------- whose turn it is

class Turn:
    """What build/turn.sh does, file by file, so that both can be used at the same time. tools/turn.py reads it."""

    def __init__(self, folder):
        self.lock, self.queue = os.path.join(folder, "turn.lock"), os.path.join(folder, "turn.queue")
        self.part = os.path.join(folder, "turn.who.testq")

    def who(self):
        try:
            with open(os.path.join(self.lock, "who"), encoding="utf-8") as f:
                return f.read().strip()
        except OSError:
            return ""

    def _waiting(self, seconds):
        out = []
        for f in os.listdir(self.queue) if os.path.isdir(self.queue) else []:
            with contextlib.suppress(OSError):
                if time.time() - os.path.getmtime(os.path.join(self.queue, f)) < seconds:
                    out.append(f)
        return sorted(out)

    def others(self):
        """The labels of everybody else who waits; who was told "busy" keeps his place for 15 minutes."""
        return [f.partition("_")[2] for f in self._waiting(900) if f.partition("_")[2] != ME]

    def game(self):
        """Somebody's games are still up: ending, or the user plays."""
        name = os.environ.get("TURN_GAME", "DS2.exe").lower()
        return any((p.info["name"] or "").lower() == name for p in psutil.process_iter(["name"]))

    def take(self):
        """One try; to be repeated within 20 s, else the next in the queue is asked. Between two tries the place is kept."""
        if self.who() == ME:
            return True
        os.makedirs(self.queue, exist_ok=True)
        for f in set(os.listdir(self.queue)) - set(self._waiting(900)):
            with contextlib.suppress(OSError):
                os.remove(os.path.join(self.queue, f))
        mine = next((f for f in self._waiting(900) if f.partition("_")[2] == ME), "%d_%s" % (time.time_ns(), ME))
        place = os.path.join(self.queue, mine)
        with open(place, "a"):
            os.utime(place)
        if os.path.exists(self.lock) or self._waiting(20)[:1] != [mine] or self.game():
            return False
        try:
            os.mkdir(self.lock)
        except OSError:
            return False
        for name, text in (("who", ME + "\n"), ("since", time.strftime("%H:%M:%S\n")), ("strict", "")):
            with open(os.path.join(self.lock, name), "w", newline="\n") as f:
                f.write(text)
        self.leave()
        return True

    def leave(self):
        for f in self._waiting(1e9):
            if f.partition("_")[2] == ME:
                with contextlib.suppress(OSError):
                    again(lambda: os.remove(os.path.join(self.queue, f)))

    def give(self):
        if self.who() == ME:
            for name in ("who", "since", "strict"):
                with contextlib.suppress(FileNotFoundError):
                    again(lambda: os.remove(os.path.join(self.lock, name)))
            again(lambda: os.rmdir(self.lock))

    def hand(self, old, new):
        """The same turn under another name. False: `old` does not have it any more."""
        if self.who() != old:
            return False
        with open(self.part, "w", newline="\n") as f:
            f.write(new + "\n")
        again(lambda: os.replace(self.part, os.path.join(self.lock, "who")))
        return True

    def taken(self):
        """When this turn began; 0: nobody's."""
        try:
            return os.path.getmtime(os.path.join(self.lock, "since"))
        except OSError:
            return 0


# ---------------------------------------------------------------- the files

def paths(home):
    q = os.path.join(home, "build", "testq")
    return q, os.path.join(q, "jobs"), os.path.join(q, "expect")


def store(q, folder):
    """The binaries of a build, kept under the sum of its winhttp.dll: (sum, has st2_phantoms.exe)."""
    with open(os.path.join(folder, "Release", "winhttp.dll"), "rb") as f:
        sha = hashlib.sha256(f.read()).hexdigest()
    to = os.path.join(q, "bins", sha[:16])
    for name in (os.path.join("tests", "Release", "st2_phantoms.exe"), os.path.join("Release", "winhttp.dll")):
        a, b = os.path.join(folder, name), os.path.join(to, name)
        if os.path.exists(a) and not os.path.exists(b):
            os.makedirs(os.path.dirname(b), exist_ok=True)
            part = "%s.%d" % (b, os.getpid())
            shutil.copyfile(a, part)
            again(lambda: os.replace(part, b))
    return sha[:16], os.path.exists(os.path.join(to, "tests", "Release", "st2_phantoms.exe"))


class Alone:
    """One service at a time: a lock that Windows takes back when the process ends, however it ends."""

    def __init__(self, q):
        os.makedirs(q, exist_ok=True)
        self.f = open(os.path.join(q, "service.lock"), "a+")

    def get(self, seconds=0.0):
        end = time.time() + seconds
        while True:
            try:
                self.f.seek(0)
                msvcrt.locking(self.f.fileno(), msvcrt.LK_NBLCK, 1)
                return True
            except OSError:
                if time.time() >= end:
                    self.f.close()
                    return False
                time.sleep(0.1)


def serving(q):
    a = Alone(q)
    if not a.get(0.15):                         # not at once: another command may be looking at the same moment
        return True
    a.f.close()
    return False


# ---------------------------------------------------------------- the build that all share

class Builder:
    def __init__(self, home, q):
        self.home, self.q = home, q
        self.p, self.started, self.error, self.failed, self.tree = None, 0, "", 0, None

    def stamp(self):
        n = newest = 0
        for top in ("native", "tests", "CMakeLists.txt"):
            top = os.path.join(self.home, top)
            for d, _, files in os.walk(top) if os.path.isdir(top) else [(self.home, [], ["CMakeLists.txt"])]:
                for f in files:
                    if not f.endswith((".gen.inc", ".pyc")):        # the build writes the first itself
                        with contextlib.suppress(OSError):
                            newest = max(newest, os.path.getmtime(os.path.join(d, f)))
                            n += 1
        return n, newest

    def start(self):
        """False: it is running already, or it failed and nothing has changed since."""
        if self.p or self.error and self.stamp() == self.tree:
            return False
        self.tree, self.started = self.stamp(), time.time()
        with open(os.path.join(self.q, "build.txt"), "w") as out:
            self.p = subprocess.Popen(BUILD, cwd=self.home, env=dict(os.environ, BUILD="build-testq", FEATURES=""), stdin=subprocess.DEVNULL,
                                      stdout=out, stderr=subprocess.STDOUT, creationflags=NO_WINDOW)
        return True

    def poll(self):
        """The sum of a build that has just been finished, "" after a failure, None: nothing new."""
        if not self.p or self.p.poll() is None:
            return None
        code, self.p = self.p.returncode, None
        if code == 0:
            self.error, self.failed = "", 0
            return store(self.q, os.path.join(self.home, "build-testq"))[0]
        with open(os.path.join(self.q, "build.txt"), encoding="utf-8", errors="replace") as f:
            self.error = f.read().strip()[-1500:] or "the build ended with %d" % code
        self.failed = self.failed or time.time()
        return ""


# ---------------------------------------------------------------- the service

class Service:
    def __init__(self, home=HOME, sessions=livetest.Session):
        self.home, self.sessions = home, sessions
        self.q, self.jobs_dir, self.expect_dir = paths(home)
        os.makedirs(self.jobs_dir, exist_ok=True)
        self.turn = Turn(os.path.join(home, "build"))
        self.builder = Builder(home, self.q)
        self.session, self.shared = None, False
        self.finished = set()                   # ids that need no second look
        self.refused = {}                       # number of games -> dict(since, tries, until, why)
        self.bad = {}                           # build -> how often its games did not come up
        self.going, self.played = "", 0         # why the batch goes on; what was played in this turn
        self.active = time.time()
        self.told = self.posted = ""
        self.state = {"pid": os.getpid(), "who": ME, "sup": None, "run": None, "tester": None, "now": "begins"}

    # ---- words

    def log(self, what):
        with open(os.path.join(self.q, "service.log"), "a", encoding="utf-8") as f:
            f.write(time.strftime("%m-%d %H:%M:%S ") + what.replace("\n", " | ") + "\n")

    def note(self, **k):
        """What has to be known if this process is killed, and what `status` shows."""
        s = self.session
        self.state.update(k, build_error=self.builder.error, session=s and dict(run=s.dir, games=s.games, sha=s.sha, at=s.at, touched=s.touched, ran=s.ran))
        write_json(os.path.join(self.q, "state.json"), self.state)

    def now(self, what):
        if what != self.told:
            self.told = what
            self.log(what)
            self.note(now=what)
            self.post(what)

    def post(self, what, state="running"):
        """To the dashboard, if there is one; whether it arrives is all the same."""
        script = os.path.join(self.home, "devdash", "post.py")
        if os.path.exists(script):
            with contextlib.suppress(OSError):
                subprocess.Popen([sys.executable, script, "testq", what[:200], "--title", "Live tests", "--state", state], stdin=subprocess.DEVNULL,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=NO_WINDOW)

    # ---- jobs

    def folder(self, job):
        return os.path.join(self.jobs_dir, job["id"])

    def asked(self, job, what):
        return os.path.exists(os.path.join(self.folder(job), what))

    def write(self, job, **k):
        job.update(k)
        write_json(os.path.join(self.folder(job), "job.json"), job)

    def open_jobs(self):
        out = []
        for i in sorted(set(os.listdir(self.jobs_dir)) - self.finished):
            if os.path.exists(os.path.join(self.jobs_dir, i, "result.json")):
                self.finished.add(i)
            elif job := read_json(os.path.join(self.jobs_dir, i, "job.json")):
                out.append(job)
        return out

    def finish(self, job, verdict, **r):
        r = dict(dict(id=job["id"], name=job["name"], label=job["label"], verdict=verdict, failures=[], notes=[], seconds=0, pictures=[], errors={}, before=[],
                      run=self.session and self.session.dir, sha=job["sha"], ended=time.time()), **r)
        if c := job.get("crash"):
            r["notes"] = r["notes"] + ["the games crashed the first time: %s (run %s%s). Before it ran in those games: %s" % (
                c["why"], c["run"], "".join(", " + d for d in c["dumps"]), ", ".join(c["before"]) or "nothing")]
        write_json(os.path.join(self.folder(job), "result.json"), r)
        self.finished.add(job["id"])
        self.log("%s: %s%s" % (job["id"], verdict, ": " + "; ".join(r["failures"])[:300] if r["failures"] else ""))

    def expected(self):
        out = {}
        for f in os.listdir(self.expect_dir) if os.path.isdir(self.expect_dir) else []:
            with contextlib.suppress(OSError, ValueError):
                with open(os.path.join(self.expect_dir, f)) as h:
                    out[f] = float(h.read())
        return out

    # ---- after a kill

    def recover(self):
        old = read_json(os.path.join(self.q, "state.json"), {})
        with contextlib.suppress(psutil.Error, TypeError):
            if any("livetest.py" in x for x in psutil.Process(old.get("tester")).cmdline()):
                livetest.kill_tree(old["tester"])
        run = old.get("run") or old.get("sup") and livetest.run_of(old["sup"])
        if run:
            self.log("a run was left behind: %s: %s" % (run, livetest.stop_run(run)))
        if old.get("who", ME) != ME and old.get("taken") == self.turn.taken():
            self.turn.hand(old["who"], ME)      # it was a slot for somebody's hands
        for job in self.open_jobs():
            if job["state"] == "live":
                self.finish(job, "stopped", failures=["the service was ended"])
            elif job["state"] == "running" and job["restarts"]:
                self.finish(job, "error", failures=["the service ended twice while it ran"])
            elif job["state"] == "running":
                self.write(job, state="waiting", restarts=1)
                self.log("%s ran when the service ended: once more" % job["id"])
        ends = sorted((os.path.getmtime(os.path.join(self.jobs_dir, i)), i) for i in self.finished)
        for _, i in ends[:-300]:
            shutil.rmtree(os.path.join(self.jobs_dir, i), ignore_errors=True)
        used, bins = {j["sha"] for j in self.open_jobs()}, os.path.join(self.q, "bins")
        for d in os.listdir(bins) if os.path.isdir(bins) else []:
            if d not in used and time.time() - os.path.getmtime(os.path.join(bins, d)) > 86400:
                shutil.rmtree(os.path.join(bins, d), ignore_errors=True)
        self.note()

    # ---- the games

    def view(self):
        s = self.session
        return s and dict(sha=s.sha, shared=self.shared, games=s.n, spot=None if s.touched else s.at)

    def end_games(self, why):
        if self.session:
            s, self.session = self.session, None
            self.log("the games are stopped, %s: %s" % (why, s.stop()))

    def close(self, why):
        """No games, and the turn for somebody else."""
        self.end_games(why)
        if self.turn.who() == ME:
            self.turn.give()
            self.log("the turn is given back: " + why)
        self.played = 0

    def begin(self, job, ready):
        """New games: as many as the tests of this build need at most, so that they all find room."""
        n = max([job["games"]] + [j["games"] for j in ready if j["sha"] == job["sha"] and not self.aside(j)])
        self.now("starts %d game%s for %s, build %s" % (n, "s" * (n > 1), job["id"], job["sha"]))
        t = time.time()
        try:
            self.session = self.sessions(n, job["sha"], os.path.join(self.q, "bins", job["sha"]), self.note, os.path.join(self.q, "testenv.txt"))
        except Refused as e:
            old = self.refused.get(n) or {"since": time.time(), "tries": 0}
            self.refused[n] = dict(old, tries=old["tries"] + 1, until=time.time() + TIMES["retry"], why=str(e))
            raise
        except Crashed:
            self.bad[job["sha"]] = self.bad.get(job["sha"], 0) + 1
            raise
        self.shared = job["build"] == "shared"
        self.refused = {k: v for k, v in self.refused.items() if k > n}
        self.bad.pop(job["sha"], None)
        self.log("all in the world after %.0f s: %s%s" % (time.time() - t, self.session.dir, "" if self.session.start else "; this build cannot go back to a spot, new games instead"))

    def aside(self, job):
        """Its games were refused a moment ago."""
        return any(n <= job["games"] and r["until"] > time.time() for n, r in self.refused.items())

    def ready_for(self, job, ready):
        """The games for it, at its spot."""
        s = self.session
        if s:
            why = ("another build" if s.sha != job["sha"] else "more games are needed" if s.n < job["games"] else s.broken or
                   "the second try is in new ones" * bool(job.get("crash") and s.ran) or "the run is over" * bool(s.over()) or
                   "the scenario ends soon" * bool(s.best_before < time.time() + job["minutes"] * 60))
            if why:
                self.end_games(why)
        for new in (not self.session, True):
            if new:
                self.end_games("for new ones")
                self.begin(job, ready)
            try:
                self.now("%s: to the spot %s" % (job["id"], job["spot"]))
                return self.session.goto(job["spot"], self.folder(job))
            except Restart as e:
                self.log(str(e))
                last = e
        raise ValueError("not at the spot %s, in new games neither: %s" % (job["spot"], last))

    def work(self, job, ready):
        self.active = time.time()
        try:
            try:
                self.write(job, state="running")
                self.ready_for(job, ready)
                self.played += 1
                if job["kind"] == "hands":
                    return self.hands(job)
                before = list(self.session.ran)
                self.now("%s runs (%s, at %s, %s)" % (job["id"], ",".join(self.session.games), job["spot"], "after " + ", ".join(before) if before else "the first in these games"))
                r = self.session.run(os.path.join(self.folder(job), "test.py"), self.folder(job), job["name"], job["needs"], job["file"], lambda: self.asked(job, "cancel"))
                self.finish(job, r.pop("verdict"), before=before, **r)
                if self.session.broken:
                    self.log(self.session.broken)
            except (livetest.play.Gone, SystemExit) as e:   # somebody else has the turn, or a game does not answer the service itself
                if self.turn.who() != ME:
                    raise Refused("the turn is not ours any more")
                end = time.time() + livetest.WAIT["hang"]           # a game that has just crashed or hangs: the run ends a little later
                while self.session and not self.session.over() and time.time() < end:
                    time.sleep(0.1)
                if not self.session or not self.session.over():
                    raise ValueError("the games could not be used: %s" % e)
                raise Crashed(self.session.crash())
        except Refused as e:
            self.write(job, state="waiting")
            self.now("the games are refused: %s" % e)
        except Crashed as e:
            self.crashed(job, dict({"failures": []}, **e.args[0]), ready)
        except ValueError as e:                 # a spot that cannot be made
            self.finish(job, "error", failures=[str(e)])
        except Exception as e:
            self.log(traceback.format_exc())
            self.finish(job, "error", failures=["tools/testq.py itself: %r" % e])
            self.end_games("after an error in the service")
        self.active = time.time()

    def crashed(self, job, c, ready):
        c["before"] = list(self.session.ran) if self.session else []
        self.log("%s: %s" % (job["id"], c["why"]))
        self.end_games("they are gone")
        end = dict(run=c["run"], before=c["before"], log=c["tail"])
        if job.get("crash") or job["kind"] == "hands":
            self.finish(job, "crash", failures=[c["why"]] + c["failures"] + c["dumps"], **end)
        else:
            self.write(job, state="waiting", crash=c)
        if self.bad.get(job["sha"], 0) > 1:     # twice in a row they did not come up: nobody else needs to try
            for j in ready:
                if j["sha"] == job["sha"] and j["id"] not in self.finished:
                    self.finish(j, "crash", failures=["the games do not come up with this build: " + c["why"]] + c["dumps"], **end)
            del self.bad[job["sha"]]

    def hands(self, job):
        """The turn and the games are somebody's own for some minutes."""
        s, me = self.session, job["label"]
        self.turn.hand(ME, me)
        self.note(who=me, taken=self.turn.taken())
        until = time.time() + job["minutes"] * 60
        self.write(job, state="live", run=s.dir, until=until)
        self.now("%s has the games in his hands until %s" % (me, time.strftime("%H:%M", time.localtime(until))))
        why = ""
        while not why:
            time.sleep(min(0.5, TIMES["poll"]))
            why = ("said done" if self.asked(job, "cancel") else "the time is up" if time.time() >= until else
                   "the run is over" if s.over() else "the turn was given away" if self.turn.who() != me else "the service is asked to stop" if self.stopping() else "")
        kept = self.turn.hand(me, ME)
        self.note(who=ME, taken=None)
        s.touched = True
        s.ran.append("the hands of " + me)
        if why == "the run is over":
            self.finish(job, "crash", failures=[s.crash()["why"]])
        else:
            self.finish(job, "done", notes=[why])
        if s.over() or not kept:
            self.end_games(why)

    # ---- one look at everything

    def stopping(self):
        return os.path.exists(os.path.join(self.q, "stop"))

    def tired(self, job):
        """Others wait, and this turn has been long enough, or would be with this job."""
        held = time.time() - self.turn.taken()
        return self.played and self.turn.others() and held + (job["minutes"] * 60) > TIMES["turn"]

    def built(self, jobs):
        """Keeps the shared build as new as the newest submission; the sum goes to all who wait for one."""
        b = self.builder
        shared = [j for j in jobs if j["build"] == "shared"]
        sha = b.poll()
        if sha:
            self.log("built %s in %.0f s" % (sha, time.time() - b.started))
            for j in shared:
                if j["submitted"] <= b.started:
                    self.write(j, sha=sha)
        elif sha == "":
            self.told = ""
            self.now("the shared build failed, it is tried again when a source changes: " + b.error)
        if self.going and any(not j["sha"] for j in shared) and b.start():
            self.log("builds the tree for %s" % ", ".join(j["id"] for j in shared if not j["sha"]))
        for j in shared:
            if not j["sha"] and b.failed and time.time() - max(b.failed, j["submitted"]) > TIMES["build"]:
                self.finish(j, "build", failures=[b.error])

    def step(self):
        """False: it is over."""
        if self.stopping():
            self.close("it was asked to stop")
            self.turn.leave()
            return False
        now = time.time()
        jobs = self.open_jobs()
        for j in jobs:
            if self.asked(j, "cancel"):
                self.finish(j, "cancelled")
            elif gone := next((r for n, r in self.refused.items() if n <= j["games"] and r["tries"] >= 10 and now - max(r["since"], j["submitted"]) > TIMES["refused"]), None):
                self.finish(j, "error", failures=["no games could be started: " + gone["why"]])
        jobs = [j for j in jobs if j["id"] not in self.finished]
        if self.session and (self.turn.who() != ME or self.session.over()):
            self.end_games("the run is over" if self.session.over() else "the turn is not ours any more")
        why = due(jobs, self.expected(), self.view(), now)
        if why and not self.going:
            self.log("goes on with %d: %s" % (len(jobs), why))
        self.going = (self.going or why) if jobs else ""
        self.built(jobs)
        jobs = [j for j in jobs if j["id"] not in self.finished]
        ready = [j for j in jobs if j["sha"]]
        can = order([j for j in ready if not self.aside(j)], self.view(), now) if self.going else []
        if can:
            if not self.turn.take():
                self.now("waits for the turn, " + (self.turn.who() + " has it" if self.turn.who() else "a game is still running" if self.turn.game() else "others are before"))
            elif self.tired(can[0]):
                self.close("others wait: %s" % ", ".join(self.turn.others()))
            else:
                self.work(can[0], ready)
            return True
        if self.turn.who() == ME:
            others = self.turn.others()
            idle = now - self.active
            again_soon = self.refused and now - self.turn.taken() < TIMES["patience"]      # the games of the one before may just be ending
            if others and not again_soon or idle > TIMES["idle"] or not jobs and not self.session:
                self.close("others wait: " + ", ".join(others) if others else "nothing to do for %d s" % idle)
            elif not jobs:
                self.now("the games stay up for the next one")
        elif not jobs:
            self.turn.leave()
            self.now("nothing to do")
            if now - self.active > TIMES["gone"]:
                self.log("it ends: nothing to do for %d minutes" % (TIMES["gone"] / 60))
                return False
        if jobs:
            if self.turn.who() != ME:
                self.active = now
            if not self.going:
                self.now("%d wait for others to join%s" % (len(jobs), "".join(", " + x for x, t in self.expected().items() if t > now)))
            elif self.builder.p:
                self.now("builds the tree")
        return True

    def serve(self):
        self.log("---- the service begins, process %d" % os.getpid())
        for f in ("stop", "stopped"):
            with contextlib.suppress(OSError):
                os.remove(os.path.join(self.q, f))
        try:
            self.recover()
            while self.step():
                time.sleep(TIMES["poll"])
        except BaseException:
            self.log(traceback.format_exc())
            self.close("the service broke")
            raise
        finally:
            self.note(now="ended", pid=None)
            self.post("ended", "stopped")
            if self.stopping():
                os.replace(os.path.join(self.q, "stop"), os.path.join(self.q, "stopped"))


# ---------------------------------------------------------------- the commands

def ensure():
    """The service runs. It must outlive this command, and what it says must not go to this one's output."""
    q = paths(HOME)[0]
    if serving(q):
        return
    env = {k: v for k, v in os.environ.items() if k not in ("BUILD", "FEATURES", "ST2_TURN", "PYTHONPATH")}
    with open(os.path.join(q, "serve.txt"), "a") as out:
        for flags in (NO_WINDOW | subprocess.CREATE_BREAKAWAY_FROM_JOB, NO_WINDOW):
            try:
                return subprocess.Popen([sys.executable, os.path.abspath(__file__), "serve"], cwd=HOME, env=env, stdin=subprocess.DEVNULL, stdout=out, stderr=out, creationflags=flags)
            except OSError:
                pass                            # the job of this shell lets nobody out


def show(r, folder):
    print("%s  %s (%s)  %s s, build %s, run %s" % (r["verdict"].upper(), r["id"], r["label"], r["seconds"], r["sha"], r["run"]))
    for n in r["notes"]:
        print("  note:", n)
    for x in r["failures"]:
        print("  FAILED:", x)
    for g, lines in r["errors"].items():
        for x in lines[:5]:
            print("  %s: %s" % (g, x[:250]))
    if r["before"]:
        print("  before it in the same games:", ", ".join(r["before"]))
    log = os.path.join(folder, "log.txt")
    if os.path.exists(log):
        with open(log, encoding="utf-8", errors="replace") as f:
            lines = f.read().splitlines()
        print("  log: %s, the end of it:" % log)
        for x in lines[-15:]:
            print("    " + x[:300])
    for x in r.get("log", [])[-15:]:
        print("    " + x[:300])
    for x in r["pictures"]:
        print("  picture:", x)
    return {"pass": 0, "done": 0, "fail": 1, "crash": 1, "timeout": 1}.get(r["verdict"], 2)


def wait(q, folder, live=False):
    """Until there is a result (live: or the games are there), and says what it is waiting for."""
    said = ""
    for n in range(10**9):
        if r := read_json(os.path.join(folder, "result.json")):
            return show(r, folder)
        if live and (j := read_json(os.path.join(folder, "job.json"), {})).get("state") == "live":
            print("the games are yours until %s: %s\nset ST2_TURN=%s for every command; when you are through: python tools/testq.py done %s" % (
                time.strftime("%H:%M:%S", time.localtime(j["until"])), j["run"], j["label"], j["label"]))
            return 0
        if os.path.exists(os.path.join(q, "stopped")) and not serving(q):
            print("somebody stopped the service. It stays in the queue: the next submit, or `serve`, starts it again")
            return 2
        if n % 20 == 19:
            ensure()
        s = read_json(os.path.join(q, "state.json"), {})
        text = s.get("now", "") + ("\n  the shared build fails: " + s["build_error"] if s.get("build_error") and "failed" not in s["now"] else "")
        if text != said:
            said = text
            print(time.strftime("%H:%M:%S"), text[:1800], flush=True)
        time.sleep(0.25)


def add(o, kind, name, file, needs, minutes):
    """Files a job; its folder. SystemExit: what is wrong with it."""
    q, jobs, expect = paths(HOME)
    sha = None
    if o.build != "shared":
        folder = os.path.join(HOME, o.build)
        if not os.path.exists(os.path.join(folder, "Release", "winhttp.dll")):
            raise ValueError("there is no Release/winhttp.dll in %s" % folder)
        sha, phantoms = store(q, folder)
        if needs["phantoms"] and not phantoms:
            raise ValueError("it needs tests/Release/st2_phantoms.exe in %s: build the target st2_phantoms too" % folder)
    livetest.chain(needs["spot"])
    if needs["games"] not in (1, 2, 3):
        raise ValueError("1, 2 or 3 games")
    base = i = "%s-%s" % (time.strftime("%m%d-%H%M%S"), name)
    for n in range(2, 1000):
        with contextlib.suppress(FileExistsError):
            os.makedirs(os.path.join(jobs, i))
            break
        i = "%s-%d" % (base, n)
    d = os.path.join(jobs, i)
    if file:
        shutil.copyfile(file, os.path.join(d, "test.py"))
    write_json(os.path.join(d, "job.json"), dict(id=i, kind=kind, name=name, label=o.label, file=file, needs=needs, games=needs["games"], spot=needs["spot"], touches=needs["touches"],
               minutes=minutes, build=o.build, sha=sha, urgent=o.urgent, max_wait=o.max_wait, submitted=time.time(), state="waiting", restarts=0))
    with contextlib.suppress(OSError):
        os.remove(os.path.join(expect, o.label))
    with contextlib.suppress(OSError):
        os.remove(os.path.join(q, "stopped"))
    ensure()
    return d


def label(text):
    if not re.fullmatch(r"[A-Za-z0-9-]+", text) or text == ME:
        raise argparse.ArgumentTypeError("letters, digits and - only, and not " + ME)
    return text


def command(o):
    q, jobs, expect = paths(HOME)
    os.makedirs(jobs, exist_ok=True)
    if o.command == "serve":
        a = Alone(q)
        if not a.get(3):
            print("it runs already")
            return 0
        os.environ["ST2_TURN"] = ME
        Service().serve()
    elif o.command == "submit":
        file = o.test if o.test.endswith(".py") else os.path.join(livetest.LIVE, o.test + ".py")
        file = os.path.abspath(file)
        needs, _ = look(file, "test")
        d = add(o, "test", re.sub(r"[^A-Za-z0-9_-]", "_", os.path.basename(file)[:-3]), file, needs, needs["minutes"])
        print("filed as", os.path.basename(d), flush=True)
        return 0 if o.no_wait else wait(q, d)
    elif o.command == "hands":
        if not 0 < o.minutes <= 25:
            raise ValueError("25 minutes at most: others wait")
        d = add(o, "hands", "hands", "", dict(livetest.DEFAULTS, spot=o.spot, games=o.games), o.minutes)
        print("filed as", os.path.basename(d), flush=True)
        return wait(q, d, True)
    elif o.command == "done":
        mine = [i for i in os.listdir(jobs) if not os.path.exists(os.path.join(jobs, i, "result.json")) and
                (j := read_json(os.path.join(jobs, i, "job.json"), {})).get("kind") == "hands" and j["label"] == o.label]
        for i in mine:
            open(os.path.join(jobs, i, "cancel"), "w").close()
        print("ended:" if mine else "nothing of yours is in the queue", *mine)
    elif o.command == "expect":
        os.makedirs(expect, exist_ok=True)
        f = os.path.join(expect, o.label)
        if o.minutes > 0:
            with open(f, "w") as h:
                h.write(str(time.time() + o.minutes * 60))
        elif os.path.exists(f):
            os.remove(f)
    elif o.command in ("result", "cancel"):
        d = os.path.join(jobs, o.id)
        if not os.path.exists(os.path.join(d, "job.json")):
            raise ValueError("there is no job " + o.id)
        r = read_json(os.path.join(d, "result.json"))
        if o.command == "result":
            if o.wait:
                return wait(q, d)
            if not r:
                print("no result yet:", read_json(os.path.join(d, "job.json"))["state"])
                return 3
            return show(r, d)
        if r:
            print("it is over: " + r["verdict"])
        else:
            open(os.path.join(d, "cancel"), "w").close()
            ensure()                            # it writes the result
    elif o.command == "stop":
        if not serving(q):
            print("it does not run")
            return 0
        open(os.path.join(q, "stop"), "w").close()
        print("it finishes the test that runs")
        while serving(q):
            time.sleep(0.3)
        print("stopped")
    elif o.command == "status":
        s, t = read_json(os.path.join(q, "state.json"), {}), Turn(os.path.join(HOME, "build"))
        print("the service %s: %s" % ("runs" if serving(q) else "does not run", s.get("now", "")))
        if g := s.get("session"):
            print("games: %s, build %s, at %s%s, run %s\n  ran: %s" % (",".join(g["games"]), g["sha"], g["at"], " (touched)" * g["touched"], g["run"], ", ".join(g["ran"]) or "nothing yet"))
        print("turn: %s; in its queue: %s" % (t.who() or "free", ", ".join(f.partition("_")[2] for f in t._waiting(900)) or "nobody"))
        if s.get("build_error"):
            print("the shared build fails:\n" + s["build_error"])
        for f in sorted(os.listdir(expect)) if os.path.isdir(expect) else []:
            with open(os.path.join(expect, f)) as h:
                if (left := float(h.read()) - time.time()) > 0:
                    print("expected: %s, for %.0f more minutes" % (f, left / 60))
        for i in sorted(os.listdir(jobs)):
            j = read_json(os.path.join(jobs, i, "job.json"))
            if j and not os.path.exists(os.path.join(jobs, i, "result.json")):
                print("  %-8s %s (%s) %d games at %s, build %s, since %.0f min%s" % (j["state"], i, j["label"], j["games"], j["spot"], j["sha"] or "shared, not built yet",
                      (time.time() - j["submitted"]) / 60, ", crashed once" * bool(j.get("crash"))))
    return 0


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    s = a.add_subparsers(dest="command", required=True)
    for name in ("submit", "hands"):
        p = s.add_parser(name)
        p.add_argument(*(["test"] if name == "submit" else ["minutes"]), **({} if name == "submit" else {"type": float}))
        p.add_argument("--label", type=label, required=True)
        p.add_argument("--build", default="shared")
        p.add_argument("--urgent", action="store_true")
        p.add_argument("--max-wait", type=float, default=10, metavar="MIN")
    p.add_argument("--spot", default="start")
    p.add_argument("--games", type=int, default=2)
    s.choices["submit"].add_argument("--no-wait", action="store_true")
    p = s.add_parser("expect")
    p.add_argument("label", type=label)
    p.add_argument("minutes", type=float, nargs="?", default=10)
    s.add_parser("done").add_argument("label", type=label)
    s.add_parser("cancel").add_argument("id")
    p = s.add_parser("result")
    p.add_argument("id")
    p.add_argument("--wait", action="store_true")
    for name in ("status", "stop", "serve"):
        s.add_parser(name)
    sys.stdout.reconfigure(errors="replace")
    try:
        sys.exit(command(a.parse_args()))
    except ValueError as e:
        print("not possible: %s" % e)
        sys.exit(2)


if __name__ == "__main__":
    main()
