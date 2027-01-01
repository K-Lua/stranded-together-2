// The shared world over a bad network, from two to sixteen players. Every check is "the same in EVERY game", never "in the guest's".
#include <windows.h>
#include <psapi.h>

#include <cstring>
#include <string>
#include <utility>

#include "check.hpp"
#include "simnet.hpp"

using namespace st2;
using namespace st2::sim;

static const Weather kBad{0.08, 0.02, 40, 60};

static Bytes Rnd(World& w, std::size_t max) {
    Bytes b(w.net.rng() % (max + 1));
    for (u8& c : b) c = static_cast<u8>(w.net.rng());
    return b;
}
static void Settle(World& w, u64 ms = 20000) {
    std::string why;
    const bool ok = w.Until(ms, [&] { return w.Same(&why); });
    if (!ok) {
        std::printf("not the same: %s\n", why.c_str());
        for (u8 t : {kThing, kBody, kPose}) for (unsigned i = 0; i < w.games.size(); ++i) w.R(i).ForEach(t, [&](const Object& o) {
            for (unsigned j = 0; j < w.games.size(); ++j) {
                const Object* p = w.R(j).Find(o.key);
                bool eq = p && p->owner == o.owner && p->epoch == o.epoch;
                for (std::size_t f = 0; eq && f < o.fields.size(); ++f) eq = p->fields[f].data == o.fields[f].data;
                if (!eq) std::printf("  %016llx game %u owner %u epoch %u ver %u own %u remote %u | game %u %s owner %u epoch %u ver %u own %u remote %u\n", (unsigned long long)o.key, i, o.owner, o.epoch, o.ver, o.own_ver, o.remote_ver, j, p ? "has" : "lacks", p ? p->owner : 0, p ? p->epoch : 0, p ? p->ver : 0, p ? p->own_ver : 0, p ? p->remote_ver : 0);
            }
        });
        for (const PeerStatus& s : w.games[0].node->Status()) std::printf("  player %u state %u queued %zu lost %.2f rate %.0f gen\n", s.id, (unsigned)s.state, s.queued, s.link.loss, s.link.rate);
    }
    CHECK(ok);
}

static u32 Value(World& w, unsigned game, ObjKey k, unsigned f) {   // 0: not there
    const Object* o = w.R(game).Find(k);
    u32 v = 0;
    if (o && o->at(f).size() == 4) std::memcpy(&v, o->at(f).data(), 4);
    return v;
}
static void Spoil(World& w, unsigned game, ObjKey k) {   // a copy that is wrong for a reason nobody knows
    Object* o = const_cast<Object*>(w.R(game).Find(k));
    CHECK(o);
    o->remote_ver -= 1;
    o->fields[0].data = {1};
}

// Everybody writes, creates, removes and hands over at random for a while; then all copies must be equal.
static void Chaos(unsigned n, unsigned things, u64 ms, const Weather& weather, u32 seed) {
    World w(n, seed);
    w.net.weather = weather;
    for (unsigned k = 0; k < things; ++k) {
        const ObjKey key = MakeKey(kThing, k + 1);
        CHECK(w.R(0).Create(key));
        for (unsigned f = 0; f < 4; ++f) w.R(0).Set(key, f, Rnd(w, 40));
    }
    CHECK(w.Until(30000, [&] { return w.AllIn(); }));
    std::vector<u32> made(n, 1);
    u64 writes = 0;
    w.Run(ms, [&] {
        for (unsigned i = 0; i < n; ++i) {
            Replica& r = w.R(i);
            const PlayerId me = w.games[i].node->self();
            const ObjKey pose = MakeKey(kPose, MadeId(me, 0));
            r.Create(pose);
            r.Set(pose, 0, Rnd(w, 300));
            if (w.net.rng() % 10 == 0) {  // something of its own
                const ObjKey k = MakeKey(kThing, MadeId(me, made[i]++));
                CHECK(r.Create(k));
                r.Set(k, 1, Rnd(w, 100));
            }
            if (w.net.rng() % 20 == 0) {  // ends something of its own, or makes it anew
                const ObjKey k = MakeKey(kThing, MadeId(me, w.net.rng() % made[i]));
                if (!r.Remove(k) && r.Create(k)) r.Set(k, 2, Rnd(w, 60));
            }
            // Writes to whatever it owns; Set refuses the rest.
            const ObjKey k = MakeKey(kThing, w.net.rng() % things + 1);
            if (r.Set(k, w.net.rng() % 4, Rnd(w, 60))) ++writes;
        }
        if (w.net.rng() % 5 == 0) w.R(0).SetOwner(MakeKey(kThing, w.net.rng() % things + 1), static_cast<PlayerId>(w.net.rng() % n));
        if (w.net.rng() % 20 == 0) w.R(0).SetOwner(MakeKey(kThing, MadeId(static_cast<PlayerId>(w.net.rng() % n), w.net.rng() % 200)), static_cast<PlayerId>(w.net.rng() % n));
        if (w.net.rng() % 40 == 0) w.R(0).Remove(MakeKey(kThing, MadeId(static_cast<PlayerId>(w.net.rng() % n), w.net.rng() % 200)));
    });
    CHECK(writes > 100);
    Settle(w);
    // ... and the host knows it (the confirmations arrive a moment later), without a single repair.
    // The player list is left out: it carries everybody's ping, which never stops changing.
    const bool told = w.Until(3000, [&] {
        for (const PeerStatus& s : w.games[0].node->Status()) for (auto& [t, h] : s.health) if (h.behind && t != kTypePlayer) return false;
        return true;
    });
    if (!told) for (const PeerStatus& s : w.games[0].node->Status()) for (auto& [t, h] : s.health) if (h.behind) std::printf("player %u type %u: %u of %u behind\n", s.id, t, h.behind, h.objects);
    CHECK(told);
    w.Run(6000);
    for (const PeerStatus& s : w.games[0].node->Status()) for (auto& [t, h] : s.health) CHECK_EQ(h.heals, 0u);
    std::printf("%u players: %llu packets, %.0f KB/s up from the host\n", n, (unsigned long long)w.net.sent, static_cast<double>(w.net.up[100]) / static_cast<double>(w.net.now - Net::kStart));
}

static void TestLink() {
    World w(2);
    CHECK(w.Until(3000, [&] { return w.AllIn(); }));
    CHECK_EQ(w.games[1].node->self(), 1);
    CHECK(w.games[1].node->PlayerName(0) == "P0" && w.games[1].node->PlayerName(1) == "P1");
    w.net.weather = kBad;
    w.Run(5000);
    const PeerStatus s = w.games[0].node->Status()[0];
    CHECK(s.link.rtt_ms > 70 && s.link.rtt_ms < 220);
    CHECK_EQ(s.link.bad_tag, 0u);
}

static void TestLate() {
    World w(8, 3);
    for (unsigned i = 2; i < 8; ++i) w.games[i].node.reset();
    w.net.weather = kBad;
    for (unsigned k = 0; k < 5000; ++k) { const ObjKey key = MakeKey(kThing, k + 1); w.R(0).Create(key); w.R(0).Set(key, 0, Rnd(w, 60)); }
    CHECK(w.Until(60000, [&] { return w.AllIn(); }));
    // The others come one by one while things change and vanish.
    for (unsigned i = 2; i < 8; ++i) {
        w.Start(i);
        w.Run(1500, [&] {
            const ObjKey k = MakeKey(kThing, w.net.rng() % 5000 + 1);
            if (w.net.rng() % 8 == 0) w.R(0).Remove(k); else w.R(0).Set(k, 1, Rnd(w, 30));
        });
    }
    CHECK(w.Until(60000, [&] { return w.AllIn(); }));
    Settle(w);
    CHECK_EQ(w.games[0].node->Players().size(), 8u);
    for (unsigned i = 0; i < 8; ++i) CHECK(w.games[i].node->Players() == w.games[0].node->Players());
}

