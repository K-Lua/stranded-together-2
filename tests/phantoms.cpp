// Players without a game: they join a running test game's session over UDP, hold the whole shared table like any guest, walk beside a real
// player as his double, and do when told to what a guest's game would tell the host: carry, take on orders, pay, drive. A PC has the memory
// for two or three real games; this fills the session up to eight.
//
//   st2_phantoms <st2.ini of a guest of the run> <how many>
//   st2_phantoms host <port> <secret> <the game's version> <a spot, testenv-saves/spots/...>
// The second one is a host without a game: a real guest's game joins it and gets the world of the spot, so one real game is enough to test what a guest's
// does. It has no tables, so nothing that players share can be seen there. It knows only the command status.
// Commands on stdin, one JSON line each back, <n> is the phantom, ids in hex:
//   status | stand <0|1> (all stay where they are: their bodies are solid) | leave <n> | crash <n> | join <n> | take <n> <piece> | drop <n> <piece> | hand <n> <piece> (he hands it in)
//   tow <n> <cart> (pulls it round in a circle) | untow <n> <cart> | fold <n> <cart> | unfold <n> <cart> | tie <n> <cart> (ties down what lies on it) | row <n> <piece> (what he has heard of it)
//   start <n> <order> | cancel <n> <order> | pay <n> <building> <its category> <crystals> | seat <n> <vehicle> (drives in a circle) | dark <n> <0|1> (his headlights) | left <n> <vehicle> | beside <n> <vehicle> | unbeside <n> <vehicle> | model <n> <character>
//   twin <n> <token> (joins anew as somebody else, who may be there already) | world <n> 0 (asks the host for his world, as a guest's game does)
//   stay <n> <0|1> (he stays where he is, and drives on there, while the others go with the double)
//   fire <n> <0|1> (from now on he fires what his double fires, from where he himself stands)
//   store <n> <construction> <6 changes> (what his player put into a store of materials or took out) | payall <n> <building> <its category> <so many of each material> | road <n> <area and hash of a section> (he finished it) | again <n> 0 (says his last payment or change once more, word for word)
//   say <n> <sentence> | move <n> <sound> (what is heard of him, by its id in 32 digits)
//   see <n> <enemy> <bits> (he has that enemy in his game, bits as ViewBit in enemies.cpp; 0: no more. Given to him, it stands where it is)
//   made <n> <SpawnSetup, 32 digits> <kind> <x> <y> <z> (his game has made such an enemy there in the middle of play)
//   act <n> <phase> <state bit, -1: none> 0 (he does something else than his double, as in Phase and the game's state bits; phase ff: as his double again)
//   vitals <n> <health> <stamina> <lies> (as VitalsWire, health in hex) | like <n> <player> <count> <icon> (he likes that player)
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
#include "mod/features/prop_rules.hpp"
#include "mod/features/throw_rules.hpp"
#include "mod/types.hpp"
#include "net/udp_transport.hpp"

using namespace st2;

static bool g_stand = false;
static void Random(u8* p, std::size_t n) { static std::random_device rd; while (n--) *p++ = static_cast<u8>(rd()); }
static u64 NowMs() { return static_cast<u64>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); }

// As the features define them: how many fields, and whether players make such objects. The host refuses to work with a guest who differs.
struct Shape { u8 type; unsigned fields; bool made; };
constexpr Shape kShapes[] = {{kPresence, 1, true}, {kBody, 1, true}, {kLook, kLookFields, true}, {kGear, 64, true}, {kLights, 2, true}, {kVitals, 1, true}, {kPlaced, 1, true}, {kDirt, 1, true}, {kProp, 4, true}, {kSession, 1, false}, {kPins, 5, true},
    {kCargo, 3, false}, {cargo::kCargoHead, 1, false}, {cargo::kCargoFlight, 1, true}, {kMission, 2, false}, {kFact, 2, false}, {kQpid, 1, false}, {kHousehold, 1, false}, {kCorpus, 1, false}, {kLost, 1, false}, {kScene, 1, true},
    {kEnemy, 6, false}, {kCamp, 1, false}, {kBoss, 1, false}, {33, 8, true}, {kMade, 2, false}, {kStructure, 3, false}, {kVehicle, 3, false}, {kRider, 1, false}, {kWeather, 5, true}, {kRoad, 1, false}, {kTrain, 4, true}, {kStock, 1, false}, {kShip, 1, false}, {46 /* kCrater in world_rules.hpp */, 1, false}, {kGarage, 1, false},
    {kRules, 1, false}, {kSigns, 1, false}, {kBroken, 1, false}, {kLooks, 1, false}};

