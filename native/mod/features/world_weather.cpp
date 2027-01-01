// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The weather, the time of day and earthquakes. Research: docs/re/world.md 6-8.
//
// The game's forecast is a table per layer (0 elsewhere, 1 Mexico, 2 Australia) of 64 regions, rolled every ten minutes by a hash of the
// clock; only a player-dependent flag makes two games drift apart. One player rolls a layer: the host, or where the host is not, the
// lowest number that is there. Everybody else in the layer holds that player's table and clock. The time of day is always the host's.
#include "rate.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using namespace shared_world;

constexpr u16 kEvQuake = 142, kEvSlide = 149;
constexpr unsigned kLayers = 3, kPerField = 16;
constexpr u64 kTimeId = 0x100;
constexpr float kGrace = 6;               // a follower rolls by itself only this long after the next slot should have come

bind::Var<u8*> Mgr{"weather", "WeatherManagerPtr"};
bind::Var<u8*> GameModule{"weather", "g_GameModule"};
bind::Var<u8*> Gimmicks{"weather", "GimmickManagerPtr"};
bind::Fn<void(i16 area, u8 region, u8 type)> SetRegionState{"weather", "Weather_SetRegionState"};
bind::Fn<int(u8* mgr, const double* pos)> RegionAt{"weather", "Weather_RegionAt"};
bind::Fn<float(u8* mgr, const double* pos)> ValueAt{"weather", "Weather_ValueAt"};
bind::Fn<void(u8* time, float seconds)> TimeAdvance{"weather", "Time_Advance"};
bind::Fn<void(u8* time, float hour, float seconds)> TimeSet{"weather", "Time_Set"};
bind::Fn<void(u8* event, float dt)> SceneTimeStart{"weather", "TimeEvent_Start"};
bind::Fn<void(u8* event, u32 how, float dt)> SceneTimeEnd{"weather", "TimeEvent_End"};
bind::Fn<void(u8* event)> SceneTimeLapse{"weather", "TimeEvent_Lapse"};
bind::Fn<u64(u8* quake, const Guid* resource, u8 flag)> QuakeStart{"weather", "Earthquake_Start"};
bind::Fn<void(const Guid* resource, u8 flag)> QuakeScript{"weather", "Earthquake_ScriptStart"};
bind::Fn<void(const double* pos, float radius, u8* sound, u8 one, u8 two, u8 three, u8 four)> ActivatePhysics{"slides", "Gimmick_ActivatePhysics"};

#pragma pack(push, 1)
struct HeadWire {
    ClockWire clock;
    float start = 0, slot = 0;
    u64 mask = 0;
    u8 mission = 0;        // bits set by missions
};
struct RegionWire {
    i32 state = 0;
    float start = 0, end = 0;
    u8 forecast[32]{};
    u8 raining = 0;        // the extra rain window, coarse: every game runs it smoothly by itself
    u8 level = 0;
    u8 flags = 0;
    u8 pad = 0;
    float until = 0;
};
struct QuakeWire { Guid id; u8 flag; u16 area; };
struct SlideWire { double pos[3]; float radius; u16 area; u8 kinds; };      // kinds: a bit for each of the four
#pragma pack(pop)
static_assert(sizeof(RegionWire) * kPerField <= kMaxField);

struct Entry {             // the game's, 0x60 bytes
    i32 state; float start, end;
    u8 forecast[32], shown[32];
    i32 raining; float level, until; u32 flags, more;
};
static_assert(sizeof(Entry) == 0x60);
Entry* Entries(u8* m, int layer) { return &At<Entry>(m, 0x8C0) + layer * 64; }
int LayerOf(u8* m) { const int l = At<i32>(m, 0x68C0); return l >= 0 && l < static_cast<int>(kLayers) ? l : -1; }

