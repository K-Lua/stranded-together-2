// Players without a game: they join a running test game's session over UDP, hold the whole shared table like any guest, walk beside a real
// player as his double, and do when told to what a guest's game would tell the host: carry, take on orders, pay, drive. A PC has the memory
// for two or three real games; this fills the session up to eight.
//
//   st2_phantoms <st2.ini of a guest of the run> <how many>
// Commands on stdin, one JSON line each back, <n> is the phantom, ids in hex:
//   status | stand <0|1> (all stay where they are: their bodies are solid) | leave <n> | crash <n> | join <n> | take <n> <piece> | drop <n> <piece>
//   start <n> <order> | cancel <n> <order> | pay <n> <building> <its category> <crystals> | seat <n> <vehicle> (drives in a circle) | left <n> <vehicle> | beside <n> <vehicle> | unbeside <n> <vehicle> | model <n> <character>
//   fire <n> <0|1> (from now on he fires what his double fires, from where he himself stands)
//   watch <n> <status> (of the scene that is on now: 10 waits, 20 watches, 21 watches and wants to skip, 22 watches and its game stands still, 30 is through, 40 cannot see it)
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

#include "mod/features/cargo_flight_rules.hpp"
#include "mod/features/cargo_rules.hpp"
#include "mod/features/map_rules.hpp"
#include "mod/types.hpp"
#include "net/udp_transport.hpp"

using namespace st2;

static bool g_stand = false;
static void Random(u8* p, std::size_t n) { static std::random_device rd; while (n--) *p++ = static_cast<u8>(rd()); }
static u64 NowMs() { return static_cast<u64>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }

// As the features define them: how many fields, and whether players make such objects. The host refuses to work with a guest who differs.
struct Shape { u8 type; unsigned fields; bool made; };
constexpr Shape kShapes[] = {{kPresence, 1, true}, {kBody, 1, true}, {kLook, kLookFields, true}, {kGear, 64, true}, {kSession, 1, false}, {kPins, 5, true},
    {kCargo, 3, false}, {cargo::kCargoHead, 1, false}, {cargo::kCargoFlight, 1, true}, {kMission, 2, false}, {kFact, 2, false}, {kQpid, 1, false}, {kHousehold, 1, false}, {kCorpus, 1, false}, {kScene, 1, true},
    {kEnemy, 4, false}, {kCamp, 1, false}, {kBoss, 1, false}, {33, 8, true}, {kStructure, 3, false}, {kVehicle, 3, false}, {kRider, 1, false}, {kWeather, 5, true}, {kRoad, 1, false}};

// Questions to the host, laid out as in campaign.hpp and campaign_missions.hpp, world_structures.cpp and world_vehicles.cpp.
#pragma pack(push, 1)
struct MissionAsk { u8 kind = 0; u64 world = 0; u32 no = 0; u64 id = 0; u8 op = 0, by = kNobody; u32 arg = 0; i32 arg2 = -1; u8 section[16]{}; };
struct PayAsk { u64 world = 0; u32 run = 0, seq = 0; u8 what = 2; u32 id = 0; u8 category = 0; i32 amount[6]{}; };
struct SeatAsk { u8 what = 0; u64 key = 0; };
struct PoseWire { double ms = 0, pos[3]{}; float vel[3]{}; i16 r0[3]{}, r1[3]{}; u16 area = 0; u8 driver = kNobody, moving = 0, controls[6]{}; };
#pragma pack(pop)

constexpr u8 kDoubled[] = {kPresence, kBody, kLook, kGear};