static void TestOwner() {
    World w(8, 5);
    w.net.weather = kBad;
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    const ObjKey k = MakeKey(kThing, 1);
    w.R(0).Create(k);
    // Handed round quickly: each owner writes as soon as it sees itself as owner; no write of a former owner may survive.
    for (unsigned round = 0; round < 40; ++round) {
        const PlayerId to = static_cast<PlayerId>(w.net.rng() % 8);
        w.R(0).SetOwner(k, to);
        w.Run(w.net.rng() % 200, [&] { for (unsigned i = 0; i < 8; ++i) { const u32 v = w.net.rng(); w.R(i).Set(k, 0, &v, 4); } });
    }
    Settle(w);
    unsigned mine = 0;
    for (unsigned i = 0; i < 8; ++i) mine += w.R(i).Mine(k);
    CHECK_EQ(mine, 1u);
    // A guest may not write, make or give away what is not its own.
    CHECK(!w.R(3).Create(MakeKey(kThing, 77)));
    CHECK(!w.R(3).SetOwner(k, 3));
}

static void TestDrop() {
    World w(8, 6);
    w.net.weather = kBad;
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    const PlayerId me = w.games[4].node->self();
    const ObjKey mine = MakeKey(kThing, MadeId(me, 1)), lent = MakeKey(kThing, 9);
    w.R(4).Create(mine);
    w.R(0).Create(lent);
    w.R(0).SetOwner(lent, me);
    Settle(w);
    w.net.cut[104] = true;
    w.Run(6000);
    const u32 v = 12345;
    CHECK(w.R(4).Set(mine, 0, &v, 4));   // it plays on
    CHECK(w.R(4).Set(lent, 0, &v, 4));
    w.Run(9000);
    for (const PeerStatus& s : w.games[0].node->Status()) CHECK((s.state == PlayerState::away) == (s.id == me));
    w.R(0).Remove(MakeKey(kThing, 1234));
    w.net.cut[104] = false;
    CHECK(w.Until(20000, [&] { return w.R(4).baseline_done() && w.games[4].node->state() == Node::State::up; }));
    CHECK_EQ(w.games[4].node->self(), me);  // its place was kept
    Settle(w);
    // What it did while the line was down is in every game.
    for (unsigned i = 0; i < 8; ++i) for (ObjKey k : {mine, lent}) { const Object* o = w.R(i).Find(k); CHECK(o && o->at(0).size() == 4 && std::memcmp(o->at(0).data(), &v, 4) == 0); }
}

static void TestRestart() {  // a guest's game crashes and is started again
    World w(5, 7);
    w.net.weather = kBad;
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    const PlayerId me = w.games[2].node->self();
    for (unsigned k = 1; k < 300; ++k) w.R(0).Create(MakeKey(kThing, k));
    // It has written to what it was given and to something of its own: both are news to the game that starts again.
    const ObjKey lent = MakeKey(kThing, 5), own = MakeKey(kThing, MadeId(me, 1));
    const u32 before = 11, after = 22;
    w.R(0).Set(lent, 0, &before, 4);
    w.R(0).Set(lent, 1, &before, 4);
    w.R(0).SetOwner(lent, me);
    Settle(w);
    CHECK(w.R(2).Set(lent, 1, &after, 4) && w.R(2).Create(own) && w.R(2).Set(own, 0, &after, 4));
    Settle(w);
    w.Start(2);
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    CHECK_EQ(w.games[2].node->self(), me);
    Settle(w);
    CHECK(w.R(2).Mine(lent) && w.R(2).Mine(own));
    for (unsigned i = 0; i < 5; ++i) {
        CHECK_EQ(Value(w, i, lent, 0), before);
        CHECK_EQ(Value(w, i, lent, 1), after);
        CHECK_EQ(Value(w, i, own, 0), after);
    }
    CHECK_EQ(w.games[0].node->Players().size(), 5u);
}

static void TestHostRestart() {
    World w(6, 8);
    w.net.weather = kBad;
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    for (unsigned k = 1; k < 200; ++k) w.R(0).Create(MakeKey(kThing, k));
    for (unsigned i = 1; i < 6; ++i) w.R(i).Create(MakeKey(kBody, MadeId(w.games[i].node->self(), 1)));
    Settle(w);
    w.Start(0);
    for (unsigned k = 100; k < 250; ++k) w.R(0).Create(MakeKey(kThing, k));
    CHECK(w.Until(6000, [&] { for (unsigned i = 1; i < 6; ++i) if (w.games[i].node->generation() < 2) return false; return true; }));
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    Settle(w);
    CHECK_EQ(w.R(3).Count(kThing), 150u);  // nothing of the old session is left
    CHECK_EQ(w.games[0].node->Players().size(), 6u);
}

static void TestLeave() {
    World w(8, 9);
    w.net.weather = kBad;
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    const PlayerId me = w.games[5].node->self();
    w.R(5).Create(MakeKey(kBody, MadeId(me, 1)));
    w.R(5).Create(MakeKey(kThing, MadeId(me, 1)));
    Settle(w);
    w.games[5].node->Close(w.Now(w.games[5]));
    w.games[5].node.reset();
    CHECK(w.Until(15000, [&] { return w.games[0].node->Players().size() == 7; }));
    Settle(w);
    CHECK_EQ(w.R(1).Count(kBody), 0u);                                      // his body went with him
    CHECK(w.R(1).Find(MakeKey(kThing, MadeId(me, 1)))->owner == kHost);     // his things did not
    w.Start(5);
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    Settle(w);
}