void Read(const Entry& e, RegionWire& w) {
    w.state = e.state; w.start = e.start; w.end = e.end;
    std::memcpy(w.forecast, e.forecast, 32);
    w.raining = e.raining != 0;
    w.level = static_cast<u8>(std::lround(std::clamp(e.level, 0.f, 1.f) * 4));
    w.flags = e.flags & 1;
    w.until = std::round(e.until / 60) * 60;
}
// Only what differs, so that this may run every frame.
bool Write(Entry& e, const RegionWire& w) {
    bool changed = false;
    auto put = [&](auto& a, const auto& b) { if (std::memcmp(&a, &b, sizeof a) != 0) { std::memcpy(&a, &b, sizeof a); changed = true; } };
    put(e.state, w.state); put(e.start, w.start); put(e.end, w.end); put(e.forecast, w.forecast);
    if ((e.raining != 0) != (w.raining != 0)) { e.raining = w.raining; changed = true; }
    const float level = w.level / 4.f;
    if (std::fabs(e.level - level) > 0.3f) { e.level = level; changed = true; }
    if (std::fabs(e.until - w.until) > 90) e.until = w.until;
    e.flags = (e.flags & ~1u) | (w.flags & 1);
    return changed;
}
bool Sane(const ClockWire& c) { return std::fabs(c.v) < 1e9 && std::fabs(c.ms) < 1e15 && c.rate >= 0 && c.rate < 1e5f; }
bool Sane(const HeadWire& h) { return Sane(h.clock) && std::isfinite(h.start) && h.slot >= 60 && h.slot <= 86400; }
// The game looks the state up in a table without asking whether there is such a line (0x141ef3669). It has 14 kinds of weather.
bool Sane(const RegionWire& w) {
    constexpr int kKinds = 14;
    return w.state >= 0 && w.state < kKinds && std::all_of(w.forecast, w.forecast + 32, [](u8 f) { return f < kKinds; }) && w.level <= 4 &&
           std::isfinite(w.start) && std::isfinite(w.end) && std::isfinite(w.until);
}

// ---- the detours
std::atomic<bool> g_follow_time{false};    // a guest's own game no longer moves its clock
std::atomic<bool> g_scene_hour{false};     // a scene has set the clock, and plays: its hour is this game's own, also what the story's scripts make of it meanwhile
std::atomic<u64> g_scene_ms{0};            // when one last did
std::atomic<int> g_quake_mode{0};          // 0 leave alone, 1 tell the others, 2 only the one who decides for this area may start one
thread_local bool g_replay = false;
std::mutex g_quake_mutex;
// Avalanches and falling rocks: a script of the level sets all loose things around a place moving, when a player comes near. The other games have the
// same things at the same place, but nobody near them, and the game does not even remember the pieces as broken. So the call itself is told.
std::atomic<bool> g_slides_on{false};
std::vector<SlideWire> g_slides;                 // with the lock of the quakes
decltype(ActivatePhysics)::Ptr o_activate = nullptr;
void OnActivate(const double* pos, float radius, u8* sound, u8 one, u8 two, u8 three, u8 four) {
    if (g_slides_on && !g_replay && pos && std::isfinite(radius)) {
        SlideWire w{{pos[0], pos[1], pos[2]}, radius, 0, static_cast<u8>((one ? 1 : 0) | (two ? 2 : 0) | (three ? 4 : 0) | (four ? 8 : 0))};
        std::lock_guard l(g_quake_mutex);
        if (g_slides.size() < 16) g_slides.push_back(w);
    }
    o_activate(pos, radius, sound, one, two, three, four);
}
std::vector<QuakeWire> g_quakes;
void (*o_advance)(u8*, float) = nullptr;
u64 (*o_quake)(u8*, const Guid*, u8) = nullptr;

void (*o_scene_start)(u8*, float) = nullptr;
void (*o_scene_end)(u8*, u32, float) = nullptr;
void (*o_scene_lapse)(u8*) = nullptr;

// The game's callers know that its function leaves most registers alone, and use rcx, r10 and r11 after the call: nothing but these two looks here.
void OnAdvance(u8* t, float seconds) { if (!g_follow_time || g_scene_hour) o_advance(t, seconds); }
void ByScene() { g_scene_ms = NowMs(); g_scene_hour = true; }
void OnSceneStart(u8* e, float dt) { ByScene(); o_scene_start(e, dt); }
void OnSceneEnd(u8* e, u32 how, float dt) { ByScene(); o_scene_end(e, how, dt); }
void OnSceneLapse(u8* e) { ByScene(); o_scene_lapse(e); }
u64 OnQuake(u8* q, const Guid* id, u8 flag) {
    const int mode = g_quake_mode;
    const Guid g = *id;
    const bool skip = mode == 2 && !g_replay;
    const u64 r = skip ? 0 : o_quake(q, id, flag);
    if (mode && !g_replay && (skip || (r & 0xFF))) {
        std::lock_guard l(g_quake_mutex);
        if (g_quakes.size() < 8) g_quakes.push_back({g, flag, 0});
    }
    return r;
}

