// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The monorail's trains. Research: docs/re/world.md 4.
//
// Every game runs its own trains, all by the same rules, from the moment its area was loaded: so they are only out of step. One player's count
// for everybody in his area, the lowest number's. In the other games a train is put to where his is when nobody can see it, and otherwise its
// time runs a little faster or slower until it is there.
//
// Off unless st2.ini says so for everybody ([trains] on=1): no two games were seen with it.
#include "world_common.hpp"
#include "world_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;

constexpr double kInSight = 400;                // metres
constexpr float kJump = 15;                     // seconds behind or ahead: less is made up on the way
constexpr u64 kEvery = 1000, kStale = 4000;     // ms

bind::Fn<void(u8* train, float dt)> Move{"trains", "Train_Move"};
bind::Fn<void(u8* train, float distance)> Place{"trains", "Train_Place"};
bind::Fn<u64(u8* train)> Route{"trains", "Train_Route"};

#pragma pack(push, 1)
struct HeadWire { double ms = 0; u16 area = 0; };
struct TrainWire {
    u8 line = 0, backwards = 0;
    i16 stop = 0;                               // the next one
    Train t;
    float pos[3]{};
};
#pragma pack(pop)
constexpr unsigned kParts = 4;                   // fields, each with as many trains as fit
constexpr std::size_t kPerPart = (kMaxField - sizeof(HeadWire)) / sizeof(TrainWire);

struct Mine {
    TrainWire w;
    float round = 0, cruise = 1;
    bool special = false;                       // it stands for good, or carries somebody's goods or a passenger to a stop
    u64 seen_ms = 0;
    float pace = 1, behind = 0;
    int stop = -1;                              // to be put there: the stop, the distance
    float to = 0;
};
std::mutex g_mutex;
std::map<u8*, Mine> g_trains;                   // by the game's component. Only trains whose update still runs
std::atomic<bool> g_follow{false};
std::atomic<u64> g_held_ms{0};                  // for tests: until then they all but stand, as in a menu
decltype(Move)::Ptr o_move = nullptr;

void Read(u8* c, Mine& m) {
    TrainWire& w = m.w;
    w.line = At<u8>(c, 0x330);
    w.backwards = At<u8>(c, 0x100) != 0;
    w.stop = static_cast<i16>(At<i32>(c, 0x128));
    w.t = {static_cast<float>(At<double>(c, 0xA0)), At<float>(c, 0x1AC), At<float>(c, 0x258)};
    for (int i = 0; i < 3; ++i) w.pos[i] = static_cast<float>(At<double>(c, 0xC0 + 8u * static_cast<unsigned>(i)));
    m.special = At<u8>(c, 0x15E) || At<u8>(c, 0x1B0) || At<u8>(c, 0x1B3) || At<u8>(c, 0x25C);
    const u8* kind = At<u8*>(c, 0x30);
    m.cruise = kind ? At<float>(const_cast<u8*>(kind), 0x5C) * (w.line >= 100 && w.line <= 103 ? 2 : 1) : 1;
    const i32 n = At<i32>(c, 0x108), first = At<i32>(c, 0x12C), last = At<i32>(c, 0x130);
    const float* stops = At<float*>(c, 0x110);
    m.round = stops && first >= 0 && last >= 0 && first < n && last < n && first != last ? std::fabs(stops[last] - stops[first]) : static_cast<float>(At<double>(c, 0xA8));
}
// The game may move its trains on several threads at once.
void OnMove(u8* c, float dt) {
    float pace = 1, to = 0;
    int stop = -1;
    {
        std::lock_guard l(g_mutex);
        if (const auto i = g_trains.find(c); i != g_trains.end() && g_follow) {
            pace = i->second.pace;
            to = i->second.to;
            stop = std::exchange(i->second.stop, -1);
        }
    }
    if (NowMs() < g_held_ms) { pace = 0.01f; stop = -1; }
    if (stop >= 0 && stop < At<i32>(c, 0x108) && !At<u8>(c, 0x15E)) {      // as the game does it at the end of a line
        Place(c, to);
        At<i32>(c, 0x128) = stop;
        Route(c);
    }
    o_move(c, dt * pace);
    std::lock_guard l(g_mutex);
    Mine& m = g_trains[c];
    Read(c, m);
    m.seen_ms = NowMs();
}

class Trains : public Feature {
public:
    Trains() : Feature("trains", 44) {}
    void Types() override {
        TypeInfo t;
        t.fields = kParts;
        t.players_create = t.dies_with_owner = true;
        t.interval_ms = 250;
        session::Define(kTrain, "train", t);
    }
    void Setup() override {
        if (!g_set.on("trains.on", false)) { state = FeatureState::off; return; }
        ready_ = Place && Route && hook::Install(Move, &OnMove, &o_move);
        if (!ready_) { state = FeatureState::degraded; Note("a function is missing: every game's monorail runs by itself"); }
    }
    void Stopped() override { g_follow = false; }