// Questions to the host, laid out as in campaign.hpp and campaign_missions.hpp, world_structures.cpp and world_vehicles.cpp.
#pragma pack(push, 1)
struct MissionAsk { u8 kind = 0; u64 world = 0; u32 no = 0; u64 id = 0; u8 op = 0, by = kNobody; u32 arg = 0; i32 arg2 = -1; u8 section[16]{}; };
struct PayAsk { u64 world = 0; u32 run = 0, seq = 0; u8 what = 2; u32 id = 0; u8 category = 0; i32 amount[6]{}; };
struct RoadAsk { u64 world = 0; u32 run = 0, seq = 0; u8 what = 6; u32 id = 0; u64 section = 0; };                             // world_structures.cpp, kRoadDone
struct StoreAsk { u64 world = 0; u32 run = 0, first = 0, seq = 0, id = 0; i32 change[6]{}; };                                          // ChangeWire in world_stocks.cpp
struct MadeAsk { u8 what = 8, type = 0, by = kNobody; u8 setup[16]{}; u64 body[2]{}; float pos[3]{}; };                  // enemies.cpp, kMadeHere and MadeWire
struct EnemyStatic { u8 type = 0, full = 1, led = 1; u64 camp = 0; u8 guid[16]{}; u32 hash = 0; };                        // StaticWire and PoseWire there
struct EnemyPose { double ms = 0; i32 pos[3]{}; i16 rot[6]{32767, 0, 0, 0, 32767, 0}; u8 seat = 0; u64 ride = 0; i16 in[3]{}; };
struct SeatAsk { u8 what = 0; u64 key = 0; };
struct PoseWire { double ms = 0, pos[3]{}; float vel[3]{}; i16 r0[3]{}, r1[3]{}; u16 area = 0; u8 driver = kNobody, moving = 0, controls[6]{}; };
#pragma pack(pop)

constexpr u8 kDoubled[] = {kPresence, kBody, kLook, kGear, kLights, kDirt};