class Weather : public Feature {
public:
    Weather() : Feature("weather", 40) {}
    void Types() override {
        TypeInfo t;
        t.fields = 1 + 64 / kPerField;
        t.players_create = true;           // made(player, 0): which layer that player is in
        t.interval_ms = 100;
        session::Define(kWeather, "weather", t);
        session::OnEvent(kEvQuake, false, [this](PlayerId from, Reader& r) { Quake(from, r); });
        session::OnEvent(kEvSlide, false, [this](PlayerId from, Reader& r) { Slide(from, r); });
    }
    void Setup() override {
        hook::Install(TimeAdvance, &OnAdvance, &o_advance);
        hook::Install(QuakeStart, &OnQuake, &o_quake);
        if (g_set.on("weather.slides", true) && !(bind::Missing("slides").empty() && hook::Install(ActivatePhysics, &OnActivate, &o_activate))) Feature::Note("avalanches stay each game's own");
        const bool scenes = hook::Install(SceneTimeStart, &OnSceneStart, &o_scene_start) & hook::Install(SceneTimeEnd, &OnSceneEnd, &o_scene_end) &
                            hook::Install(SceneTimeLapse, &OnSceneLapse, &o_scene_lapse);
        if (!o_advance) o_advance = TimeAdvance.ptr();
        if (!o_quake || !scenes) state = FeatureState::degraded;
    }
    void Stopped() override { g_follow_time = false; g_quake_mode = 0; g_slides_on = false; }
    void SessionStart() override {
        session::Create(MakeKey(kWeather, MadeId(session::Self(), 0)));
        clock_.Reset();
        hours_.Reset();
        serial_ = 0;
        time_ = {};                        // the clock of another session says nothing
        asked_ms_ = 0;
        head_.assign(kLayers, {});
        for (auto& r : regions_) r.assign(64, {});
        for (const session::Update& u : session::All(kWeather)) Take(u);
    }

    void Before(float) override {
        for (const session::Update& u : session::Updates(kWeather)) if (!u.removed) Take(u);
        const bool acting = Acting() && Mgr && *Mgr;
        const bool guest = acting && session::Guest();
        g_follow_time = guest && time_.ms > 0;
        if (!acting) g_quake_mode = 0;
        else if (const u64 now = NowMs(); !g_quake_mode || now >= next_decider_ || serial_ != g_world.serial) {
            next_decider_ = now + 250;
            g_quake_mode = Decider() == session::Self() ? 1 : 2;
        }
        if (!acting) { following_ = false; return; }
        if (g_follow_time && !SceneHour()) FollowTime();
        FollowWeather();
        serial_ = g_world.serial;
    }

    void After(float) override {
        if (!session::Up()) return;
        SendQuakes();
        g_slides_on = o_activate && Acting();
        SendSlides();
        const u64 now = NowMs();
        if (now < next_) return;
        next_ = now + 250;
        u8* m = Mgr ? *Mgr : nullptr;
        const bool acting = Acting() && m;
        const int layer = acting ? LayerOf(m) : -1;
        session::Create(MakeKey(kWeather, MadeId(session::Self(), 0)));   // the host may have cleared it away after a lost connection
        session::Put(MakeKey(kWeather, MadeId(session::Self(), 0)), 0, static_cast<u8>(layer));
        if (session::Host()) Assign();
        const double t = session::Ms();
        if (!acting) {
            // The host's sun stands while he loads: so does everybody's.
            if (session::Host() && hours_.Stop(t)) session::Put(MakeKey(kWeather, kTimeId), 0, hours_.wire);
            clock_.Reset();
            hours_.Reset();
            return;
        }
        if (session::Host()) {
            const ObjKey key = MakeKey(kWeather, kTimeId);
            session::Create(key);
            // The hour of a scene is only for who watches it, and their games set it themselves. For the others the sun stands meanwhile.
            if (SceneHour()) { if (hours_.Stop(t)) session::Put(key, 0, hours_.wire); }
            else if (u8* tm = Time(); tm && hours_.Sample(Hours(tm), t, 0.01, 1)) { session::Put(key, 0, hours_.wire); ++counters["time_sent"]; }
        }
        // A layer that changed hands with the load that brought us here is ours only after that player's last word was applied.
        if (layer < 0 || !session::Mine(MakeKey(kWeather, static_cast<u64>(layer)))) { clock_.Reset(); return; }
        Publish(m, layer, t);
    }