class Phantom {
public:
    Phantom(int n, NodeConfig c) : n_(n), config_(std::move(c)) {
        config_.name = "p" + std::to_string(n);
        config_.token = 9000 + static_cast<u64>(n);
        Join();
    }
    void Join() {
        node_.reset();
        udp_ = std::make_unique<UdpTransport>(u16{0}, true);
        node_ = std::make_unique<Node>(*udp_, config_, Random, [](const std::string&) {});
        for (const Shape& s : kShapes) {
            TypeInfo t;
            t.fields = s.fields;
            t.players_create = t.dies_with_owner = s.made;
            t.interval_ms = 50;
            node_->replica().Register(s.type, t);
        }
        refused_ = asked_ = 0;
        next_mark_ = 0;
    }
    void Leave(bool goodbye) { if (goodbye && node_) node_->Close(NowMs()); node_.reset(); }
    void Tick(u64 now) {
        if (!node_) return;
        node_->Tick(now);
        node_->replica().TakeChanges();
        if (const std::string game = node_->host_game(); !game.empty() && game != config_.game) { config_.game = game; return Join(); }   // he has none: he says what the host's is
        for (const Event& e : node_->TakeEvents()) {
            if (fires_ && e.from == double_ && (e.id == kEvShot || e.id == kEvGlow || e.id == kEvShells)) Fire(e);
            cargo::Answer a;
            if (e.id != kEvCargo || e.data.size() != sizeof a) continue;
            std::memcpy(&a, e.data.data(), sizeof a);
            refused_ += !a.ok;
        }
        if (node_->state() == Node::State::up && now >= next_) { next_ = now + 33; Double(); Drive(); Mark(now); Fly(); }
        if (watch_ && node_->state() == Node::State::up && now >= next_beat_) { next_beat_ = now + 2000; ++beat_; Watch(watch_, wish_); }
    }
    bool Order(u64 id, u8 op) {
        MissionAsk a;
        a.world = World();
        a.no = ++asked_;
        a.id = id;
        a.op = op;
        return Tell(kEvMission, a);
    }
    bool Pay(u32 id, u8 category, int crystals) {
        PayAsk a;
        a.world = World();
        a.run = run_;
        a.seq = ++paid_;
        a.id = id;
        a.category = category;
        a.amount[1] = crystals;
        return Tell(kEvStructure, a);
    }
    bool Watch(u8 status, u8 skip, bool still = false) {      // laid out as WatchWire and SceneWire in campaign_scenes.hpp: the scene's number comes first in both
        const Object* o = node_ ? node_->replica().Find(MakeKey(kScene, 0)) : nullptr;
        if (!o || o->at(0).size() < 4) return false;
        watch_ = still ? u8{0} : status;
        wish_ = skip;
        u8 w[7] = {0, 0, 0, 0, status, skip, beat_};
        std::memcpy(w, o->at(0).data(), 4);
        const ObjKey mine = MakeKey(kScene, MadeId(node_->self(), 0));
        return node_->replica().Create(mine) && node_->replica().Set(mine, 0, w, sizeof w);
    }
    bool Seat(u64 key, bool on) {
        ride_ = on ? key : 0;
        start_ = {};
        return Tell(kEvVehicle, SeatAsk{static_cast<u8>(on ? 2 : 3), key});
    }
    bool Beside(u64 key, bool on) { return Tell(kEvVehicle, SeatAsk{static_cast<u8>(on ? 6 : 7), key}); }
    bool Cargo(u64 id, bool take, const double* where = nullptr) {
        const Object* o = node_ ? node_->replica().Find(MakeKey(kCargo, id)) : nullptr;
        cargo::Op op;
        if (!o || o->at(0).size() != cargo::kPlainState || o->at(1).size() != sizeof op.kind) return false;
        std::memcpy(&op.st, o->at(0).data(), cargo::kPlainState);
        std::memcpy(&op.kind, o->at(1).data(), sizeof op.kind);
        op.op = cargo::kOpSet;
        op.seq = ++asked_;
        op.net = id;
        op.base = op.st.rev;
        op.st.where = take ? cargo::kPlayer : cargo::kGround;
        op.st.holder = take ? node_->self() : 0;
        op.st.slot = take;
        op.st.ctype = 0;
        op.st.carrier = 0;
        op.st.order = 0;
        for (int i = 0; i < 3; ++i) op.st.pos[i] = take ? 0 : where ? where[i] : at_.pos[i] + (i == 2 ? 0.3 : 0);
        if (!take) { op.st.area = at_.area; std::fill_n(op.st.rot, 9, i16{0}); }
        return Tell(kEvCargo, op);
    }
    // What he holds flies off as a real player's throw does, over ground as flat as where he stands.
    bool Throw(u64 id) {
        const Object* o = node_ ? node_->replica().Find(MakeKey(kCargo, id)) : nullptr;
        if (!o || o->at(0).size() != cargo::kPlainState || flies_) return false;
        cargo::State s;
        std::memcpy(&s, o->at(0).data(), cargo::kPlainState);
        if (s.where != cargo::kPlayer || s.holder != node_->self()) return false;
        flies_ = id;
        way_ = {};
        rest_ = {};
        fly_ = {};
        fly_.ms = node_->SessionMs(NowMs());
        for (int i = 0; i < 3; ++i) fly_.pos[i] = at_.pos[i] + (i == 2 ? 1.2 : 0);
        fly_.vel[0] = 6 * std::cos(0.9f * static_cast<float>(n_));
        fly_.vel[1] = 6 * std::sin(0.9f * static_cast<float>(n_));
        fly_.vel[2] = 3;
        return node_->replica().Create(MakeKey(cargo::kCargoFlight, MadeId(node_->self(), ++thrown_no_))) != nullptr;
    }
    void Fires(bool on) { fires_ = on; }
    void Status() const {
        std::printf("{\"n\":%d", n_);
        if (node_) {
            const Replica& r = node_->replica();
            std::printf(",\"id\":%d,\"state\":%d,\"synced\":%s,\"players\":%zu,\"refused\":%u,\"types\":{", node_->self(), static_cast<int>(node_->state()),
                r.baseline_done() ? "true" : "false", node_->Players().size(), refused_);
            const char* comma = "";
            for (const Shape& s : kShapes) {
                u64 h = 0;                         // the same in every order
                r.ForEach(s.type, [&](const Object& o) {
                    u64 x = cargo::Hash(&o.key, sizeof o.key);
                    for (const Field& f : o.fields) { const u64 size = f.data.size(); x = cargo::Hash(f.data.data(), f.data.size(), cargo::Hash(&size, sizeof size, x)); }
                    h += x;
                });
                std::printf("%s\"%u\":[%zu,\"%016llx\"]", comma, s.type, r.Count(s.type), static_cast<unsigned long long>(h));
                comma = ",";
            }
            std::printf("}");
        }
        std::printf("}");
    }

private:
    template <class T> bool Tell(u16 event, const T& v) {
        const u8* p = reinterpret_cast<const u8*>(&v);
        return node_ && node_->Send(kHost, event, Bytes(p, p + sizeof v));
    }
    // Everything a weapon does begins with the time and with whose it is (0: the player's who sends it); a shot goes on with the shooter's place.
    void Fire(const Event& e) {
        Bytes data = e.data;
        u64 enemy = 0;
        if (data.size() < (e.id == kEvShot ? 40u : 16u)) return;
        std::memcpy(&enemy, &data[8], sizeof enemy);
        if (enemy) return;
        const double ms = node_->SessionMs(NowMs());
        std::memcpy(data.data(), &ms, sizeof ms);
        if (e.id == kEvShot) std::memcpy(&data[16], at_.pos, sizeof at_.pos);
        for (const PlayerId p : node_->Players()) if (p != node_->self()) node_->Send(p, e.id, data);
    }
    u64 World() const {
        u64 w = 0;
        if (const Object* o = node_ ? node_->replica().Find(MakeKey(kSession, 0)) : nullptr; o && o->at(0).size() == sizeof w) std::memcpy(&w, o->at(0).data(), sizeof w);
        return w;
    }
    void Fly() {
        if (!flies_) return;
        const ObjKey key = MakeKey(cargo::kCargoFlight, MadeId(node_->self(), thrown_no_));
        if (over_) { if (NowMs() > over_ + 1500) { node_->replica().Remove(key); flies_ = over_ = 0; } return; }
        for (const double now = node_->SessionMs(NowMs()); fly_.ms < now; fly_.ms += 1) {
            fly_.vel[2] -= 0.00981f;
            for (int i = 0; i < 3; ++i) fly_.pos[i] += fly_.vel[i] / 1000;
            if (const double ground = at_.pos[2] + 0.15; fly_.pos[2] < ground) {
                fly_.pos[2] = ground;
                fly_.vel[2] = fly_.vel[2] < -0.5f ? fly_.vel[2] * -0.3f : 0;
                for (int i = 0; i < 2; ++i) fly_.vel[i] *= 0.99f;
            }
        }
        if (!way_.empty() && fly_.ms - way_.last().ms < 28) return;
        way_.Add(fly_);
        const bool over = rest_.Step(fly_.ms, fly_);
        if (!over && !way_.Due(fly_.ms, cargo::Pause(1, node_->Players().size() - 1))) return;
        const cargo::FlightWire w = way_.Tell(flies_, at_.area, fly_.ms, over);
        node_->replica().Set(key, 0, &w, w.size());
        if (over) { over_ = NowMs(); Cargo(flies_, false, fly_.pos); }
    }
    // Once the host has given him the seat: round and round, from where it stood. While all are to stand he waits at the wheel.
    void Drive() {
        const ObjKey key = MakeKey(kVehicle, ride_);
        const Object* o = ride_ ? node_->replica().Find(key) : nullptr;
        if (!o || !node_->replica().Mine(key) || o->at(1).size() != sizeof(PoseWire)) return;
        PoseWire p;
        std::memcpy(&p, o->at(1).data(), sizeof p);
        const double now = node_->SessionMs(NowMs());
        if (!start_.ms) { start_ = p; start_.ms = now; round_ = 0; }
        const double r = 8, speed = g_stand ? 0 : 5, a = round_ += (now - std::exchange(start_.ms, now)) / 1000 * speed / r;
        p.ms = now;
        p.pos[0] = start_.pos[0] + r * std::sin(a);
        p.pos[1] = start_.pos[1] + r * (1 - std::cos(a));
        p.vel[0] = static_cast<float>(speed * std::cos(a));
        p.vel[1] = static_cast<float>(speed * std::sin(a));
        if (a > 0) {                               // its nose where it goes
            const i16 c = static_cast<i16>(32767 * std::cos(a)), s = static_cast<i16>(32767 * std::sin(a));
            p.r0[0] = s; p.r0[1] = static_cast<i16>(-c); p.r0[2] = 0;
            p.r1[0] = c; p.r1[1] = s; p.r1[2] = 0;
        }
        p.driver = node_->self();
        p.moving = 1;
        node_->replica().Set(key, 1, &p, sizeof p);
    }
    // Markers of his own beside that place: A alone, which moves every 20 s, and a whole route B.
    void Mark(u64 now) {
        if (!at_.area || now < next_mark_) return;
        const ObjKey mine = MakeKey(kPins, MadeId(node_->self(), 0));
        if (!node_->replica().Create(mine)) return;
        next_mark_ = now + 20000;
        const auto point = [&](u8 i, double x, double y) {
            return map::PinWire{i, static_cast<u8>(i + 1), map::kOnMap | map::kInHud, 0, {static_cast<float>(at_.pos[0] + x), static_cast<float>(at_.pos[1] + y), static_cast<float>(at_.pos[2])}};
        };
        const map::Group single{at_.area, {point(0, 100.0 + 10 * static_cast<int>(now / 20000 % 5), 40 * n_)}};
        map::Group route{at_.area, {}};
        for (u8 i = 0; i < map::kLastNumber; ++i) route.points.push_back(point(i, -100 - 50 * i, 40 * n_ + (i % 2 ? 20 : 0)));
        for (unsigned g = 0; g < 2; ++g) { const Bytes b = map::Pack(g ? route : single); node_->replica().Set(mine, g, b.data(), b.size()); }
    }
public:
    // Picks another character, while all stay where they are.
    void Model(const std::string& name) { node_->replica().Set(MakeKey(kLook, MadeId(node_->self(), 0)), 0, Bytes(name.begin(), name.end())); }
private:
    // The double of the first real player: what that one is, some steps beside him.
    void Double() {
        if (g_stand) return;
        Replica& r = node_->replica();
        PlayerId who = kNobody;
        r.ForEach(kPresence, [&](const Object& o) {
            const PlayerId p = MadeBy(o.key);
            PresenceWire w;
            if (o.at(0).size() != sizeof w || node_->PlayerName(p).starts_with("p") || (who != kNobody && p > who)) return;
            std::memcpy(&w, o.at(0).data(), sizeof w);
            if (w.flags & 1) { who = p; at_ = w; }
        });
        if ((double_ = who) == kNobody) return;
        const double a = 0.9 * n_, dx = 2.5 * std::cos(a), dy = 2.5 * std::sin(a);
        at_.pos[0] += dx;
        at_.pos[1] += dy;
        at_.last_pos[0] += dx;
        at_.last_pos[1] += dy;
        for (const u8 type : kDoubled) {
            const Object* o = r.Find(MakeKey(type, MadeId(who, 0)));
            const ObjKey mine = MakeKey(type, MadeId(node_->self(), 0));
            if (!o) continue;
            std::vector<Bytes> data;
            for (const Field& f : o->fields) data.push_back(f.data);
            if (type == kPresence) std::memcpy(data[0].data(), &at_, sizeof at_);
            if (type == kLook) { const std::string_view model = std::array{"sam", "tomorrow", "fragile_coat", "higgs"}[static_cast<std::size_t>(n_) % 4]; data[0].assign(model.begin(), model.end()); }
            if (type == kBody && data[0].size() > 19) {      // time, area, flags, then the place in millimetres
                for (int i = 0; i < 2; ++i) {
                    i32 mm;
                    std::memcpy(&mm, &data[0][11 + 4 * i], 4);
                    mm += static_cast<i32>((i ? dy : dx) * 1000);
                    std::memcpy(&data[0][11 + 4 * i], &mm, 4);
                }
            }
            if (!r.Create(mine)) continue;
            for (unsigned f = 0; f < data.size(); ++f) if (!data[f].empty() || !r.Find(mine)->at(f).empty()) r.Set(mine, f, data[f]);
        }
    }
    int n_;
    NodeConfig config_;
    std::unique_ptr<UdpTransport> udp_;
    std::unique_ptr<Node> node_;
    PresenceWire at_;
    u64 next_ = 0, next_mark_ = 0, next_beat_ = 0;
    u8 watch_ = 0, wish_ = 0, beat_ = 0;      // the scene he is in, and that his game goes on
    PlayerId double_ = kNobody;
    bool fires_ = false;
    u32 asked_ = 0, refused_ = 0, paid_ = 0;
    u32 run_ = static_cast<u32>(NowMs()) * 31 + static_cast<u32>(n_);
    u64 ride_ = 0, flies_ = 0, over_ = 0;
    u32 thrown_no_ = 0;
    cargo::Moment fly_;
    cargo::Rest rest_;
    cargo::Tale way_;
    PoseWire start_;
    double round_ = 0;                             // how far round he is
};