// What a feature does with a player's own object: it makes it once, when the session is up, and from then on only writes to it.
struct Body {
    World& w;
    unsigned game;
    ObjKey key = 0;
    u32 n = 0;
    void Step() {
        Node& g = *w.games[game].node;
        if (g.state() != Node::State::up) return;
        if (!key) { key = MakeKey(kBody, MadeId(g.self(), 0)); g.replica().Create(key); }
        ++n;
        g.replica().Set(key, 0, &n, 4);
    }
};
// The session is full, one goes, and another takes his place at once, while some still hold the body of the one who left (or have not
// said that they know of its end). Every game must get the newcomer's body.
enum class Going { away, goodbye, banned };
static void Place(Going how, const Weather& all, const Weather& his, u64 gap, bool deaf, bool two, u32 seed) {
    World w(10, seed, 8);
    w.games[8].node.reset();
    w.games[9].node.reset();
    w.net.weather = all;
    w.net.special[108] = w.net.special[109] = his;
    CHECK(w.Until(30000, [&] { return w.AllIn(); }));
    for (unsigned i = 0; i < 8; ++i) { Body b{w, i, 0, 1000 * (i + 1)}; b.Step(); }
    Settle(w);
    const PlayerId place = w.games[5].node->self();
    if (how == Going::away) { w.games[5].node.reset(); w.Run(12000); }
    if (deaf) { w.net.cut[107] = true; w.Run(50); }
    Body old{w, 5, MakeKey(kBody, MadeId(place, 0)), 6000};
    if (how == Going::goodbye) { w.games[5].node->Close(w.Now(w.games[5])); w.games[5].node.reset(); }
    if (how == Going::banned) {   // he does not know it yet: what he still says is on its way for a second
        w.net.special[105] = {0, 0, 500, 500};
        w.Run(1500, [&] { old.Step(); });
        CHECK(w.games[0].node->Kick(place, true, w.net.now));
    }
    auto run = [&](u64 ms, Body* b) { w.Run(ms, [&] { if (how == Going::banned) old.Step(); if (b) b->Step(); }); };
    run(gap, nullptr);
    Body first{w, 8}, second{w, 9};
    w.Start(8);
    if (two) {
        for (int i = 0; i < 400 && w.games[8].node->state() != Node::State::up; ++i) run(20, &first);
        run(100, &first);
        CHECK_EQ(w.games[8].node->self(), place);
        w.games[8].node->Close(w.Now(w.games[8]));
        w.games[8].node.reset();
        w.Start(9);
    }
    Body& b = two ? second : first;
    run(4000, &b);
    w.net.cut[107] = false;
    run(8000, &b);
    if (how == Going::banned) w.games[5].node.reset();
    CHECK_EQ(w.games[b.game].node->self(), place);
    Settle(w);
    for (unsigned i = 0; i < 10; ++i) {
        if (!w.games[i].node) continue;
        CHECK_EQ(Value(w, i, b.key, 0), b.n);
        CHECK_EQ(w.R(i).Count(kBody), 8u);
        if (i) CHECK_EQ(w.games[i].node->generation(), 1u);
    }
}
static void TestPlace() {
    for (u32 seed = 1; seed <= 6; ++seed) {
        Place(Going::away, {0.01, 0, 40, 10}, {0.01, 0, 40, 5}, 0, false, false, seed);
        Place(Going::away, {0.03, 0, 90, 10}, {0.03, 0, 20, 5}, 0, false, false, 10 + seed);
        Place(Going::away, {0.01, 0, 40, 10}, {0, 0, 10, 0}, 0, true, true, 20 + seed);
        Place(Going::goodbye, {0.01, 0, 30, 10}, {0.01, 0, 30, 5}, 1000, true, false, 30 + seed);
        Place(Going::goodbye, {0.01, 0, 30, 10}, {0, 0, 10, 0}, 0, true, true, 40 + seed);
        Place(Going::banned, {0.01, 0, 30, 10}, {0, 0, 10, 0}, 0, false, false, 50 + seed);
        Place(Going::banned, {0.01, 0, 30, 10}, {0, 0, 10, 0}, 0, true, true, 60 + seed);
    }
}

// Ten players for eight places: they crash, start again, say goodbye, lose the line for a while, and whoever is waiting takes a free
// place. Whoever is in at the end has his body in every game.
static void Churn(u32 seed) {
    World w(10, seed, 8);
    w.net.weather = {seed % 3 * 0.03, seed % 2 * 0.02, 10 + seed % 4 * 30, seed % 5 * 10};
    std::vector<Body> bodies;
    for (unsigned i = 0; i < 10; ++i) bodies.push_back({w, i});
    const auto fresh = [&](unsigned i) { bodies[i].key = 0; w.Start(i); };
    std::map<unsigned, u64> cut;   // until when
    const auto step = [&] {
        for (unsigned i = 0; i < 10; ++i) {
            if (!w.games[i].node) continue;
            Node& g = *w.games[i].node;
            if (bodies[i].key && g.self() != MadeBy(bodies[i].key)) bodies[i].key = 0;   // another number: SessionStart makes another one
            bodies[i].Step();
        }
        for (auto& [i, until] : cut) if (w.net.now >= until) w.net.cut[100 + i] = false;
    };
    for (int round = 0; round < 25; ++round) {
        const unsigned i = 1 + w.net.rng() % 9;
        switch (w.net.rng() % 4) {
        case 0: fresh(i); break;
        case 1: if (w.games[i].node) w.games[i].node->Close(w.Now(w.games[i])); w.games[i].node.reset(); break;
        case 2: cut[i] = w.net.now + 1000 + w.net.rng() % 14000; w.net.cut[100 + i] = true; break;
        default: if (!w.games[i].node) fresh(i);
        }
        w.R(0).Create(MakeKey(kThing, round + 1));
        w.R(0).SetOwner(MakeKey(kThing, w.net.rng() % (round + 1) + 1), static_cast<PlayerId>(w.net.rng() % 8));
        w.Run(w.net.rng() % 3000, step);
    }
    w.net.cut.clear();
    cut.clear();
    w.Run(16000, step);
    for (unsigned i = 1; i < 10; ++i) if (w.games[i].node && w.games[i].node->state() != Node::State::up) w.games[i].node.reset();
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    // The host may still keep a place for somebody who is gone, and what he owned with it.
    Settle(w);
    for (const Body& b : bodies) if (w.games[b.game].node) for (unsigned i = 0; i < 10; ++i) if (w.games[i].node) CHECK_EQ(Value(w, i, b.key, 0), b.n);
}

static void TestAgain() {
    // The host lends out what a guest made, gives it back and removes it: what the guest wrote before he knew must not bring it back,
    // though he tells it in a new way since he got it back. What he makes anew under the same key must come to everybody.
    for (u32 seed = 1; seed <= 20; ++seed) {
        World w(5, 100 + seed);
        w.net.weather = {0.02, 0, 40, 20};
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        const ObjKey k = MakeKey(kThing, MadeId(w.games[1].node->self(), 1));
        u32 n = 0;
        auto write = [&] { ++n; w.R(1).Set(k, 0, &n, 4); };
        w.R(1).Create(k);
        w.Run(500, write);
        w.R(0).SetOwner(k, w.games[2].node->self());
        w.Run(500, write);
        w.net.cut[104] = true;       // he keeps the ended object on the host's list
        w.R(0).SetOwner(k, w.games[1].node->self());
        w.Run(40 + seed * 6, write);
        CHECK(w.R(0).Remove(k));
        w.Run(1500, write);
        for (unsigned i = 0; i < 4; ++i) CHECK(!w.R(i).Find(k));
        CHECK(w.R(1).Create(k));
        w.Run(1500, write);
        for (unsigned i = 0; i < 4; ++i) CHECK(w.R(i).Find(k));
        w.net.cut[104] = false;
        Settle(w);
        CHECK_EQ(Value(w, 4, k, 0), n);
    }
    // A guest ends something of its own and makes it anew, sooner or later after that.
    for (u32 seed = 1; seed <= 20; ++seed) {
        World w(4, 200 + seed);
        w.net.weather = {0.05, 0.02, 30, 30};
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        const ObjKey k = MakeKey(kThing, MadeId(w.games[1].node->self(), 1));
        for (u32 n = 1; n <= 30; ++n) {
            CHECK(w.R(1).Create(k));
            CHECK(w.R(1).Set(k, n % 4, &n, 4));
            w.Run(w.net.rng() % 200);
            CHECK(w.R(1).Remove(k));
            w.Run(w.net.rng() % 3 ? w.net.rng() % 200 : 0);
        }
        const u32 last = 99;
        CHECK(w.R(1).Create(k));
        CHECK(w.R(1).Set(k, 2, &last, 4));
        Settle(w);
        for (unsigned i = 0; i < 4; ++i) { CHECK_EQ(Value(w, i, k, 2), last); CHECK(w.R(i).Find(k)->at(1).empty()); }
    }
}