    std::string Command(const std::vector<std::string>& a) override {
        const std::string c = a.empty() ? "state" : a[0];
        u8* m = Mgr ? *Mgr : nullptr;
        u8* tm = Time();
        if (!m || !tm) return Fail("no world");
        const int layer = LayerOf(m);
        const bool mine = !session::Up() || (layer >= 0 && session::Mine(MakeKey(kWeather, static_cast<u64>(layer))));
        if (c == "state") return Ok(State(m, tm, layer, mine));
        if (c == "hash") return Ok(Json().Raw("hash", Hex(LocalHash(m, layer))).Num("hour", Hours(tm), 3).Fields());
        if (c == "regions") {
            std::string s;
            for (unsigned i = 0; i < 64 && layer >= 0; ++i) {
                if (!(At<u64>(m, 0x58) >> i & 1)) continue;
                const Entry& e = Entries(m, layer)[i];
                std::string f;
                for (int k = 0; k < 8; ++k) f += static_cast<char>('0' + std::min<int>(e.shown[k], 9));
                s += (s.empty() ? "" : ",") + Json().Int("i", i).Int("state", e.state).Num("start", e.start, 0).Num("end", e.end, 0).Str("next8", f).Int("rain", e.raining).Num("level", e.level).Int("flags", e.flags).Object();
            }
            return Ok("\"regions\":[" + s + "]");
        }
        if (c == "time" && a.size() == 2) {
            if (session::Guest()) return Fail("the host's clock counts");
            const float h = std::strtof(a[1].c_str(), nullptr);
            if (!(h >= 0 && h < 24)) return Fail("hour 0..24");
            TimeSet(tm, h, 0);
            return Ok(Json().Num("hour", Hours(tm), 3).Fields());
        }
        if (c == "set" && a.size() >= 2) {   // set <type> [region]: what missions do; type 0..13
            if (!mine) return Fail("another player rolls this layer");
            const int type = std::atoi(a[1].c_str()), region = a.size() > 2 ? std::atoi(a[2].c_str()) : RegionAt(m, g_world.pos);
            if (type < 0 || type > 13 || region < 0 || region > 63) return Fail("set <type 0..13> [region 0..63]");
            SetRegionState(static_cast<i16>(g_world.area), static_cast<u8>(region), static_cast<u8>(type));
            At<float>(m, 0x68D0) = At<float>(m, 0x68C8) - 1;
            return Ok(Json().Int("region", region).Int("state", Entries(m, std::max(layer, 0))[region].state).Fields());
        }
        if (c == "skip") {
            if (!mine) return Fail("another player rolls this layer");
            At<float>(m, 0x68C8) += At<float>(m, 0x68D4);
            return Ok();
        }
        if (c == "quake") {
            u8* res = Gimmicks && *Gimmicks ? At<u8*>(*Gimmicks, 0x3590 + 0x98) : nullptr;
            if (!res) return Fail("no earthquake is loaded here");
            const Guid id = At<Guid>(res, 0x10);
            QuakeScript(&id, 0);
            return Ok(Json().Str("resource", Str(id)).Num("lasts", At<float>(*Gimmicks, 0x35C8)).Num("elapsed", At<float>(*Gimmicks, 0x35CC)).Fields());
        }
        return Fail("state | hash | regions | time <hour> | set <type> [region] | skip | quake");
    }

private:
    static u8* Time() { return GameModule && *GameModule ? At<u8*>(*GameModule, 0x58) : nullptr; }
    // A scene has set the clock, and plays. The scene bit can come a moment after its first event.
    static bool SceneHour() {
        if (g_scene_hour && !g_world.bit(6) && NowMs() - g_scene_ms > 1000) g_scene_hour = false;
        return g_scene_hour;
    }
    static double Hours(u8* t) { return At<i32>(t, 0x28) * 24.0 + At<float>(t, 0x20); }
    // Whose earthquakes count in this player's area: the lowest number there, so the host wherever he is.
    static PlayerId Decider() {
        PlayerId best = session::Self();
        for (const PlayerId p : session::Players()) {
            PresenceWire w;
            if (p < best && Present(p) && PresenceOf(p, w) && w.area == g_world.area) best = p;
        }
        return best;
    }