int main(int argc, char** argv) {
    if (argc != 3) return std::printf("st2_phantoms <st2.ini of a guest of the run> <how many>\n"), 2;
    std::map<std::string, std::string> ini;
    std::ifstream f(argv[1]);
    for (std::string l; std::getline(f, l);) if (const auto at = l.find('='); at != l.npos) ini[l.substr(0, at)] = l.substr(at + 1, l.find('\r') - at - 1);
    NodeConfig c;
    c.secret = ini["secret"];
    c.build = ST2_VERSION;
    c.host_addr = UdpTransport::Parse(ini["host"]);
    if (c.secret.empty() || !c.host_addr) return std::printf("no session in %s\n", argv[1]), 2;
    std::vector<std::unique_ptr<Phantom>> all;
    for (int i = 1; i <= std::atoi(argv[2]); ++i) all.push_back(std::make_unique<Phantom>(i, c));

    std::mutex m;
    bool run = true;
    std::thread ticks([&] {
        for (;; std::this_thread::sleep_for(std::chrono::milliseconds(3))) {
            std::lock_guard l(m);
            if (!run) return;
            for (auto& p : all) p->Tick(NowMs());
        }
    });
    for (std::string what; std::cin >> what;) {
        std::size_t n = 0;
        std::string id;
        int category = 0, crystals = 0;
        if (what != "status") std::cin >> n;
        if (what != "status" && what != "stand" && what != "leave" && what != "crash" && what != "join") std::cin >> id;
        if (what == "pay") std::cin >> category >> crystals;
        const u64 key = std::strtoull(id.c_str(), nullptr, 16);
        std::lock_guard l(m);
        if (what == "stand") {
            g_stand = n != 0;
            std::printf("{\"ok\":true}\n");
        } else if (what == "status") {
            std::printf("{\"ok\":true,\"phantoms\":[");
            for (std::size_t i = 0; i < all.size(); ++i) { if (i) std::printf(","); all[i]->Status(); }
            std::printf("]}\n");
        } else {
            bool ok = n >= 1 && n <= all.size();
            if (ok) {
                Phantom& p = *all[n - 1];
                if (what == "leave" || what == "crash") p.Leave(what == "leave");
                else if (what == "join") p.Join();
                else if (what == "take" || what == "drop") ok = p.Cargo(key, what == "take");
                else if (what == "throw") ok = p.Throw(key);
                else if (what == "fire") p.Fires(key != 0);
                else if (what == "start" || what == "cancel") ok = p.Order(key, what == "start" ? 1 : 3);
                else if (what == "pay") ok = p.Pay(static_cast<u32>(key), static_cast<u8>(category), crystals);
                else if (what == "watch") ok = p.Watch(static_cast<u8>(key >> 4), key & 1, key & 2);
                else if (what == "seat" || what == "left") ok = p.Seat(key, what == "seat");
                else if (what == "beside" || what == "unbeside") ok = p.Beside(key, what == "beside");
                else if (what == "model") p.Model(id);
                else ok = false;
            }
            std::printf("{\"ok\":%s}\n", ok ? "true" : "false");
        }
        std::fflush(stdout);
    }
    { std::lock_guard l(m); run = false; }
    ticks.join();
    for (auto& p : all) p->Leave(true);
}