static void TestEnded() {
    {   // Of what is gone the host keeps nothing.
        World w(8, 17);
        w.net.weather = {0.01, 0, 25, 10};
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        u64 made = 0;
        w.Run(20000, [&] {
            if (w.net.now % 40 >= 4) return;
            w.R(0).Create(MakeKey(kThing, ++made));
            if (made > 20) w.R(0).Remove(MakeKey(kThing, made - 20));
        });
        w.Run(3000);
        CHECK(made > 400);
        for (unsigned i = 1; i < 8; ++i) CHECK_EQ(w.R(0).Records(w.games[i].node->self()), 20u + 8u);   // things and players
    }
    {   // A guest's line is renewed before the host missed him, with the end of something still owed to him.
        World w(4, 18);
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        for (unsigned k = 1; k < 20; ++k) w.R(0).Create(MakeKey(kThing, k));
        Settle(w);
        w.games[3].node.reset();
        w.R(0).Remove(MakeKey(kThing, 7));
        w.Run(1000);
        w.Start(3);
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        w.Run(3000);
        Spoil(w, 1, MakeKey(kThing, 9));
        Settle(w);
        CHECK_EQ(w.games[0].node->Status()[0].health.at(kThing).heals, 1u);
    }
    {   // One guest hears nothing: the copies of the others are checked all the same.
        World w(4, 19);
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        for (unsigned k = 1; k < 20; ++k) w.R(0).Create(MakeKey(kThing, k));
        Settle(w);
        w.net.cut[103] = true;
        w.R(0).Remove(MakeKey(kThing, 7));
        w.Run(1000);
        Spoil(w, 1, MakeKey(kThing, 9));
        w.Run(7000);
        CHECK(w.R(1).Find(MakeKey(kThing, 9))->at(0).empty());
        CHECK_EQ(w.games[0].node->Status()[0].health.at(kThing).heals, 1u);
        w.net.cut[103] = false;
        Settle(w);
    }
}

static void TestBulk() {  // the host's save to seven guests at once, while poses keep coming
    World w(8, 10);
    w.net.weather = {0.02, 0, 30, 20};
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    Bytes save(3409814);
    for (std::size_t i = 0; i < save.size(); ++i) save[i] = static_cast<u8>(w.net.rng());
    for (PlayerId i = 1; i < 8; ++i) CHECK(w.games[0].node->Send(i, 100, save, Chan::bulk));
    CHECK(w.games[0].node->BulkLeft(1) >= save.size() && w.games[0].node->BulkLeft(7) >= save.size());
    const u64 t0 = w.net.now;
    u64 fresh = 0, worst = 0, last = w.net.now;
    CHECK(w.Until(60000, [&] {
        const ObjKey k = MakeKey(kPose, MadeId(0, 0));
        w.R(0).Create(k);
        const Object* o = w.R(7).Find(k);
        if (o && o->at(0).size() == 8) { u64 v; std::memcpy(&v, o->at(0).data(), 8); if (v != fresh) { fresh = v; worst = std::max(worst, w.net.now - last); last = w.net.now; } }
        w.R(0).Set(k, 0, &w.net.now, 8);
        for (unsigned i = 1; i < 8; ++i) if (w.games[i].events.empty()) return false;
        return true;
    }));
    for (unsigned i = 1; i < 8; ++i) CHECK(w.games[i].events[0].data == save);
    std::printf("3.4 MB to 7 guests in %.1f s, longest gap between poses %llu ms\n", static_cast<double>(w.net.now - t0) / 1000, (unsigned long long)worst);
    CHECK(worst < 700);
}

// Eight players, and the host's line takes less than they would like to send: 64 poses, things that change all the time, then the save for
// everybody on top. Things get rarer, but nobody is dropped, messages and states stay fresh, and in the end all is the same.
static void Narrow(double mbit, double save_mb, double buffer_ms, bool soft, u64 fresh, u64 within, unsigned takers = 7) {   // within: seconds for the save, to so many
    World w(8, 20);
    w.net.weather = {0.005, 0, 25, 5};
    w.net.lines[100].rate = mbit * 1e6 / 8;
    w.net.lines[100].buffer_ms = buffer_ms;
    w.net.lines[100].soft = soft;
    for (unsigned k = 1; k <= 300; ++k) { w.R(0).Create(MakeKey(kThing, k)); w.R(0).Set(MakeKey(kThing, k), 0, Rnd(w, 60)); }
    CHECK(w.Until(30000, [&] { return w.AllIn(); }));
    std::vector<u64> state, waits, message;    // how old every pose is at every moment (for who waits for a save: `waits`), and a message when it came
    const auto phase = [&](u64 ms, const std::function<bool()>& done) {
        state.clear();
        waits.clear();
        message.clear();
        const u64 up = w.net.up[100], t0 = w.net.now, lost = w.net.lines[100].dropped, sent = w.net.sent;
        for (Game& g : w.games) g.events.erase(std::remove_if(g.events.begin(), g.events.end(), [](const Event& e) { return e.id == 60; }), g.events.end());
        while (w.net.now < t0 + ms && !(done && done())) w.Run(100, [&] {
            for (unsigned i = 0; i < 8; ++i) {
                Replica& r = w.R(i);
                const ObjKey k = MakeKey(kPose, MadeId(w.games[i].node->self(), 0));
                r.Create(k);
                Bytes b(250, static_cast<u8>(w.net.rng()));
                std::memcpy(b.data(), &w.net.now, 8);
                r.Set(k, 0, b);
                if (w.net.now % 500 < 4) { Bytes m(8); std::memcpy(m.data(), &w.net.now, 8); w.games[i].node->Send(kEverybody, 60, m); }
                for (Event& e : w.games[i].events) if (e.id == 60 && e.data.size() == 8) { u64 v; std::memcpy(&v, e.data.data(), 8); message.push_back(w.net.now - v); e.data.clear(); }
                r.ForEach(kPose, [&](const Object& o) {
                    if (o.owner == r.self() || o.at(0).size() < 8) return;
                    u64 v;
                    std::memcpy(&v, o.at(0).data(), 8);
                    (done && i && r.self() <= takers ? waits : state).push_back(w.net.now - v);
                });
            }
            for (int n = 0; n < 3; ++n) w.R(0).Set(MakeKey(kThing, w.net.rng() % 300 + 1), 1, Rnd(w, 60));
        });
        std::sort(state.begin(), state.end());
        std::sort(waits.begin(), waits.end());
        std::sort(message.begin(), message.end());
        CHECK(!state.empty() && !message.empty());
        const auto at = [](const std::vector<u64>& v, double q) { return static_cast<unsigned long long>(v[static_cast<std::size_t>(static_cast<double>(v.size() - 1) * q)]); };
        std::printf("%.0f Mbit/s: %.1f s, %.0f KB/s sent, %llu of %llu packets thrown away; poses %llu ms old, 99 %% below %llu, worst %llu; messages %llu ms, worst %llu\n", mbit,
                    static_cast<double>(w.net.now - t0) / 1000, static_cast<double>(w.net.up[100] - up) / static_cast<double>(w.net.now - t0),
                    (unsigned long long)(w.net.lines[100].dropped - lost), (unsigned long long)(w.net.sent - sent), at(state, 0.5), at(state, 0.99), at(state, 1), at(message, 0.5), at(message, 1));
        CHECK(at(state, 0.99) < fresh && at(state, 1) < 3000 && at(message, 1) < 3000);
        if (waits.empty()) return;
        std::printf("    who waits for the save: poses %llu ms old, 99 %% below %llu, worst %llu\n", at(waits, 0.5), at(waits, 0.99), at(waits, 1));
        CHECK(at(waits, 0.99) < fresh * 2 && at(waits, 1) < 3000);
    };
    phase(30000, {});
    const Bytes save(static_cast<std::size_t>(save_mb * 1e6), 7);
    for (PlayerId i = 1; i <= takers; ++i) CHECK(w.games[0].node->Send(i, 100, save, Chan::bulk));
    phase(within * 1000, [&] {
        for (PlayerId i = 1; i <= takers; ++i) if (w.games[0].node->BulkLeft(i)) return false;
        return true;
    });
    for (PlayerId i = 1; i < 8; ++i) CHECK_EQ(w.games[0].node->BulkLeft(i), 0u);
    Settle(w);
    for (unsigned i = 1; i < 8; ++i) CHECK_EQ(w.games[i].node->generation(), 1u);
}
static void TestNarrow() {
    Narrow(2, 1, 250, false, 700, 60);
    Narrow(5, 2.7, 250, false, 400, 60);
    // One guest comes back, the others play on: half of the line is his save's, not a fourteenth.
    Narrow(2, 2.7, 250, false, 700, 45, 1);
}
// A router that keeps little: what is too much is lost at once, and every player's packets must bear the same share of that.
static void TestShallow() {
    Narrow(1, 0.3, 50, false, 1000, 80);
    Narrow(2, 0.5, 20, true, 700, 60);
    Narrow(5, 1, 50, true, 400, 60);
}