    void Take(const session::Update& u) {
        if (IsMade(u.key) || u.data.empty()) return;
        if (u.id() == kTimeId) {
            ClockWire w;
            if (Load(u.data[0], w) && Sane(w)) time_ = w;
            return;
        }
        if (u.id() >= kLayers) return;
        HeadWire h;
        if (Load(u.data[0], h) && Sane(h)) head_[u.id()] = h;
        for (unsigned f = 1; f < u.data.size(); ++f)
            if (u.data[f].size() == sizeof(RegionWire) * kPerField && (f - 1) * kPerField < 64) for (unsigned i = 0; i < kPerField; ++i) {
                RegionWire w;
                std::memcpy(&w, u.data[f].data() + i * sizeof w, sizeof w);
                if (Sane(w)) regions_[u.id()][(f - 1) * kPerField + i] = w; else ++counters["bad_regions"];
            }
    }

    void FollowTime() {
        u8* t = Time();
        if (!t || At<u8>(t, 0x7C) || At<u8>(t, 0x39)) return;   // the game holds its clock (menu, room): caught up afterwards
        const double want = time_.At(session::Ms()), have = Hours(t), d = want - have;
        if (d > 0) {
            o_advance(t, static_cast<float>(std::min(d, 24.0 * 30) * 3600));
            if (d > 0.1) ++counters["time_jumps"];
        } else if (d < -0.25) {
            // Backwards is not something the game does: its listeners are told nothing of it.
            const int day = static_cast<int>(std::floor(want / 24));
            const double hour = want - day * 24.0;
            At<float>(t, 0x20) = static_cast<float>(hour);
            At<i32>(t, 0x28) = day;
            o_advance(t, 0);
            std::memcpy(t + 0x48, t + 0x20, 0x18);
            ++counters["time_back"];
        }
        time_error_ = d;
    }

    void FollowWeather() {
        u8* m = *Mgr;
        const int layer = LayerOf(m);
        const bool follow = layer >= 0 && head_[static_cast<std::size_t>(layer)].slot > 0 && !session::Mine(MakeKey(kWeather, static_cast<u64>(layer)));
        if (!follow) {
            if (following_) At<float>(m, 0x68D0) = At<float>(m, 0x68CC) + At<float>(m, 0x68D4);
            following_ = false;
            return;
        }
        const HeadWire& h = head_[static_cast<std::size_t>(layer)];
        const bool first = !following_ || serial_ != g_world.serial;
        following_ = true;
        const double want = h.clock.At(session::Ms()), have = static_cast<double>(At<float>(m, 0x68C8)) + At<float>(m, 0x68C4);
        clock_error_ = want - have;
        bool snap = first;
        if (std::fabs(clock_error_) > (h.clock.rate > 0 ? 2.5 : 0.1)) {   // rate 0: a menu or a scene holds that player's clock, so ours stands too
            At<float>(m, 0x68C8) = static_cast<float>(std::floor(want));
            At<float>(m, 0x68C4) = static_cast<float>(want - std::floor(want));
            snap |= std::fabs(clock_error_) > 60;
            ++counters["clock_set"];
        }
        At<float>(m, 0x68D8) = 0;
        At<float>(m, 0x68D4) = h.slot;
        At<float>(m, 0x68CC) = h.start;
        At<float>(m, 0x68D0) = h.start + h.slot + kGrace;
        At<u8>(m, 0x6B57) = h.mission;
        const u64 mask = At<u64>(m, 0x58) & h.mask;
        Entry* e = Entries(m, layer);
        unsigned changed = 0;
        for (unsigned i = 0; i < 64; ++i) if (mask >> i & 1) changed += Write(e[i], regions_[static_cast<std::size_t>(layer)][i]);
        if (changed) counters["regions_applied"] += changed;
        if (snap) { At<u8>(m, 0x6B45) = 1; At<float>(m, 0x68C4) = 1; ++counters["snaps"]; }   // as after loading: no slow blend
    }

