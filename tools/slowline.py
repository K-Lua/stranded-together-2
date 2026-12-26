"""A slow line between the host and everybody else, on one PC: every guest talks to this program, and it passes on to the host what gets through.

  python tools/slowline.py <listen port> <host's port> [--mbit 2] [--ping 80] [--loss 1] [--jitter 5] [--buffer 250]

mbit: what the host can send, shared by all guests, and what each guest can send. What does not fit waits; what would wait longer than the buffer (ms) is thrown
away, as a home router does it. ping: there and back, ms. loss: percent, each way. It writes a line of numbers every ten seconds. The same model as tests/simnet.hpp.
tools/longtest.py --slow 2,80,1 uses it.
"""
import argparse, ctypes, heapq, random, select, socket, sys, threading, time


class Line:
    """What one player can send."""

    def __init__(self, mbit, buffer_ms):
        self.rate, self.buffer = mbit * 1e6 / 8, buffer_ms / 1000
        self.free = 0.0
        self.bytes = self.full = self.lost = 0
        self.wait = 0.0

    def take(self, now, n):
        """When these bytes are through, or None."""
        start = max(self.free, now)
        if start - now > self.buffer:
            self.full += 1
            return None
        self.wait = max(self.wait, start - now)
        self.bytes += n
        self.free = start + (n + 28) / self.rate          # with the headers of IP and UDP
        return self.free


class SlowLine(threading.Thread):
    def __init__(self, listen, host, mbit=2, ping=80, loss=1, jitter=5, buffer=250, out=None):
        super().__init__(daemon=True)
        self.new = lambda: Line(mbit, buffer)
        self.host, self.ping, self.loss, self.jitter, self.out = ("127.0.0.1", host), ping / 1000, loss / 100, jitter / 1000, out
        self.front = self.socket()
        self.front.bind(("127.0.0.1", listen))
        self.up = self.new()                              # the host's
        self.guests = {}                                  # address -> (socket to the host, his line)
        self.by_socket = {}
        self.stop = False

    @staticmethod
    def socket():
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
        s.setblocking(False)
        return s

    def run(self):
        ctypes.windll.winmm.timeBeginPeriod(1)
        way, n, said = [], 0, time.perf_counter()
        while not self.stop:
            wait = max(0.0, min(0.05, way[0][0] - time.perf_counter())) if way else 0.05
            for s in select.select([self.front, *self.by_socket], [], [], wait)[0]:
                while True:
                    try:
                        data, who = s.recvfrom(2048)
                    except BlockingIOError:
                        break
                    except ConnectionResetError:          # Windows: nobody listens at the other end just now
                        continue
                    if s is self.front:
                        if who not in self.guests:
                            self.guests[who] = (self.socket(), self.new())
                            self.by_socket[self.guests[who][0]] = who
                        line, by, to = self.guests[who][1], self.guests[who][0], self.host
                    else:
                        line, by, to = self.up, self.front, self.by_socket[s]
                    at = line.take(time.perf_counter(), len(data))
                    if at is None:
                        continue
                    if random.random() < self.loss:
                        line.lost += 1
                        continue
                    n += 1
                    heapq.heappush(way, (at + self.ping / 2 + random.random() * self.jitter, n, by, to, data))
            now = time.perf_counter()
            while way and way[0][0] <= now:
                _, _, by, to, data = heapq.heappop(way)
                by.sendto(data, to)
            if now - said >= 10:
                self.say(now - said)
                said = now

    def say(self, seconds):
        for name, l in [("host", self.up)] + [("guest %d" % (i + 1), g[1]) for i, g in enumerate(self.guests.values())]:
            if l.bytes:
                print("%s %-8s %5.0f kbit/s, waited up to %3.0f ms, thrown away %d, lost %d" % (time.strftime("%H:%M:%S"), name, l.bytes * 8 / 1000 / seconds, l.wait * 1000, l.full, l.lost),
                      file=self.out or sys.stdout, flush=True)
            l.bytes = l.full = l.lost = 0
            l.wait = 0.0


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("listen", type=int)
    a.add_argument("host", type=int)
    for k, v in (("mbit", 2), ("ping", 80), ("loss", 1), ("jitter", 5), ("buffer", 250)):
        a.add_argument("--" + k, type=float, default=v)
    SlowLine(**vars(a.parse_args())).run()