// Lines that lose or delay packets however little is sent. Sending less does not help there, so the save must not take minutes, and
// everything else must stay fresh meanwhile.
struct Way {
    const char* name;
    Weather weather;
    u64 quiet_ms = 0;        // hardly anything is sent for so long before
    unsigned longer_ms = 0;  // the way becomes so much longer before the save
    u64 stands_ms = 0;       // the host's game stands still in the middle of it
    double mbit = 0;         // the host's upload; 0 = plenty
    u64 within = 15, fresh = 400;
};
static void Carry(unsigned n, const Way& way) {
    World w(n, 21);
    w.net.weather = way.weather;
    if (way.mbit > 0) { w.net.lines[100].rate = way.mbit * 1e6 / 8; w.net.lines[100].buffer_ms = 20; }
    CHECK(w.Until(30000, [&] { return w.AllIn(); }));
    const ObjKey k = MakeKey(kPose, MadeId(0, 0));
    w.R(0).Create(k);
    std::vector<u64> age;
    const auto play = [&] {
        for (int i = 0; i < 40; ++i) { const ObjKey t = MakeKey(kThing, i + 1); w.R(0).Create(t); w.R(0).Set(t, 0, Rnd(w, 60)); }
        w.R(0).Set(k, 0, &w.net.now, 8);
        const Object* o = w.R(1).Find(k);
        if (o && o->at(0).size() == 8) { u64 v; std::memcpy(&v, o->at(0).data(), 8); age.push_back(w.net.now - v); }
    };
    if (way.quiet_ms) w.Run(way.quiet_ms); else w.Run(20000, play);
    w.net.weather.delay_ms += way.longer_ms;
    const Bytes save(2700000, 7);
    CHECK(w.games[0].node->Send(1, 100, save, Chan::bulk));
    const u64 t0 = w.net.now;
    if (way.stands_ms) {
        w.Run(2000, play);
        w.games[0].frozen = true;
        w.Run(way.stands_ms);
        w.games[0].frozen = false;
    }
    while (w.games[0].node->BulkLeft(1) && w.net.now < t0 + 60000) w.Run(100, play);
    std::sort(age.begin(), age.end());
    std::printf("%u players, %s: 2.7 MB in %.1f s, 99 %% of poses below %llu ms\n", n, way.name, static_cast<double>(w.net.now - t0) / 1000, (unsigned long long)age[age.size() * 99 / 100]);
    CHECK(w.net.now < t0 + way.within * 1000);
    CHECK(age[age.size() * 99 / 100] < way.fresh);
    Settle(w);
    for (unsigned i = 1; i < n; ++i) CHECK_EQ(w.games[i].node->generation(), 1u);
}
static void TestLossy() {
    for (const unsigned n : {2u, 8u}) {
        Carry(n, {"14 % lost", {0.14, 0, 25, 5}});
        Carry(n, {"14 % lost, after a quiet minute", {0.14, 0, 25, 5}, 60000});
        Carry(n, {"2 % lost, jitter", {0.02, 0, 25, 60}});
        Carry(n, {"a longer way", {0.005, 0, 25, 5}, 0, 60});
        Carry(n, {"100 ms jitter", {0.005, 0, 25, 100}});
        Carry(n, {"250 ms jitter", {0.005, 0, 25, 250}, 0, 0, 0, 0, 60, 1000});
    }
    Carry(2, {"2 Mbit/s, the host stands still", {0.005, 0, 25, 5}, 0, 0, 3000, 2, 30, 400});
}
// A guest who comes while another one's poor Wi-Fi is being looked into does not wait for that.
static void TestBeside() {
    std::vector<u64> took;
    for (u64 at = 0; at < 24; ++at) {
        World w(4, 30 + static_cast<u32>(at));
        w.net.weather = {0.005, 0, 25, 5};
        w.net.special[101] = {0.14, 0, 25, 5};
        w.games[3].node.reset();
        for (unsigned k = 0; k < 1500; ++k) { w.R(0).Create(MakeKey(kThing, k + 1)); w.R(0).Set(MakeKey(kThing, k + 1), 0, Bytes(150, 1)); }
        w.Run(1500 + at * 250, [&] { for (int i = 0; i < 3; ++i) w.R(0).Set(MakeKey(kThing, w.net.rng() % 1500 + 1), 1, Rnd(w, 60)); });
        w.Start(3);
        const u64 t0 = w.net.now;
        CHECK(w.Until(20000, [&] { return w.R(3).baseline_done(); }));
        took.push_back(w.net.now - t0);
    }
    std::sort(took.begin(), took.end());
    std::printf("a guest beside one with poor Wi-Fi has the world in %.1f s, %.1f s at worst\n", static_cast<double>(took[took.size() / 2]) / 1000, static_cast<double>(took.back()) / 1000);
    CHECK(took.back() < 2500);
    // A save to all while most guests have a narrow download of their own: the others do not wait for them.
    for (const auto [guests, narrow] : {std::pair{3u, 2u}, std::pair{7u, 4u}}) for (const double buffer : {50., 1000.}) {
        World w(guests + 1, 60);
        w.net.weather = {0.005, 0, 25, 5};
        for (unsigned i = 1; i <= narrow; ++i) { w.net.down[100 + i].rate = 2e6 / 8; w.net.down[100 + i].buffer_ms = buffer; }
        for (unsigned k = 1; k <= 300; ++k) w.R(0).Create(MakeKey(kThing, k));
        const auto busy = [&] { for (int n = 0; n < 3; ++n) w.R(0).Set(MakeKey(kThing, w.net.rng() % 300 + 1), 1, Rnd(w, 60)); };
        w.Run(15000, busy);
        CHECK(w.AllIn());
        for (PlayerId i = 1; i <= guests; ++i) CHECK(w.games[0].node->Send(i, 100, Bytes(2700000, 7), Chan::bulk));
        const u64 t0 = w.net.now;
        const auto left = [&] { std::size_t n = 0; for (unsigned i = narrow + 1; i <= guests; ++i) n += w.games[0].node->BulkLeft(w.games[i].node->self()); return n; };
        while (left() && w.net.now < t0 + 60000) w.Run(100, busy);
        std::printf("%u of %u guests at 2 Mbit/s, buffer %.0f ms: the others have a save in %.1f s\n", narrow, guests, buffer, static_cast<double>(w.net.now - t0) / 1000);
        CHECK(w.net.now - t0 < 5000);
    }
}