    void Publish(u8* m, int layer, double now) {
        const ObjKey key = MakeKey(kWeather, static_cast<u64>(layer));
        if (clock_.Sample(static_cast<double>(At<float>(m, 0x68C8)) + At<float>(m, 0x68C4), now, 1.5, 4)) ++counters["weather_clock_sent"];
        const HeadWire w{clock_.wire, At<float>(m, 0x68CC), At<float>(m, 0x68D4), At<u64>(m, 0x58), At<u8>(m, 0x6B57)};
        session::Put(key, 0, w);
        RegionWire r[kPerField];
        for (unsigned f = 0; f < 64 / kPerField; ++f) {
            for (unsigned i = 0; i < kPerField; ++i) {
                r[i] = {};
                if (w.mask >> (f * kPerField + i) & 1) Read(Entries(m, layer)[f * kPerField + i], r[i]);
            }
            session::Set(key, 1 + f, r, sizeof r);
        }
    }

    // Host: who rolls which layer.
    void Assign() {
        const std::vector<PlayerId> players = session::Players();
        std::map<PlayerId, u8> at;
        for (const session::Update& u : session::All(kWeather)) {
            if (!IsMade(u.key)) continue;
            const PlayerId p = MadeBy(u.key);
            // Whose row fell to the host when he left cannot write it any more: gone, it is made again.
            if (u.owner != p || std::find(players.begin(), players.end(), p) == players.end()) { session::Remove(u.key); continue; }
            if (!u.data.empty() && u.data[0].size() == 1 && Present(p)) at[p] = u.data[0][0];
        }
        for (unsigned l = 0; l < kLayers; ++l) {
            const ObjKey key = MakeKey(kWeather, l);
            session::Create(key);
            session::Update u;
            if (!session::Get(key, u)) continue;
            const auto now = at.find(u.owner);
            PlayerId want = u.owner;
            if (const auto h = at.find(kHost); h != at.end() && h->second == l) want = kHost;   // the save is the host's
            else if (now == at.end() || now->second != l) {
                want = kHost;
                for (const auto& [p, layer] : at) if (layer == l) { want = p; break; }
            }
            if (want != u.owner) { session::SetOwner(key, want); Log("weather: player %u rolls layer %u", want, l); }
        }
    }

    void SendQuakes() {
        std::vector<QuakeWire> q;
        { std::lock_guard l(g_quake_mutex); q.swap(g_quakes); }
        if (!Acting()) return;
        const PlayerId decider = Decider();
        const u64 now = NowMs();
        for (QuakeWire& w : q) {
            w.area = g_world.area;
            if (decider != session::Self()) {      // the trigger may try again every frame until it gets its earthquake
                if (asked_ms_ && now - asked_ms_ < 5000) continue;
                asked_ms_ = now;
            }
            Bytes b(sizeof w);
            std::memcpy(b.data(), &w, sizeof w);
            session::Send(decider == session::Self() ? kEverybody : decider, kEvQuake, b);
            ++counters["quakes_sent"];
        }
    }
    void Quake(PlayerId from, Reader& r) {
        const QuakeWire w = r.Pod<QuakeWire>();
        if (!r.done() || !Acting() || w.area != g_world.area || !Gimmicks || !*Gimmicks) return;
        ++counters["quakes_heard"];
        const PlayerId decider = Decider();
        if (decider == session::Self()) {          // another player ran into the trigger: ours starts, and that tells everybody
            g_quake_mode = 1;
            Guarded("earthquake", [&] { QuakeScript(&w.id, w.flag); });
            return;
        }
        if (from != decider) return;
        g_replay = true;
        Guarded("earthquake", [&] { QuakeScript(&w.id, w.flag); });
        g_replay = false;
    }