class Phantom {
public:
    Phantom(int n, NodeConfig c) : n_(n), config_(std::move(c)) {
        config_.name = "p" + std::to_string(n);
        config_.token = 9000 + static_cast<u64>(n);
        Join();
    }
    // Round and round with a floating carrier behind him, from where it stands, until he lets go of it.
    bool Tow(u64 id, bool on) {
        if (!on) return flies_ == id && std::exchange(tows_, false);
        cargo::State s;
        if (flies_ || !Row(id, s) || s.where != cargo::kGround) return false;
        flies_ = id;
        tows_ = true;
        way_ = {};
        fly_ = {};
        fly_.ms = tow_from_ = node_->SessionMs(NowMs());
        std::copy_n(s.pos, 3, tow_at_);
        std::copy_n(s.pos, 3, fly_.pos);
        return Cargo(id, false, s.pos, s.open | cargo::kUnfolded) && node_->replica().Create(MakeKey(cargo::kCargoFlight, MadeId(node_->self(), ++thrown_no_))) != nullptr;
    }
    // Folds or unfolds it where it stands, or ties down what lies on it.
    bool Cart(u64 id, int open) { cargo::State s; return Row(id, s) && s.where == cargo::kGround && Cargo(id, false, s.pos, open); }
    // What the table has of a piece, as he heard it.
    bool Row(u64 id, cargo::State& s) const {
        const Object* o = node_ ? node_->replica().Find(MakeKey(kCargo, id)) : nullptr;
        if (!o || o->at(0).size() != cargo::kPlainState) return false;
        std::memcpy(&s, o->at(0).data(), cargo::kPlainState);
        return true;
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
    bool AskWorld() { return node_ && node_->Send(kHost, kEvSaveAsk, Bytes{}); }      // he knows no world yet, so all of it is sent
    void As(u64 token) { config_.token = token; Join(); }
    void Leave(bool goodbye) { if (goodbye && node_) node_->Close(NowMs()); node_.reset(); }
    void Tick(u64 now) {
        if (!node_) return;
        node_->Tick(now);
        node_->replica().TakeChanges();
        if (const std::string game = node_->host_game(); !game.empty() && game != config_.game) { config_.game = game; return Join(); }   // he has none: he says what the host's is
        for (const Event& e : node_->TakeEvents()) {
            if (fires_ && e.from == double_ && (e.id == kEvShot || e.id == kEvGlow || e.id == kEvShells)) Fire(e);
            if (e.id == kEvEffect && e.from == double_ && e.data.size() >= 24) Effect(e.data);
            if (e.id == kEvScan && e.from == double_ && e.data.size() == sizeof at_.pos) Scan();
            if ((e.id == kEvVoice || e.id == kEvMoves) && e.from == kHost && e.data.size() >= 24) Hear(e);
            if (e.id == kEvSave) { ++worlds_; world_bytes_ = e.data.size(); }
            if (e.id == kEvLike && e.data.size() == 3) { likes_ += e.data[0]; like_icon_ = e.data[2]; }
            cargo::Answer a;
            if (e.id != kEvCargo || e.data.size() != sizeof a) continue;
            std::memcpy(&a, e.data.data(), sizeof a);
            refused_ += !a.ok;
        }
        if (node_->state() == Node::State::up && now >= next_) { next_ = now + 33; Double(); Drive(); Mark(now); Fly(); Enemies(); }
        if (watch_ && node_->state() == Node::State::up && now >= next_beat_) { next_beat_ = now + 2000; ++beat_; Watch(watch_, wish_, false, watch_slot_); }
    }
    bool Order(u64 id, u8 op) {
        MissionAsk a;
        a.world = World();
        a.no = ++asked_;
        a.id = id;
        a.op = op;
        return Tell(kEvMission, a);
    }
    // Any question of the campaign's: its kind and what follows, in hex. The world goes between them.
    bool Ask(const std::string& hex) {
        Bytes b;
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) b.push_back(static_cast<u8>(std::strtoul(hex.substr(i, 2).c_str(), nullptr, 16)));
        if (b.empty() || !node_) return false;
        const u64 world = World();
        const u8* w = reinterpret_cast<const u8*>(&world);
        b.insert(b.begin() + 1, w, w + sizeof world);
        return node_->Send(kHost, kEvMission, std::move(b));
    }
    std::string Data(u64 key) const {      // the first field of any object, as he heard it
        std::string s;
        const Object* o = node_ ? node_->replica().Find(key) : nullptr;
        char c[3];
        if (o) for (const u8 x : o->at(0)) std::snprintf(c, sizeof c, "%02x", x), s += c;
        return s;
    }
    bool Pay(u32 id, u8 category, int crystals, bool of_each = false) {
        PayAsk a;
        a.world = World();
        a.run = run_;
        a.seq = ++paid_;
        a.id = id;
        a.category = category;
        if (of_each) std::fill_n(a.amount, 6, crystals); else a.amount[1] = crystals;
        return Numbered(kEvStructure, a);
    }
    bool Store(u32 id, const i32* change) {
        StoreAsk a{World(), run_, stored_ + 1, stored_ + 1, id, {}};
        ++stored_;
        std::copy_n(change, 6, a.change);
        return Numbered(kEvStock, a);
    }
    // His player has finished a section of a road; the number is its area << 32 | its hash.
    bool Road(u64 section) { return Numbered(kEvStructure, RoadAsk{World(), run_, ++paid_, 6, static_cast<u32>(section), section}); }
    template <class T> bool Numbered(u16 event, const T& v) {
        const u8* p = reinterpret_cast<const u8*>(&v);
        said_ = {event, Bytes(p, p + sizeof v)};
        return Tell(event, v);
    }
    // What the shelter, broken things, looks and signs send (world_things.hpp): the test says the numbers, so that it can lose some words.
    bool Word(u16 event, u32 first, u32 seq, const std::string& hex) {
        const u64 world = World();
        const u32 numbers[] = {run_, first, seq};
        Bytes b(reinterpret_cast<const u8*>(&world), reinterpret_cast<const u8*>(&world) + 8);
        b.insert(b.end(), reinterpret_cast<const u8*>(numbers), reinterpret_cast<const u8*>(numbers) + sizeof numbers);
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) b.push_back(static_cast<u8>(std::stoul(hex.substr(i, 2), nullptr, 16)));
        return node_ && node_->Send(kHost, event, std::move(b));
    }
    bool Again() { return node_ && !said_.second.empty() && node_->Send(kHost, said_.first, Bytes(said_.second)); }
    // slot: which of the scenes that are on. Laid out as WatchWire and SceneWire in campaign_scenes.hpp: the scene's number comes first in both.
    bool Watch(u8 status, u8 skip, bool still = false, u64 slot = 0) {
        const Object* o = node_ ? node_->replica().Find(MakeKey(kScene, slot)) : nullptr;
        if (!o || o->at(0).size() < 4) return false;
        watch_slot_ = slot;
        watch_ = still ? u8{0} : status;
        wish_ = skip;
        u8 w[7] = {0, 0, 0, 0, status, skip, beat_};
        std::memcpy(w, o->at(0).data(), 4);
        const ObjKey mine = MakeKey(kScene, MadeId(node_->self(), 0));
        return node_->replica().Create(mine) && node_->replica().Set(mine, 0, w, sizeof w);
    }
    void See(u64 id, u16 bits) { if (bits) sees_[id] = bits; else sees_.erase(id); }
    bool Made(const std::string& setup, u8 type, const float* pos) {
        MadeAsk a;
        a.type = type;
        if (setup.size() != 32) return false;
        for (int i = 0; i < 16; ++i) a.setup[i] = static_cast<u8>(std::strtoul(setup.substr(static_cast<std::size_t>(i) * 2, 2).c_str(), nullptr, 16));
        Random(reinterpret_cast<u8*>(a.body), sizeof a.body);
        std::memcpy(a.pos, pos, sizeof a.pos);
        made_ = a;
        return Tell(kEvEnemy, a);
    }
    // What is awake in his game, and of what he leads as much as others need to have it too.
    void Enemies() {
        if (sees_.empty() && !told_) return;
        std::vector<u64> all;
        for (const auto& [id, bits] : sees_) all.push_back(id | static_cast<u64>(bits) << 55);
        told_ = !all.empty();
        const ObjKey mine = MakeKey(33, MadeId(node_->self(), 0));
        node_->replica().Create(mine);
        node_->replica().Set(mine, 0, all.data(), all.size() * 8);
        for (const auto& [id, bits] : sees_) {
            const ObjKey key = MakeKey(kEnemy, id);
            const Object* o = made_.type && node_->replica().Mine(key) ? node_->replica().Find(key) : nullptr;
            if (!o || !o->at(1).empty() || !node_->replica().Find(MakeKey(kMade, id))) continue;
            EnemyStatic st;
            st.type = made_.type;
            EnemyPose at;
            at.ms = node_->SessionMs(NowMs());
            for (int i = 0; i < 3; ++i) at.pos[i] = static_cast<i32>(made_.pos[i] * 100);
            node_->replica().Set(key, 0, &st, sizeof st);
            node_->replica().Set(key, 1, &at, sizeof at);
        }
    }
    bool Seat(u64 key, bool on) {
        ride_ = on ? key : 0;
        start_ = {};
        return Tell(kEvVehicle, SeatAsk{static_cast<u8>(on ? 2 : 3), key});
    }
    void Dark(bool on) { dark_ = on; }
    bool Beside(u64 key, bool on) { return Tell(kEvVehicle, SeatAsk{static_cast<u8>(on ? 6 : 7), key}); }
    bool Cargo(u64 id, bool take, const double* where = nullptr, int open = 0, bool deliver = false) {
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
        op.st.open = static_cast<u8>(open);
        op.st.holder = take ? node_->self() : 0;
        op.st.slot = take;
        op.st.ctype = 0;
        op.st.carrier = 0;
        op.st.order = 0;
        for (int i = 0; i < 3; ++i) op.st.pos[i] = take ? 0 : where ? where[i] : at_.pos[i] + (i == 2 ? 0.3 : 0);
        if (!take) { op.st.area = at_.area; std::fill_n(op.st.rot, 9, i16{0}); }
        if (deliver) { op.st.where = cargo::kGone; op.st.reason = cargo::kDelivered; }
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
    void Act(int phase, int bit) { phase_ = phase; bit_ = bit; }
    bool Vitals(u8 health, u8 stamina, u8 lies) {
        const u8 w[3] = {health, stamina, lies};
        const ObjKey mine = MakeKey(kVitals, MadeId(node_->self(), 0));
        return node_->replica().Create(mine) && node_->replica().Set(mine, 0, w, sizeof w);
    }
    bool Like(PlayerId who, u16 count, u8 icon) { return node_ && node_->Send(who, kEvLike, Bytes{static_cast<u8>(count), static_cast<u8>(count >> 8), icon}); }
    void Fires(bool on) { fires_ = on; }
    void Stay(bool on) { stays_ = on; }      // he alone: his double goes on without him
    void Status() const {
        std::printf("{\"n\":%d", n_);
        if (node_) {
            const Replica& r = node_->replica();
            std::printf(",\"id\":%d,\"state\":%d,\"synced\":%s,\"players\":%zu,\"refused\":%u,\"worlds\":%u,\"world_bytes\":%zu,\"likes\":[%d,%d],\"heard\":{", node_->self(), static_cast<int>(node_->state()),
                r.baseline_done() ? "true" : "false", node_->Players().size(), refused_, worlds_, world_bytes_, likes_, like_icon_);
            std::printf("},\"lines\":[%s],\"moves\":[%s],\"types\":{", List(lines_).c_str(), List(moves_).c_str());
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
    // What comes over the one he doubles, a hit or a splash, comes over him too: the resource, then the time.
    void Effect(Bytes data) {
        const double ms = node_->SessionMs(NowMs());
        std::memcpy(&data[16], &ms, sizeof ms);
        for (const PlayerId p : node_->Players()) if (p != node_->self()) node_->Send(p, kEvEffect, data);
    }
    // The one he doubles has scanned: so does he, from where he stands.
    void Scan() {
        const u8* p = reinterpret_cast<const u8*>(at_.pos);
        for (const PlayerId who : node_->Players()) if (who != node_->self()) node_->Send(who, kEvScan, Bytes(p, p + sizeof at_.pos));
    }
    // What the host's game says is to be heard of him: the id, how old it was when it came.
    void Hear(const Event& e) {
        double ms = 0;
        std::memcpy(&ms, &e.data[16], sizeof ms);
        std::string id;
        for (std::size_t i = 0; i < 16; ++i) { char b[3]; std::snprintf(b, sizeof b, "%02x", e.data[i]); id += b; }
        auto& to = e.id == kEvVoice ? lines_ : moves_;
        to.push_back("[\"" + id + "\"," + std::to_string(static_cast<int>(node_->SessionMs(NowMs()) - ms)) + "]");
        if (to.size() > 60) to.erase(to.begin());
    }
    static std::string List(const std::vector<std::string>& v) { std::string s; for (const std::string& x : v) s += (s.empty() ? "" : ",") + x; return s; }
public:
    // A line of Sam's, or a sound of his moving, by its id in 32 digits.
    bool Say(const std::string& id, bool move) {
        if (!node_ || id.size() != 32) return false;
        Bytes data(move ? 25u : 24u);           // the id, the time, and of a move that it sounds once (0): players_voice_rules.hpp
        for (std::size_t i = 0; i < 16; ++i) data[i] = static_cast<u8>(std::strtoul(id.substr(2 * i, 2).c_str(), nullptr, 16));
        const double ms = node_->SessionMs(NowMs());
        std::memcpy(&data[16], &ms, sizeof ms);
        for (const PlayerId p : node_->Players()) if (p != node_->self()) node_->Send(p, move ? kEvMoves : kEvVoice, data);
        return true;
    }

private:
    u64 World() const {
        u64 w = 0;
        if (const Object* o = node_ ? node_->replica().Find(MakeKey(kSession, 0)) : nullptr; o && o->at(0).size() == sizeof w) std::memcpy(&w, o->at(0).data(), sizeof w);
        return w;
    }
    void Fly() {
        if (!flies_) return;
        const ObjKey key = MakeKey(cargo::kCargoFlight, MadeId(node_->self(), thrown_no_));
        if (over_) { if (NowMs() > over_ + 1500) { node_->replica().Remove(key); flies_ = over_ = 0; } return; }
        const double now = node_->SessionMs(NowMs());
        if (tows_) {
            const double r = 6, speed = 2, a = (now - tow_from_) / 1000 * speed / r;
            fly_.ms = now;
            fly_.pos[0] = tow_at_[0] + r * std::sin(a);
            fly_.pos[1] = tow_at_[1] + r * (1 - std::cos(a));
            fly_.vel[0] = static_cast<float>(speed * std::cos(a));
            fly_.vel[1] = static_cast<float>(speed * std::sin(a));
        }
        for (; fly_.ms < now; fly_.ms += 1) {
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
        const bool over = tow_from_ ? !tows_ : rest_.Step(fly_.ms, fly_);
        if (!over && !way_.Due(fly_.ms, cargo::Pause(1, node_->Players().size() - 1))) return;
        const cargo::FlightWire w = way_.Tell(flies_, at_.area, fly_.ms, over);
        node_->replica().Set(key, 0, &w, w.size());
        if (over) {
            cargo::State s;                        // of a cart: tied stays tied
            over_ = NowMs();
            Cargo(flies_, false, fly_.pos, tow_from_ && Row(flies_, s) ? s.open | cargo::kUnfolded : 0);
            tow_from_ = 0;
        }
    }
    // Once the host has given him the seat: round and round, off along its nose and no faster than an engine can. While all are to stand he brakes and
    // waits at the wheel. Its height stays as it was: he knows no ground.
    void Drive() {
        const ObjKey key = MakeKey(kVehicle, ride_);
        const Object* o = ride_ ? node_->replica().Find(key) : nullptr;
        if (!o || !node_->replica().Mine(key) || o->at(1).size() != sizeof(PoseWire)) return;
        PoseWire p;
        std::memcpy(&p, o->at(1).data(), sizeof p);
        const double now = node_->SessionMs(NowMs());
        if (!start_.ms) { start_ = p; start_.ms = now; round_ = speed_ = 0; }
        const double r = 8, dt = (now - std::exchange(start_.ms, now)) / 1000;
        speed_ = g_stand ? std::max(0.0, speed_ - 5 * dt) : std::min(5.0, speed_ + 2.5 * dt);
        const double a = round_ += dt * speed_ / r, n = std::hypot(start_.r1[0], start_.r1[1]), fx = start_.r1[0] / n, fy = start_.r1[1] / n;
        const double c = std::cos(a), s = std::sin(a), x = c * fx - s * fy, y = c * fy + s * fx;   // where its nose is by now
        p.ms = now;
        p.pos[0] = start_.pos[0] + r * (s * fx - (1 - c) * fy);
        p.pos[1] = start_.pos[1] + r * (s * fy + (1 - c) * fx);
        p.vel[0] = static_cast<float>(speed_ * x);
        p.vel[1] = static_cast<float>(speed_ * y);
        if (a > 0) {
            p.r0[0] = static_cast<i16>(32767 * y); p.r0[1] = static_cast<i16>(-32767 * x); p.r0[2] = 0;
            p.r1[0] = static_cast<i16>(32767 * x); p.r1[1] = static_cast<i16>(32767 * y); p.r1[2] = 0;
        }
        p.driver = node_->self();
        p.moving = 1;
        p.controls[5] = dark_ ? 4 : 0;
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
    // What he does instead of what his double does, and whether he is to be seen then: the flags of a body's frame (players.cpp).
    PresenceWire Acts() const {
        PresenceWire w = at_;
        if (phase_ == 0xFF) return w;
        w.phase = static_cast<u8>(phase_);
        if (bit_ >= 0) w.bits[bit_ >> 6] |= 1ull << (bit_ & 63);
        return w;
    }
    void Seen(Bytes& body) const { if (phase_ != 0xFF && phase_ != static_cast<int>(Phase::world)) body[10] = 0; }
    // He stays where he is, but his game goes on: who says nothing for ten seconds is not drawn any more.
    void Still() {
        Replica& r = node_->replica();
        const PresenceWire w = Acts();
        r.Set(MakeKey(kPresence, MadeId(node_->self(), 0)), 0, &w, sizeof w);
        if (body_.size() <= 19) return;
        Bytes b = body_;
        const double ms = node_->SessionMs(NowMs());
        std::memcpy(b.data(), &ms, sizeof ms);
        Seen(b);
        r.Set(MakeKey(kBody, MadeId(node_->self(), 0)), 0, b);
    }
    // The double of the first real player: what that one is, some steps beside him.
    void Double() {
        Replica& r = node_->replica();
        if (g_stand || stays_) return Still();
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
        const PresenceWire acts = Acts();
        for (const u8 type : kDoubled) {
            const Object* o = r.Find(MakeKey(type, MadeId(who, 0)));
            const ObjKey mine = MakeKey(type, MadeId(node_->self(), 0));
            if (!o) continue;
            std::vector<Bytes> data;
            for (const Field& f : o->fields) data.push_back(f.data);
            if (type == kPresence) std::memcpy(data[0].data(), &acts, sizeof acts);
            if (type == kLook) { const std::string_view model = std::array{"sam", "tomorrow", "fragile_coat", "higgs"}[static_cast<std::size_t>(n_) % 4]; data[0].assign(model.begin(), model.end()); }
            if (type == kBody && data[0].size() > 19) {      // time, area, flags, then the place in millimetres
                for (int i = 0; i < 2; ++i) {
                    i32 mm;
                    std::memcpy(&mm, &data[0][11 + 4 * i], 4);
                    mm += static_cast<i32>((i ? dy : dx) * 1000);
                    std::memcpy(&data[0][11 + 4 * i], &mm, 4);
                }
                body_ = data[0];
                Seen(data[0]);
            }
            if (!r.Create(mine)) continue;
            for (unsigned f = 0; f < data.size(); ++f) if (!data[f].empty() || !r.Find(mine)->at(f).empty()) r.Set(mine, f, data[f]);
        }
        Things(r, who, kPlaced, 0, offsetof(throws::Launch, from), dx, dy);
        Things(r, who, kProp, 1, offsetof(props::PlaceWire, pos), dx, dy);
    }
    // What lies there or flies of the one he doubles, as often as there are: the same beside it. at: where the place is in that field.
    void Things(Replica& r, PlayerId who, u8 type, unsigned field, std::size_t at, double dx, double dy) {
        std::map<ObjKey, std::vector<Bytes>> his;
        std::vector<ObjKey> gone;
        const auto beside = [&](u64 id) { return MakeKey(type, MadeId(node_->self(), static_cast<u32>(id))); };
        r.ForEach(type, [&](const Object& o) {
            if (MadeBy(o.key) == who) for (const Field& f : o.fields) his[beside(KeyId(o.key))].push_back(f.data);
        });
        r.ForEach(type, [&](const Object& o) { if (MadeBy(o.key) == node_->self() && !his.contains(o.key)) gone.push_back(o.key); });
        for (const ObjKey k : gone) r.Remove(k);
        for (auto& [key, data] : his) {
            if (data[field].size() < at + 2 * sizeof(double) || !r.Create(key)) continue;
            double place[2];
            std::memcpy(place, data[field].data() + at, sizeof place);
            place[0] += dx;
            place[1] += dy;
            std::memcpy(data[field].data() + at, place, sizeof place);
            for (unsigned f = 0; f < data.size(); ++f) r.Set(key, f, data[f]);
        }
    }
    int n_;
    NodeConfig config_;
    std::unique_ptr<UdpTransport> udp_;
    std::unique_ptr<Node> node_;
    PresenceWire at_;
    Bytes body_;                                   // his last frame
    u64 next_ = 0, next_mark_ = 0, next_beat_ = 0;
    u64 watch_slot_ = 0;
    u8 watch_ = 0, wish_ = 0, beat_ = 0;      // the scene he is in, and that his game goes on
    PlayerId double_ = kNobody;
    bool fires_ = false, stays_ = false;
    std::vector<std::string> lines_, moves_;
    int phase_ = 0xFF, bit_ = -1, likes_ = 0, like_icon_ = 0;
    u32 asked_ = 0, refused_ = 0, paid_ = 0, worlds_ = 0;
    u32 stored_ = 0;
    std::pair<u16, Bytes> said_;
    std::size_t world_bytes_ = 0;
    u32 run_ = static_cast<u32>(NowMs()) * 31 + static_cast<u32>(n_);
    u64 ride_ = 0, flies_ = 0, over_ = 0;
    std::map<u64, u16> sees_;                      // enemies in his game
    MadeAsk made_;                                 // the last his game made
    bool told_ = false;
    u32 thrown_no_ = 0;
    bool tows_ = false;
    double tow_from_ = 0, tow_at_[3]{};      // since when, and where the cart stood
    cargo::Moment fly_;
    cargo::Rest rest_;
    cargo::Tale way_;
    PoseWire start_;
    double round_ = 0, speed_ = 0;                 // how far round he is, how fast he drives
    bool dark_ = false;
};

static int HostWithoutGame(char** a) {
#pragma pack(push, 1)
    struct Head { u8 spot[37]; u8 from[16]{}; u32 size = 0; } h{};       // WorldHead in transfer.cpp: the spot's own head, then "all of it is here"
#pragma pack(pop)
    std::ifstream f(a[5], std::ios::binary);
    Bytes world((std::istreambuf_iterator<char>(f)), {});
    if (world.size() < sizeof h.spot) return std::printf("no spot: %s\n", a[5]), 2;
    std::memcpy(h.spot, world.data(), sizeof h.spot);
    world.erase(world.begin(), world.begin() + sizeof h.spot);
    world.insert(world.begin(), reinterpret_cast<const u8*>(&h), reinterpret_cast<const u8*>(&h + 1));
    NodeConfig c;
    c.host = true;
    c.secret = a[3];
    c.name = "host";
    c.build = ST2_VERSION;
    c.game = a[4];
    UdpTransport udp(static_cast<u16>(std::atoi(a[2])), true);
    Node node(udp, c, Random, [](const std::string& s) { std::fprintf(stderr, "%s\n", s.c_str()); });
    for (const Shape& s : kShapes) {
        TypeInfo t;
        t.fields = s.fields;
        t.players_create = t.dies_with_owner = s.made;
        t.interval_ms = 50;
        node.replica().Register(s.type, t);
    }
    const ObjKey plays = MakeKey(kSession, 0), here = MakeKey(kPresence, MadeId(kHost, 0));
    PresenceWire w;
    w.area = 200;
    w.phase = static_cast<u8>(Phase::world);
    w.flags = kInSession;
    std::mutex m;
    bool run = true;
    u32 asked = 0;
    std::vector<Event> heard;
    std::thread ticks([&] {
        for (;; std::this_thread::sleep_for(std::chrono::milliseconds(3))) {
            std::lock_guard l(m);
            if (!run) return;
            node.Tick(NowMs());
            node.replica().TakeChanges();
            node.replica().Create(plays);
            node.replica().Set(plays, 0, h.spot + 12, 8);                // its world
            node.replica().Create(here);
            node.replica().Set(here, 0, &w, sizeof w);
            for (const Event& e : node.TakeEvents()) {
                if (e.id == kEvSaveAsk) { ++asked; node.Send(e.from, kEvSave, world, Chan::bulk); }
                if (e.id >= kEvShelter && e.id <= kEvSigns) heard.push_back(e);
            }
        }
    });
    // put <key> <its field> | drop <key> | tell <player> <event> <data> | heard | load | anything else: who is there. All but the player in hex.
    const auto bytes = [](const std::string& hex) {
        Bytes b;
        for (std::size_t i = 0; i + 1 < hex.size(); i += 2) b.push_back(static_cast<u8>(std::strtoul(hex.substr(i, 2).c_str(), nullptr, 16)));
        return b;
    };
    for (std::string what; std::cin >> what;) {
        std::string x, y, z;
        if (what == "put" || what == "drop" || what == "tell") std::cin >> x;
        if (what == "put" || what == "tell") std::cin >> y;
        if (what == "tell") std::cin >> z;
        std::lock_guard l(m);
        const ObjKey key = std::strtoull(x.c_str(), nullptr, 16);
        if (what == "put") { node.replica().Create(key); node.replica().Set(key, 0, bytes(y)); }
        if (what == "drop") node.replica().Remove(key);
        if (what == "load") { ++h.spot[12]; world[12] = h.spot[12]; }        // the host has loaded: the same save, as another world
        if (what == "tell") node.Send(static_cast<PlayerId>(std::atoi(x.c_str())), static_cast<u16>(std::strtoul(y.c_str(), nullptr, 16)), bytes(z));
        if (what == "heard") {
            std::printf("{\"ok\":true,\"heard\":[");
            for (std::size_t i = 0; i < heard.size(); ++i) {
                std::printf("%s{\"from\":%d,\"event\":%d,\"data\":\"", i ? "," : "", heard[i].from, heard[i].id);
                for (const u8 b : heard[i].data) std::printf("%02x", b);
                std::printf("\"}");
            }
            std::printf("]}\n");
            std::fflush(stdout);
            heard.clear();
            continue;
        }
        std::printf("{\"ok\":true,\"asked\":%u,\"players\":[", asked);
        const char* comma = "";
        for (const PeerStatus& p : node.Status()) {
            std::printf("%s{\"id\":%d,\"name\":\"%s\",\"state\":%d}", comma, p.id, p.name.c_str(), static_cast<int>(p.state));
            comma = ",";
        }
        std::printf("]}\n");
        std::fflush(stdout);
    }
    { std::lock_guard l(m); run = false; }
    ticks.join();
    node.Close(NowMs());
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 6 && !std::strcmp(argv[1], "host")) return HostWithoutGame(argv);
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
        if (what == "pay" || what == "payall" || what == "act" || what == "vitals" || what == "like") std::cin >> category >> crystals;
        float place[3]{};
        if (what == "see") std::cin >> category;
        u32 first = 0, seq = 0;
        std::string body;
        if (what == "word") std::cin >> first >> seq >> body;      // word <n> <event, hex> <first open number> <number> <what follows, hex>
        i32 change[6]{};
        if (what == "store") for (i32& x : change) std::cin >> x;
        if (what == "made") std::cin >> category >> place[0] >> place[1] >> place[2];
        const u64 key = std::strtoull(id.c_str(), nullptr, 16);
        std::lock_guard l(m);
        if (what == "stand") {
            g_stand = n != 0;
            std::printf("{\"ok\":true}\n");
        } else if (what == "status") {
            std::printf("{\"ok\":true,\"phantoms\":[");
            for (std::size_t i = 0; i < all.size(); ++i) { if (i) std::printf(","); all[i]->Status(); }
            std::printf("]}\n");
        } else if (what == "object") {
            std::printf("{\"ok\":true,\"data\":\"%s\"}\n", n >= 1 && n <= all.size() ? all[n - 1]->Data(key).c_str() : "");
        } else if (what == "row") {
            cargo::State s;
            if (n >= 1 && n <= all.size() && all[n - 1]->Row(key, s))
                std::printf("{\"ok\":true,\"where\":%d,\"holder\":%d,\"slot\":%d,\"ctype\":%d,\"carrier\":\"%llx\",\"open\":%d,\"pos\":[%.2f,%.2f,%.2f]}\n", s.where, s.holder, s.slot, s.ctype,
                    static_cast<unsigned long long>(s.carrier), s.open, s.pos[0], s.pos[1], s.pos[2]);
            else std::printf("{\"ok\":false}\n");
        } else {
            bool ok = n >= 1 && n <= all.size();
            if (ok) {
                Phantom& p = *all[n - 1];
                if (what == "leave" || what == "crash") p.Leave(what == "leave");
                else if (what == "join") p.Join();
                else if (what == "take" || what == "drop") ok = p.Cargo(key, what == "take");
                else if (what == "hand") ok = p.Cargo(key, false, nullptr, 0, true);
                else if (what == "throw") ok = p.Throw(key);
                else if (what == "tow" || what == "untow") ok = p.Tow(key, what == "tow");
                else if (what == "fold" || what == "unfold" || what == "tie") ok = p.Cart(key, what == "fold" ? 0 : what == "tie" ? cargo::kUnfolded | cargo::kTied : cargo::kUnfolded);
                else if (what == "fire") p.Fires(key != 0);
                else if (what == "stay") p.Stay(key != 0);
                else if (what == "start" || what == "cancel") ok = p.Order(key, what == "start" ? 1 : 3);
                else if (what == "pay") ok = p.Pay(static_cast<u32>(key), static_cast<u8>(category), crystals);
                else if (what == "store") ok = p.Store(static_cast<u32>(key), change);
                else if (what == "word") ok = p.Word(static_cast<u16>(key), first, seq, body);
                else if (what == "payall") ok = p.Pay(static_cast<u32>(key), static_cast<u8>(category), crystals, true);
                else if (what == "road") ok = p.Road(key);
                else if (what == "again") ok = p.Again();
                else if (what == "act") p.Act(static_cast<int>(key), category);
                else if (what == "vitals") ok = p.Vitals(static_cast<u8>(key), static_cast<u8>(category), static_cast<u8>(crystals));
                else if (what == "like") ok = p.Like(static_cast<PlayerId>(key), static_cast<u16>(category), static_cast<u8>(crystals));
                else if (what == "watch") ok = p.Watch(static_cast<u8>(key >> 4 & 15), key & 1, key & 2, key >> 8);
                else if (what == "ask") ok = p.Ask(id);
                else if (what == "seat" || what == "left") ok = p.Seat(key, what == "seat");
                else if (what == "dark") p.Dark(key != 0);
                else if (what == "beside" || what == "unbeside") ok = p.Beside(key, what == "beside");
                else if (what == "say" || what == "move") ok = p.Say(id, what == "move");
                else if (what == "see") p.See(key, static_cast<u16>(category));
                else if (what == "made") ok = p.Made(id, static_cast<u8>(category), place);
                else if (what == "model") p.Model(id);
                else if (what == "twin") p.As(key);
                else if (what == "world") ok = p.AskWorld();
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