// A feature that knew a thing must hear that it is gone, also when it was made again and removed again before it asked.
static void TestChanges() {
    World w(2, 22);
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    Replica& r = w.R(1);
    const ObjKey k = MakeKey(kThing, MadeId(r.self(), 5)), brief = MakeKey(kThing, MadeId(r.self(), 6));
    r.Create(k);
    w.Run(500);
    const auto step = [&](ObjKey key, bool there) {   // the host's game stands still: nobody takes the changes
        if (there) r.Create(key); else r.Remove(key);
        for (const u64 end = w.net.now + 500; w.net.now < end; w.net.now += 4) for (Game& g : w.games) g.node->Tick(w.Now(g));
        CHECK_EQ(w.R(0).Find(key) != nullptr, there);
    };
    for (const bool there : {false, true, false}) step(k, there);
    for (const bool there : {true, false}) step(brief, there);
    unsigned gone = 0;
    for (const Change& c : w.R(0).TakeChanges()) {
        CHECK(c.key != brief);
        if (c.key == k) { ++gone; CHECK(c.removed && !c.added); }
    }
    CHECK_EQ(gone, 1u);
    // The same when it is ended and made anew in one go, so that the host never hears of the end between the two.
    step(k, true);
    w.R(0).TakeChanges();
    r.Remove(k);
    step(k, true);
    step(k, false);
    const auto told = w.R(0).TakeChanges();
    CHECK(told.size() == 1 && told[0].key == k && told[0].removed && !told[0].added);
}

static void TestCode() {
    World w(3, 11);
    const std::string wrong = "WRONGCODE0";
    w.Start(1, &wrong);
    w.Start(2, nullptr, "test-2");
    w.Run(5000);
    CHECK(w.games[1].node->state() == Node::State::rejected && w.games[1].node->reject_reason() == RejectReason::bad_code);
    CHECK(w.games[2].node->state() == Node::State::rejected && w.games[2].node->reject_reason() == RejectReason::version);
    CHECK(w.games[1].node->host_build().empty() && w.games[2].node->host_build() == "test-1");
    CHECK_EQ(w.games[0].node->Players().size(), 1u);
    // Another version of the game is its own reason: other data, perhaps another kind of save.
    w.game = "game-2";
    w.Start(2);
    w.Run(1000);
    CHECK(w.games[2].node->state() == Node::State::rejected && w.games[2].node->reject_reason() == RejectReason::game);
    CHECK(w.games[2].node->host_game() == "game-1" && w.games[2].node->host_build().empty());
    w.Start(2, nullptr, "test-2");
    w.Run(1000);
    CHECK(w.games[2].node->reject_reason() == RejectReason::version);     // both differ: the mod's comes first
    // Banned means banned.
    World v(3, 12);
    CHECK(v.Until(5000, [&] { return v.AllIn(); }));
    v.games[0].node->Kick(v.games[2].node->self(), true, v.net.now);
    v.Run(15000);
    CHECK(v.games[2].node->state() == Node::State::rejected && v.games[2].node->reject_reason() == RejectReason::banned);
    CHECK_EQ(v.games[1].node->Players().size(), 2u);
}

static void TestLimits() {  // no fixed limit of players, only the host's setting
    World w(5, 13, 3);
    w.Run(8000);
    unsigned in = 0, full = 0;
    for (unsigned i = 1; i < 5; ++i) { in += w.games[i].node->state() == Node::State::up; full += w.games[i].node->reject_reason() == RejectReason::full; }
    CHECK_EQ(in, 2u);
    CHECK_EQ(full, 2u);
}

static void TestEvents() {
    World w(8, 14);
    w.net.weather = kBad;
    for (Game& g : w.games) g.node->HostOnly(50);
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    // Everybody tells everybody 50 things: each arrives once, in order, with the right sender.
    for (u8 n = 0; n < 50; ++n) for (Game& g : w.games) g.node->Send(kEverybody, 60, Bytes{n});
    w.games[3].node->Send(w.games[6].node->self(), 61, Bytes{1, 2, 3});
    w.games[3].node->Send(kEverybody, 50, Bytes{9});
    CHECK(w.Until(20000, [&] { for (Game& g : w.games) if (g.events.size() < 7 * 50) return false; return true; }));
    w.Run(1000);
    for (unsigned i = 0; i < 8; ++i) {
        std::map<PlayerId, u8> next;
        unsigned direct = 0;
        for (const Event& e : w.games[i].events) {
            CHECK(e.id != 50);
            if (e.id == 61) { ++direct; CHECK_EQ(e.from, w.games[3].node->self()); continue; }
            CHECK_EQ(e.data[0], next[e.from]);
            ++next[e.from];
        }
        CHECK_EQ(next.size(), 7u);
        for (auto& [from, n] : next) { CHECK(from != w.games[i].node->self()); CHECK_EQ(n, 50); }
        CHECK_EQ(direct, i == 6 ? 1u : 0u);
    }
}

static void TestHeal() {  // such a copy is found and put right
    World w(4, 15);
    w.net.weather = {0.02, 0, 20, 10};
    for (unsigned k = 1; k < 100; ++k) { w.R(0).Create(MakeKey(kThing, k)); w.R(0).Set(MakeKey(kThing, k), 0, Rnd(w, 20)); }
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    Spoil(w, 2, MakeKey(kThing, 42));
    CHECK(!w.Same());
    Settle(w);
    for (const PeerStatus& s : w.games[0].node->Status()) CHECK_EQ(s.health.at(kThing).heals, s.id == w.games[2].node->self() ? 1u : 0u);
}

static void TestStall() {  // one player's PC hangs for 6 s: nobody else notices, he does not drop out and catches up
    World w(8, 16);
    w.net.weather = {0.01, 0, 25, 10};
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    for (unsigned k = 1; k < 50; ++k) w.R(0).Create(MakeKey(kThing, k));
    w.games[3].frozen = true;
    u64 worst = 0;
    w.Run(6000, [&] {
        const ObjKey k = MakeKey(kThing, w.net.rng() % 49 + 1);
        w.R(0).Set(k, 0, &w.net.now, 8);
        w.R(0).Set(MakeKey(kThing, 1), 1, &w.net.now, 8);
        const Object* o = w.R(5).Find(MakeKey(kThing, 1));
        if (o && o->at(1).size() == 8) { u64 v; std::memcpy(&v, o->at(1).data(), 8); worst = std::max(worst, w.net.now - v); }
    });
    CHECK(worst < 300);
    w.games[3].frozen = false;
    Settle(w);
    CHECK_EQ(w.games[3].node->generation(), 1u);
}