    void After(float) override {
        if (!ready_ || !session::Up()) { g_follow = false; return; }
        const u64 now = NowMs();
        if (now < next_ms_) return;
        next_ms_ = now + 250;
        std::lock_guard l(g_mutex);
        std::erase_if(g_trains, [&](const auto& t) { return now - t.second.seen_ms > 1000; });
        if (!Acting()) { g_follow = false; return; }
        PlayerId counts = session::Self();
        bool alone = true;
        for (const PlayerId p : session::Players()) {
            PresenceWire w;
            if (p == session::Self() || !Present(p) || !PresenceOf(p, w) || w.area != g_world.area) continue;
            alone = false;
            counts = std::min(counts, p);
        }
        by_ = counts;
        g_follow = counts != session::Self();
        if (g_follow) Follow(counts);
        else if (!alone && now >= next_tell_) { next_tell_ = now + kEvery; Tell(); }
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (a.size() > 1 && a[0] == "hold") { g_held_ms = NowMs() + 1000ull * std::min(60ul, std::strtoul(a[1].c_str(), nullptr, 10)); return Ok(); }
        if (!a.empty() && a[0] != "state") return Fail("state | hold <seconds>");
        std::lock_guard l(g_mutex);
        std::vector<Mine> v;
        for (const auto& [c, m] : g_trains) v.push_back(m);
        std::sort(v.begin(), v.end(), [](const Mine& x, const Mine& y) { return std::tuple(x.w.line, x.w.backwards, x.w.t.at) < std::tuple(y.w.line, y.w.backwards, y.w.t.at); });
        return Ok("\"trains\":" + JsonList(v, [](const Mine& m) {
            return Json().Int("line", m.w.line).Bool("backwards", m.w.backwards).Int("stop", m.w.stop).Num("at", m.w.t.at, 1).Num("speed", m.w.t.speed, 1).Num("waited", m.w.t.waited, 1)
                .Num("x", m.w.pos[0], 0).Num("y", m.w.pos[1], 0).Num("z", m.w.pos[2], 0).Num("round", m.round, 0).Num("cruise", m.cruise, 1).Bool("special", m.special).Num("pace", m.pace, 2).Num("behind", m.behind, 1).Object();
        }) + "," + Json().Int("by", by_).Bool("follows", g_follow).Fields());
    }

private:
    void Tell() {
        const HeadWire h{session::Ms(), g_world.area};
        const ObjKey key = MakeKey(kTrain, MadeId(session::Self(), 0));
        session::Create(key);
        auto next = g_trains.begin();
        for (unsigned f = 0; f < kParts; ++f) {
            Bytes b(sizeof h);
            std::memcpy(b.data(), &h, sizeof h);
            for (std::size_t n = 0; n < kPerPart && next != g_trains.end(); ++n, ++next) {
                const auto* p = reinterpret_cast<const u8*>(&next->second.w);
                b.insert(b.end(), p, p + sizeof(TrainWire));
            }
            if (f && b.size() == sizeof h) b.clear();
            session::Set(key, f, b.data(), b.size());
        }
    }
    void Follow(PlayerId who) {
        for (auto& [c, m] : g_trains) { m.pace = 1; m.behind = 0; }
        session::Update u;
        if (!session::Get(MakeKey(kTrain, MadeId(who, 0)), u)) return;
        std::map<std::pair<u8, u8>, std::pair<std::vector<Mine*>, std::vector<TrainWire>>> lines;
        for (const Bytes& b : u.data) {
            HeadWire h;
            if (b.size() < sizeof h) continue;
            std::memcpy(&h, b.data(), sizeof h);
            const double age = session::Ms() - h.ms;
            if (h.area != g_world.area || (b.size() - sizeof h) % sizeof(TrainWire) || !(age > -1000 && age < kStale)) return;      // he is in a menu, or loads
            const float late = static_cast<float>(std::max(age, 0.) / 1000);
            for (std::size_t at = sizeof h; at < b.size(); at += sizeof(TrainWire)) {
                TrainWire w;
                std::memcpy(&w, b.data() + at, sizeof w);
                if (!(std::fabs(w.t.at) < 1e6f) || !(std::fabs(w.t.speed) < 1e3f) || !(std::fabs(w.t.waited) < 1e6f)) return;      // what comes of them is a train's step in time: never beyond all numbers
                if (w.t.speed > 0) w.t.at = Later(w.t, w.backwards, late); else w.t.waited += late;
                lines[{w.line, w.backwards}].second.push_back(w);
            }
        }
        for (auto& [c, m] : g_trains) lines[{m.w.line, m.w.backwards}].first.push_back(&m);
        for (auto& [line, both] : lines) {
            auto& [mine, theirs] = both;
            if (mine.empty()) continue;
            std::vector<Train> a, z;
            for (const Mine* m : mine) a.push_back(m->w.t);
            for (const TrainWire& w : theirs) z.push_back(w.t);
            const std::vector<int> same = SameTrains(a, z, mine[0]->round, line.second);
            if (same.empty()) { ++counters["other_number"]; continue; }
            for (std::size_t i = 0; i < mine.size(); ++i) {
                Mine& m = *mine[i];
                const TrainWire& w = theirs[static_cast<std::size_t>(same[i])];
                m.behind = Behind(m.w.t, w.t, m.round, line.second, m.cruise);
                m.pace = TrainPace(m.behind, Away(m.w.pos) < 30);
                if (std::fabs(m.behind) > kJump && !m.special && Away(m.w.pos) > kInSight && Away(w.pos) > kInSight) { m.stop = w.stop; m.to = w.t.at; ++counters["put"]; }
            }
        }
    }
    static double Away(const float* p) { return std::hypot(p[0] - g_world.pos[0], p[1] - g_world.pos[1], p[2] - g_world.pos[2]); }

    u64 next_ms_ = 0, next_tell_ = 0;
    int by_ = -1;
    bool ready_ = false;
} g_feature;
} // namespace
} // namespace st2
