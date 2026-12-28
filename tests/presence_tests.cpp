// What a guest knows of the world the host plays, over a lost line: the feature itself, on a session in the made-up network.
#include "check.hpp"
#include "mod/feature.hpp"
#include "mod/title.hpp"
#include "mod/transfer.hpp"
#include "simnet.hpp"

using namespace st2;

// The mod around the feature: a guest's session, and what it tells the transfer.
static sim::World* g_sim = nullptr;
static std::map<u8, TypeInfo> g_types;
static std::map<u8, std::vector<session::Update>> g_updates;
static u64 g_host_plays = 0;
static Replica& Table() { return g_sim->R(1); }

namespace st2 {
World g_world;
u64 NowMs() { return g_sim->net.now; }
std::vector<Feature*>& Features() { static std::vector<Feature*> v; return v; }
Feature::Feature(const char* n, int o) : name(n), order(o) { Features().push_back(this); }
std::string Feature::Fail(const std::string& why) { return why; }
std::string Feature::Ok(const std::string& fields) { return fields; }
namespace session {
bool Up() { return g_sim->games[1].node->state() == Node::State::up; }
bool Host() { return false; }
PlayerId Self() { return g_sim->games[1].node->self(); }
void Define(u8 type, const char*, TypeInfo info) { g_types[type] = info; }
const std::vector<Update>& Updates(u8 type) { return g_updates[type]; }
bool Create(ObjKey k, PlayerId owner) { return Table().Create(k, owner) != nullptr; }
bool Set(ObjKey k, unsigned f, const void* p, std::size_t n) { return Table().Set(k, f, p, n); }
std::size_t Count(u8 type) { return Table().Count(type); }
bool Get(ObjKey k, Update& out) {
    const Object* o = Table().Find(k);
    if (!o) return false;
    out.key = k;
    for (const Field& f : o->fields) out.data.push_back(f.data);
    return true;
}
void Accept(const std::string&) {}
void AcceptBySteam(const std::string&) {}
}  // namespace session
namespace title { bool NewGame() { return false; } }
namespace transfer {
bool InSession() { return true; }
u64 World() { return 0; }
void HostPlays(u64 world) { g_host_plays = world; }
}  // namespace transfer
} // namespace st2

int main() {
    sim::World w(2, 1);
    g_sim = &w;
    Feature& presence = *Features().at(0);
    presence.Types();
    for (unsigned i = 0; i < 2; ++i) for (auto& [t, info] : g_types) w.R(i).Register(t, info);
    u64 generation = 0;
    const auto run = [&](u64 ms) {   // as boot.cpp and session.cpp do it every frame
        for (const u64 end = w.net.now + ms; w.net.now < end; w.net.now += 4) {
            for (sim::Game& g : w.games) g.node->Tick(w.net.now);
            g_updates.clear();
            for (const Change& c : Table().TakeChanges()) {
                session::Update u;
                u.removed = !session::Get(c.key, u);
                u.key = c.key;
                g_updates[KeyType(c.key)].push_back(u);
            }
            if (session::Up() && w.games[1].node->generation() != generation) { generation = w.games[1].node->generation(); presence.SessionStart(); }
            presence.Before(0);
            presence.After(0);
        }
    };
    const ObjKey key = MakeKey(kSession, 0);
    const auto plays = [&](u64 world) { w.R(0).Create(key); CHECK(w.R(0).Set(key, 0, &world, sizeof world)); };
    plays(7);
    run(3000);
    CHECK_EQ(g_host_plays, 7u);
    w.net.cut[101] = true;               // the line is lost and comes back, and he still plays the same world
    run(15000);
    w.net.cut[101] = false;
    run(5000);
    CHECK_EQ(generation, 2u);
    CHECK_EQ(g_host_plays, 7u);
    w.net.cut[101] = true;               // meanwhile he loads another one
    run(15000);
    plays(8);
    w.net.cut[101] = false;
    run(5000);
    CHECK_EQ(generation, 3u);
    CHECK_EQ(g_host_plays, 8u);
    CHECK(w.R(0).Find(MakeKey(kPresence, MadeId(session::Self(), 0))));
    std::printf("ok\n");
}