// Two players with one token: somebody gave a friend his own, used folder.
static void TestTwins() {
    World w(5, 40, 4);
    w.games[2].node.reset();
    w.games[3].node.reset();
    w.games[4].node.reset();
    w.net.weather = {0.02, 0, 40, 20};
    w.Start(1, nullptr, "test-1", 77);
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    const PlayerId first = w.games[1].node->self();
    w.Start(2, nullptr, "test-1", 77);
    CHECK(w.Until(5000, [&] { return w.AllIn(); }));
    w.Run(60000);
    const PlayerId second = w.games[2].node->self();
    CHECK(second != first && w.games[1].node->self() == first);
    CHECK(w.games[1].node->generation() == 1 && w.games[2].node->generation() == 1);     // nobody was pushed out
    Settle(w);
    // Both lose their lines and come back at the same addresses: each to his own place, whoever asks first.
    w.net.cut[101] = w.net.cut[102] = true;
    w.Run(12000);
    w.net.cut[102] = false;
    w.Run(3000);
    w.net.cut[101] = false;
    CHECK(w.Until(20000, [&] { return w.AllIn() && w.games[1].node->state() == Node::State::up; }));
    CHECK(w.games[1].node->self() == first && w.games[2].node->self() == second);
    // One of them crashes and starts again at another address (UDP) before the host has missed him: he waits until his old line is
    // surely gone, and has his place back then.
    w.games[1].node.reset();
    w.Start(3, nullptr, "test-1", 77);
    CHECK(w.Until(2000, [&] { return w.games[3].node->state() == Node::State::up; }) == false);
    CHECK(w.Until(4000, [&] { return w.AllIn(); }));
    CHECK_EQ(w.games[3].node->self(), first);
    CHECK_EQ(w.games[2].node->generation(), 2u);
    Settle(w);
    CHECK_EQ(w.games[0].node->Players().size(), 3u);
}

// The session is full and somebody is always knocking: who drops out has two minutes to come back.
static void TestKept() {
    World w(4, 41, 3);
    w.games[3].node.reset();
    w.give_place_ms = 120000;
    for (unsigned i = 0; i < 3; ++i) w.Start(i);
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    const PlayerId place = w.games[2].node->self();
    w.Start(3);
    w.games[2].node.reset();
    w.Run(100000);
    CHECK(w.games[3].node->state() == Node::State::rejected && w.games[3].node->reject_reason() == RejectReason::full);
    w.Start(2);
    CHECK(w.Until(5000, [&] { return w.R(2).baseline_done(); }));
    CHECK_EQ(w.games[2].node->self(), place);
    // Not longer than that: his place is for who is here.
    World v(4, 42, 3);
    v.games[3].node.reset();
    v.give_place_ms = 30000;
    for (unsigned i = 0; i < 3; ++i) v.Start(i);
    CHECK(v.Until(20000, [&] { return v.AllIn(); }));
    v.games[2].node.reset();
    v.Start(3);
    v.Run(38000);
    CHECK(v.games[3].node->state() == Node::State::rejected);
    CHECK(v.Until(12000, [&] { return v.games[3].node->state() == Node::State::up; }));
    CHECK_EQ(v.games[3].node->self(), place);
    // Nor is it lost for who knocks with the token of one who is in (a used copy of his folder): he is told that it is full, and gets the place.
    World u(4, 43, 3);
    u.games[3].node.reset();
    u.give_place_ms = 30000;
    u.step = 3;              // as in the game: who asks every 5000 ms does it a little later each time
    u.Start(0);
    u.Start(1, nullptr, "test-1", 77);
    u.Start(2);
    CHECK(u.Until(20000, [&] { return u.AllIn(); }));
    const PlayerId his = u.games[1].node->self();
    u.games[2].node.reset();
    u.Start(3, nullptr, "test-1", 77);
    u.Run(38000);
    CHECK(u.games[3].node->state() == Node::State::rejected && u.games[3].node->reject_reason() == RejectReason::full);
    CHECK(u.Until(12000, [&] { return u.games[3].node->state() == Node::State::up; }));
    CHECK(u.games[1].node->self() == his && u.games[1].node->generation() == 1);
}

// The host's clock on a guest, whose own is hours off: from the first moment, while the line is down, and after it is back.
static void TestClock() {
    World w(5, 43);
    w.net.weather = {0.05, 0.02, 40, 40};
    const auto off = [&](unsigned i) { return std::abs(w.games[i].node->SessionMs(w.Now(w.games[i])) - w.games[0].node->SessionMs(w.net.now)); };
    double worst = 0;
    const auto look = [&] { for (unsigned i = 1; i < 5; ++i) if (w.games[i].node && w.games[i].node->generation()) worst = std::max(worst, off(i)); };
    w.Run(10000, look);
    CHECK(w.AllIn());
    w.net.cut[102] = true;
    w.Run(30000, look);
    CHECK(w.games[2].node->state() != Node::State::up);
    w.net.cut[102] = false;
    w.Run(10000, look);
    CHECK(w.AllIn());
    CHECK(worst < 200);
    // Another session of the host's, on a PC that was started anew: its clock counts from now on.
    w.Start(0);
    w.games[0].clock = 0 - 300'000'000ull;
    CHECK(w.Until(20000, [&] { for (unsigned i = 1; i < 5; ++i) if (w.games[i].node->generation() != (i == 2 ? 3u : 2u)) return false; return w.AllIn(); }));
    for (unsigned i = 1; i < 5; ++i) CHECK(std::abs(w.games[i].node->SessionMs(w.Now(w.games[i])) - w.games[0].node->SessionMs(w.Now(w.games[0]))) < 200);
}

// An invitation while the game runs: from a host who does not answer to another one, but never out of a session.
static void TestElsewhere() {
    World w(3, 44);
    CHECK(w.Until(20000, [&] { return w.AllIn(); }));
    w.R(0).Create(MakeKey(kThing, 1));
    Settle(w);
    const std::string other = "OTHERCODE9";
    NodeConfig c;
    c.host = true;
    c.secret = other;
    c.name = "Other";
    c.build = "test-1";
    c.game = "game-1";
    c.max_players = 4;
    Port port(w.net, 200);
    Node host(port, c, [&](u8* p, std::size_t n) { while (n--) *p++ = static_cast<u8>(w.net.rng()); }, [](const std::string&) {});
    host.replica().Register(kThing, TypeInfo{"thing", 4, true, false, 50, 1, {}});
    host.replica().Create(MakeKey(kThing, 2));
    Node& me = *w.games[2].node;
    CHECK(!me.Join(other, 200) && !w.games[0].node->Join(other, 200));
    w.games[0].node.reset();
    CHECK(w.Until(20000, [&] { return me.state() == Node::State::joining; }));
    CHECK(me.Join(other, 200));
    w.Run(5000, [&] { host.Tick(w.net.now); });
    CHECK(me.state() == Node::State::up && me.replica().baseline_done() && me.PlayerName(kHost) == "Other");
    CHECK(!w.R(2).Find(MakeKey(kThing, 1)) && w.R(2).Find(MakeKey(kThing, 2)));      // nothing of the old session is left
    CHECK_EQ(host.Players().size(), 2u);
}

