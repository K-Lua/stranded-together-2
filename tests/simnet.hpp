#pragma once
// A made-up internet in one process: loss, delay, jitter (so packets overtake each other), duplicates and narrow lines, on a clock of its own.
#include <algorithm>
#include <map>
#include <memory>
#include <queue>
#include <random>

#include "core/node.hpp"

namespace st2::sim {

struct Weather { double loss = 0, dup = 0; unsigned delay_ms = 0, jitter_ms = 0; };

class Net {
public:
    explicit Net(u32 seed) : rng(seed) {}
    struct Item { u64 at; u64 order; Addr from; Bytes data; };
    struct Later { bool operator()(const Item& a, const Item& b) const { return a.at != b.at ? a.at > b.at : a.order > b.order; } };
    std::map<Addr, std::priority_queue<Item, std::vector<Item>, Later>> boxes;
    std::map<Addr, Weather> special;   // for everything to or from this address
    std::map<Addr, bool> cut;
    Weather weather;
    std::mt19937 rng;
    static constexpr u64 kStart = 400'000'000;
    u64 now = kStart, order = 0, sent = 0, bytes = 0;
    std::map<Addr, u64> up;            // bytes sent per address
    // A line with a limited rate: what does not fit waits in the router, and what would wait longer than its buffer holds is thrown away.
    // Soft: others use it too, so losses set in gradually from half the buffer on.
    struct Line {
        double rate = 0, buffer_ms = 250;   // bytes per second
        bool soft = false;
        double free_ms = 0;
        u64 dropped = 0;
        bool Take(double& at, std::size_t n, double chance) {   // at: when it comes, then when it is through
            const double start = std::max(free_ms, at), wait = start - at;
            if (soft ? chance < (wait / buffer_ms - 0.5) * 2 : wait > buffer_ms) { ++dropped; return false; }
            at = free_ms = start + static_cast<double>(n + 28) * 1000 / rate;   // with the headers of IP and UDP
            return true;
        }
    };
    std::map<Addr, Line> lines, down;   // what an address sends, what it receives
    double U() { return std::uniform_real_distribution<double>(0, 1)(rng); }
    void Post(Addr from, Addr to, const u8* d, std::size_t n) {
        ++sent; bytes += n; up[from] += n;
        if (n > kMaxDatagram) { std::printf("FAILED: datagram of %zu bytes\n", n); std::exit(1); }
        if (cut[from] || cut[to]) return;
        Weather w = weather;
        if (auto it = special.find(from); it != special.end()) w = it->second;
        if (auto it = special.find(to); it != special.end()) w = it->second;
        double at = static_cast<double>(now);
        for (auto* l : {&lines, &down})
            if (auto it = l->find(l == &lines ? from : to); it != l->end() && !it->second.Take(at, n, it->second.soft ? U() : 0)) return;
        for (int copies = U() < w.dup ? 2 : 1; copies--;) {
            if (U() < w.loss) continue;
            boxes[to].push({static_cast<u64>(at) + w.delay_ms + static_cast<u64>(U() * w.jitter_ms), order++, from, Bytes(d, d + n)});
        }
    }
};

class Port : public Transport {
public:
    Port(Net& n, Addr a) : net(n), self(a) {}
    bool Send(Addr to, const u8* d, std::size_t n) override { net.Post(self, to, d, n); return true; }
    void Receive(const std::function<void(Addr, const u8*, std::size_t)>& sink) override {
        auto& q = net.boxes[self];
        while (!q.empty() && q.top().at <= net.now) { Net::Item i = q.top(); q.pop(); sink(i.from, i.data.data(), i.data.size()); }
    }
    Net& net;
    Addr self;
};

inline constexpr u8 kThing = 10, kBody = 11, kPose = 12;

struct Game {
    std::unique_ptr<Port> port;
    std::unique_ptr<Node> node;
    std::vector<Event> events;
    std::map<ObjKey, int> added, removed;
    bool frozen = false;
    u64 clock = 0;       // his PC's clock against the host's: hours before or after it
};

struct World {
    Net net;
    std::vector<Game> games;
    std::string secret = "ABCDEFGHJK";
    unsigned max_players;
    bool verbose = false;
    u64 step = 4;            // ms between two looks at the clock
    u64 give_place_ms = 1000;
    std::string game = "game-1";
    explicit World(unsigned n, u32 seed = 1, unsigned max = 0) : net(seed), max_players(max ? max : std::max(n, 2u)) {
        games.resize(n);
        for (unsigned i = 0; i < n; ++i) Start(i);
    }
    void Start(unsigned i, const std::string* code = nullptr, const char* build = "test-1", u64 token = 0) {
        NodeConfig c;
        c.host = i == 0;
        c.secret = code ? *code : secret;
        c.name = "P" + std::to_string(i);
        c.build = build;
        c.game = game;
        c.host_addr = 100;
        c.self_addr = 100 + i;
        c.token = token ? token : 7000 + i;
        c.max_players = max_players;
        c.give_place_ms = give_place_ms;
        Game& g = games[i];
        g = Game{};
        g.clock = i % 2 ? i * 5'000'000ull : 0 - i * 5'000'000ull;
        g.port = std::make_unique<Port>(net, 100 + i);
        g.node = std::make_unique<Node>(*g.port, c, [this](u8* p, std::size_t n) { while (n--) *p++ = static_cast<u8>(net.rng()); },
                                        [this, i](const std::string& s) { if (verbose) std::printf("%7llu [%u] %s\n", (unsigned long long)net.now, i, s.c_str()); });
        TypeInfo thing{"thing", 4, true, false, 50, 1, {}};
        TypeInfo body{"body", 2, true, true, 50, 10, {}};
        TypeInfo pose{"pose", 1, true, true, 33, 20, {}};
        g.node->replica().Register(kThing, thing);
        g.node->replica().Register(kBody, body);
        g.node->replica().Register(kPose, pose);
    }
    u64 Now(const Game& g) const { return net.now + g.clock; }
    Replica& R(unsigned i) { return games[i].node->replica(); }
    void Run(u64 ms, const std::function<void()>& each = {}) {
        for (const u64 end = net.now + ms; net.now < end; net.now += step) {
            for (Game& g : games) {
                if (!g.node || g.frozen) continue;
                g.node->Tick(Now(g));
                for (Event& e : g.node->TakeEvents()) g.events.push_back(std::move(e));
                for (const Change& c : g.node->replica().TakeChanges()) { if (c.added) ++g.added[c.key]; if (c.removed) ++g.removed[c.key]; }
            }
            if (each) each();
        }
    }
    bool Until(u64 ms, const std::function<bool()>& ok) {
        for (const u64 end = net.now + ms; net.now < end;) { Run(20); if (ok()) return true; }
        return false;
    }
    bool AllIn() {
        for (unsigned i = 1; i < games.size(); ++i) if (games[i].node && !R(i).baseline_done()) return false;
        return true;
    }
    // Every game holds the same objects of these types with the same bytes and the same owner.
    bool Same(std::string* why = nullptr) {
        for (unsigned i = 1; i < games.size(); ++i) {
            if (!games[i].node) continue;
            for (u8 t : {kTypePlayer, kThing, kBody, kPose}) {
                if (R(0).Count(t) != R(i).Count(t)) { if (why) *why = "count of type " + std::to_string(t) + " in game " + std::to_string(i) + ": " + std::to_string(R(i).Count(t)) + " of " + std::to_string(R(0).Count(t)); return false; }
                bool same = true;
                R(0).ForEach(t, [&](const Object& o) {
                    const Object* p = R(i).Find(o.key);
                    if (!p || p->owner != o.owner || p->epoch != o.epoch) { same = false; if (why) *why = "owner in game " + std::to_string(i); return; }
                    for (std::size_t f = 0; f < o.fields.size(); ++f) if (p->fields[f].data != o.fields[f].data && !(t == kTypePlayer && f == kPfPing)) { same = false; if (why) *why = "field " + std::to_string(f) + " of type " + std::to_string(t) + " in game " + std::to_string(i); }
                });
                if (!same) return false;
            }
        }
        return true;
    }
};

} // namespace st2::sim