    // The same place again within a while: a script may say it in every frame, and both players may walk into one trigger.
    bool Again(const SlideWire& w, u64 now) {
        std::erase_if(slid_, [now](const auto& x) { return now - x.second > 10000; });
        if (std::any_of(slid_.begin(), slid_.end(), [&](const auto& x) { return x.first.area == w.area && std::hypot(x.first.pos[0] - w.pos[0], x.first.pos[1] - w.pos[1], x.first.pos[2] - w.pos[2]) < 1; })) return true;
        slid_.emplace_back(w, now);
        return false;
    }
    void SendSlides() {
        std::vector<SlideWire> all;
        { std::lock_guard l(g_quake_mutex); all.swap(g_slides); }
        if (!Acting()) return;
        for (SlideWire& w : all) {
            w.area = g_world.area;
            if (Again(w, NowMs())) continue;
            Log("weather: loose things start to move here: kinds %u, %.0f m around %.1f, %.1f, %.1f", w.kinds, w.radius, w.pos[0], w.pos[1], w.pos[2]);
            Bytes b(sizeof w);
            std::memcpy(b.data(), &w, sizeof w);
            session::Send(kEverybody, kEvSlide, b);
            ++counters["slides_sent"];
        }
    }
    void Slide(PlayerId from, Reader& r) {
        const SlideWire w = r.Pod<SlideWire>();
        if (!r.done() || !o_activate || !Acting() || from == session::Self() || w.area != g_world.area) return;
        if (!(w.kinds & 15) || !std::isfinite(w.radius) || w.radius <= 0 || w.radius > 2000 || !std::all_of(w.pos, w.pos + 3, [](double v) { return std::abs(v) < 1e5; })) { ++counters["bad_slides"]; return; }
        if (Again(w, NowMs())) return;
        if (!slides_from_.try_emplace(from, 20, 0.2).first->second.Take(static_cast<double>(NowMs()))) { ++counters["slides_too_many"]; return; }
        ++counters["slides_heard"];
        Log("weather: player %u set loose things moving: kinds %u, %.0f m around %.1f, %.1f, %.1f", from, w.kinds, w.radius, w.pos[0], w.pos[1], w.pos[2]);
        g_replay = true;
        Guarded("avalanche", [&] { o_activate(w.pos, w.radius, nullptr, w.kinds & 1, w.kinds >> 1 & 1, w.kinds >> 2 & 1, w.kinds >> 3 & 1); });
        g_replay = false;
    }

    static u64 LocalHash(u8* m, int layer) {
        const u64 mask = At<u64>(m, 0x58);
        u64 h = Hash(&mask, 8);
        for (unsigned i = 0; i < 64 && layer >= 0; ++i) {
            if (!(mask >> i & 1)) continue;
            const Entry& e = Entries(m, layer)[i];
            const u32 flag = e.flags & 1;
            h = Hash(&flag, 4, Hash(&e, 0x2C, h));   // state, start, end, forecast
        }
        return h;
    }
    std::string State(u8* m, u8* t, int layer, bool mine) {
        session::Update u;
        const bool has = layer >= 0 && session::Get(MakeKey(kWeather, static_cast<u64>(layer)), u);
        Json j;
        j.Int("layer", layer).Int("rolled_by", has && u.owner != kNobody ? u.owner : -1).Bool("mine", mine).Bool("following", following_);
        j.Num("clock", static_cast<double>(At<float>(m, 0x68C8)), 1).Num("clock_error", clock_error_, 2).Num("slot_start", At<float>(m, 0x68CC), 0).Num("next_roll", At<float>(m, 0x68D0), 0);
        j.Int("region", RegionAt(m, g_world.pos)).Num("value_here", ValueAt(m, g_world.pos), 3).Raw("hash", Hex(LocalHash(m, layer)));
        j.Int("day", At<i32>(t, 0x28)).Num("hour", At<float>(t, 0x20), 3).Num("time_error_h", time_error_, 4).Bool("time_held", At<u8>(t, 0x7C) || At<u8>(t, 0x39)).Bool("time_follows", g_follow_time).Bool("scene_hour", SceneHour());
        j.Num("time_rate_h_per_s", session::Host() ? hours_.wire.rate : time_.rate, 5);
        return j.Fields();
    }

    u64 next_ = 0, next_decider_ = 0, asked_ms_ = 0;
    std::map<PlayerId, Allowance> slides_from_;
    std::vector<std::pair<SlideWire, u64>> slid_;    // what was told or heard a moment ago
    u32 serial_ = 0;
    bool following_ = false;
    double clock_error_ = 0, time_error_ = 0;
    ClockSource clock_, hours_;
    ClockWire time_;
    std::vector<HeadWire> head_ = std::vector<HeadWire>(kLayers);
    std::vector<RegionWire> regions_[kLayers] = {std::vector<RegionWire>(64), std::vector<RegionWire>(64), std::vector<RegionWire>(64)};
} g_weather;
}  // namespace
} // namespace st2