// ---- a guest who means harm: he has the join code, and writes his packets himself
struct ByHand : Transport {
    std::vector<std::pair<Addr, Bytes>> in;
    std::vector<Bytes> out;
    bool Send(Addr, const u8* d, std::size_t n) override { out.emplace_back(d, d + n); return true; }
    void Receive(const std::function<void(Addr, const u8*, std::size_t)>& sink) override { for (const auto& [a, b] : std::exchange(in, {})) sink(a, b.data(), b.size()); }
};
struct Attack {
    static constexpr Addr kHim = 42;
    ByHand line, his;
    u8 random = 1;
    std::unique_ptr<Node> host;
    u8 sid[32]{};
    HmacKey tx;
    u32 seq = 0;
    u64 now = 1000;
    Attack() {
        NodeConfig h, g;
        h.host = true;
        h.secret = g.secret = "ABCDEFGHJK";
        h.build = g.build = "b";
        h.game = g.game = "g";
        g.name = "Mallory\nplayer 0 joined";
        g.host_addr = 1;
        g.token = 7;
        const auto rnd = [this](u8* p, std::size_t n) { while (n--) *p++ = random++; };
        host = std::make_unique<Node>(line, h, rnd, [](const std::string& s) { CHECK(s.find('\n') == s.npos); });
        Node asks(his, g, rnd, [](const std::string&) {});
        asks.Tick(now);
        line.in.push_back({kHim, his.out.at(0)});
        host->Tick(now);
        const Bytes& w = line.out.at(0);           // WELCOME: kind, magic, both nonces
        const std::string key = "stranded-together-2/psk/" + h.secret;
        HmacKey psk;
        HmacKeyInit(psk, key.data(), key.size());
        u8 g2h[32];
        Kdf(psk, "sid", w.data() + 5, 32, sid);
        Kdf(psk, "g2h", w.data() + 5, 32, g2h);
        HmacKeyInit(tx, g2h, 32);
    }
    void Raw(Bytes b) { line.in.push_back({kHim, std::move(b)}); host->Tick(++now); }
    void Packet(const std::function<void(Writer&)>& body) {
        Bytes b;
        Writer w(b);
        w.U8(4); w.Raw(sid, 4); w.U32(++seq); w.U32(0);
        for (unsigned i = 0; i < kAckBits; i += 64) w.U64(0);
        w.U64(now); w.U32(0); w.U32(0);
        body(w);
        u8 tag[32];
        Hmac(tx, b.data(), b.size(), tag);
        w.Raw(tag, kTagSize);
        Raw(std::move(b));
    }
};
static std::size_t Megabytes() {
    PROCESS_MEMORY_COUNTERS_EX m{};
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
    return m.PrivateUsage >> 20;
}
static void TestHostile() {
    {   // shorter than its tag, while the host waits for his first packet: the length went below zero, and the host read on for ever
        Attack a;
        for (std::size_t n = 1; n <= 40; ++n) { Bytes b(n); b[0] = 4; std::memcpy(b.data() + 1, a.sid, std::min<std::size_t>(4, n - 1)); a.Raw(std::move(b)); }
        CHECK_EQ(a.host->Players().size(), 1u);
        a.Packet([](Writer&) {});
        CHECK_EQ(a.host->Players().size(), 2u);    // and the honest packet after all that is still his
    }
    {   // small pieces of messages that are said to be huge: room was made for all of each
        Attack a;
        const std::size_t before = Megabytes();
        u32 id = 1;
        for (int n = 0; n < 40; ++n) a.Packet([&](Writer& w) { while (w.size() < 1150) { w.U8(1); w.U8(1); w.Var(id++); w.Var(0); w.Var(67109); w.Var(0); } });
        CHECK_EQ(a.host->Players().size(), 2u);
        CHECK(Megabytes() < before + 50);
        // whole pieces are written down, each once, and no more than that
        for (int n = 0; n < 200; ++n) a.Packet([&](Writer& w) { w.U8(1); w.U8(2); w.Var(5); w.Var(n % 50); w.Var(67109); w.Blob(Bytes(kFragment, 1)); });
        CHECK(Megabytes() < before + 50);
    }
    {   // his events pile up while the host's game loads and takes none
        World w(2);
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        for (int i = 0; i < 60; ++i) w.games[1].node->Send(kHost, 200, Bytes(1000000, 1));
        bool away = false;
        for (const u64 end = w.net.now + 120000; w.net.now < end && !away; w.net.now += 4) {
            for (Game& g : w.games) g.node->Tick(w.Now(g));
            const Bytes& state = w.R(0).Find(MakeKey(kTypePlayer, 1))->at(kPfState);
            away = state[0] == static_cast<u8>(PlayerState::away);
        }
        CHECK(away);
        std::size_t bytes = 0;
        for (const Event& e : w.games[0].node->TakeEvents()) bytes += e.data.size();
        CHECK(bytes > (30u << 20) && bytes <= (32u << 20));
    }
    {   // things without end
        World w(2);
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        const PlayerId he = w.games[1].node->self();
        for (u32 i = 0; i < 6000; ++i) w.R(1).Create(MakeKey(kThing, MadeId(he, i)));
        w.Run(20000, [&] { CHECK(w.R(0).Count(kThing) <= Replica::kMostMade); });
        CHECK(w.R(0).Count(kThing) == Replica::kMostMade);
    }
    {   // what ended makes room: an honest player who makes many, one after another, never comes to the limit
        World w(3);
        CHECK(w.Until(20000, [&] { return w.AllIn(); }));
        const PlayerId he = w.games[1].node->self();
        for (u32 round = 0; round < 4; ++round) {
            for (u32 i = 0; i < 1500; ++i) CHECK(w.R(1).Create(MakeKey(kThing, MadeId(he, round * 1500 + i))) != nullptr);
            Settle(w, 60000);
            CHECK_EQ(w.R(0).Count(kThing), 1500u);
            for (u32 i = 0; i < 1500; ++i) CHECK(w.R(1).Remove(MakeKey(kThing, MadeId(he, round * 1500 + i))));
            Settle(w, 60000);
            CHECK_EQ(w.R(0).Count(kThing), 0u);
        }
    }
}

int main(int argc, char** argv) {
    if (argc > 2 && std::string(argv[1]) == "seed") {  // tests/soak.sh
        const u32 seed = static_cast<u32>(std::atoi(argv[2]));
        Chaos(2 + seed % 9, 20 + seed % 7 * 60, 6000, {seed % 5 * 0.05, seed % 3 * 0.02, seed % 4 * 30, seed % 6 * 25}, 1000 + seed);
        Churn(seed);
        return 0;
    }
    const std::string t = argc > 1 ? argv[1] : "all";
    bool known = false;
    auto is = [&](const char* n) { const bool yes = t == n || t == "all"; known |= yes; return yes; };
    if (is("link")) TestLink();
    if (is("sync")) { Chaos(2, 50, 8000, kBad, 21); Chaos(3, 50, 8000, {0.25, 0.05, 80, 120}, 22); }
    if (is("eight")) Chaos(8, 200, 8000, kBad, 23);
    if (is("sixteen")) Chaos(16, 200, 4000, {0.03, 0.01, 30, 30}, 24);
    if (is("late")) TestLate();
    if (is("owner")) TestOwner();
    if (is("drop")) TestDrop();
    if (is("restart")) TestRestart();
    if (is("host_restart")) TestHostRestart();
    if (is("leave")) TestLeave();
    if (is("place")) TestPlace();
    if (is("churn")) for (u32 seed = 2000; seed < 2010; ++seed) Churn(seed);
    if (is("again")) TestAgain();
    if (is("ended")) TestEnded();
    if (is("changes")) TestChanges();
    if (is("bulk")) TestBulk();
    if (is("narrow")) TestNarrow();
    if (is("shallow")) TestShallow();
    if (is("lossy")) TestLossy();
    if (is("beside")) TestBeside();
    if (is("code")) TestCode();
    if (is("limits")) TestLimits();
    if (is("events")) TestEvents();
    if (is("heal")) TestHeal();
    if (is("stall")) TestStall();
    if (is("twins")) TestTwins();
    if (is("kept")) TestKept();
    if (is("clock")) TestClock();
    if (is("elsewhere")) TestElsewhere();
    if (is("hostile")) TestHostile();
    if (!known) { std::printf("unknown test: %s\n", t.c_str()); return 1; }
    std::printf("ok\n");
}
