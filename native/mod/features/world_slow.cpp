// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Slow motion: when somebody is taken down, for a dodge, for the last one of a camp. Each game slowed down for its own player only, and beside him
// everything went on as fast as ever. The game has one list of them; whatever is put there here for a moment is put there in the games near by as well.
#include <map>
#include <mutex>

#include "../hook.hpp"
#include "../json.hpp"
#include "../world.hpp"
#include "rate.hpp"
#include "world_common.hpp"
#include "world_slow_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;
constexpr u16 kEvSlow = 233, kEvSlowEnd = 234;

// One entry as the game's own code fills it before the call; the list keeps a copy.
struct Entry {
    float scale[3]{1, 1, 1};
    float seconds = 0, in = 0;
    float from[3]{1, 1, 1};
    float a = 0, b = 0, out = 0, c = 0;
    u8 flags[8]{};
    u64 owner = ~0ull;
    u8* curves[3]{};
    u8* sound = nullptr;
    u32 name = slow::kNoName, id = ~0u;
    i32 priority = 0;
    u8 rest[0x1C]{};
};
static_assert(sizeof(Entry) == 0x88 && offsetof(Entry, out) == 0x28 && offsetof(Entry, flags) == 0x30 && offsetof(Entry, curves) == 0x40 && offsetof(Entry, name) == 0x60 &&
              offsetof(Entry, priority) == 0x68);

bind::Var<u8*> Manager{"slow", "TimeScaleManagerPtr"};
bind::Fn<u32(u8* mgr, Entry* e)> Add{"slow", "TimeScale_Add"};
bind::Fn<void(u8* mgr, u32 id, float out)> Cancel{"slow", "TimeScale_Cancel"};
bind::Fn<u32(u8* mgr, const u32* name)> IdOf{"slow", "TimeScale_IdOf"};

struct Begun { slow::Wire w; u32 id; };
struct Ended { u32 id; float out; };
std::atomic<bool> g_on{false};
std::mutex g_mutex;
std::vector<Begun> g_begun;
std::vector<Ended> g_ended;
std::vector<u32> g_names;                      // what the local player began, told or not
thread_local bool g_theirs = false;            // put there for another player: not told once more
decltype(Add)::Ptr o_add = nullptr;
decltype(Cancel)::Ptr o_cancel = nullptr;

Guid NameOf(const u8* o) { return o ? At<Guid>(o, 0x10) : Guid{}; }
// A curve: +0x20 how many points, +0x28 24 bytes each, the time and the value first. How slow it gets, for a game that does not have it.
float Least(const u8* curve, float none) {
    const i32 n = At<i32>(curve, 0x20);
    const u8* p = At<const u8*>(curve, 0x28);
    float least = 2;
    for (i32 i = 0; p && i < n && i < 64; ++i) least = std::min(least, At<float>(p, static_cast<std::size_t>(i) * 24 + 4));
    return least < 2 ? std::max(least, 0.01f) : none;
}
u32 OnAdd(u8* mgr, Entry* e) {
    slow::Wire w;
    const bool tell = g_on && !g_theirs && e && slow::Shared(e->seconds, e->scale, e->curves[0] || e->curves[1]);
    if (tell) {
        std::copy_n(e->scale, 3, w.scale);
        w.seconds = e->seconds; w.in = e->in; w.out = e->out;
        for (int i = 0; i < 3; ++i) if (const u8* c = e->curves[i]) { w.curves[i] = NameOf(c); w.scale[i] = Least(c, w.scale[i]); }
        w.sound = NameOf(e->sound);
        w.name = e->name;
        w.priority = e->priority;
        for (int i = 0; i < 5; ++i) w.flags[i] = e->flags[i] != 0;
    }
    const u32 id = o_add(mgr, e);
    if (g_on && !g_theirs && e) {
        std::lock_guard l(g_mutex);
        if (tell && g_begun.size() < 16) g_begun.push_back({w, id});
        if (e->name != slow::kNoName && g_names.size() < 64) g_names.push_back(e->name);
    }
    return id;
}
void OnCancel(u8* mgr, u32 id, float out) {
    o_cancel(mgr, id, out);
    if (!g_on || g_theirs) return;
    std::lock_guard l(g_mutex);
    if (g_ended.size() < 16) g_ended.push_back({id, out});
}
const char* TypeName(u8* o) {
    u8* type = o ? reinterpret_cast<u8* (*)(u8*)>(At<void*>(At<void*>(o, 0), 0))(o) : nullptr;
    const char* n = type ? At<const char*>(type, 0x40) : nullptr;
    return n ? n : "";
}
template <class T> Bytes BytesOf(const T& v) { Bytes b(sizeof v); std::memcpy(b.data(), &v, sizeof v); return b; }

class Slow : public Feature {
public:
    Slow() : Feature("slow", 37) {}
    void Types() override {
        session::OnEvent(kEvSlow, false, [this](PlayerId from, Reader& r) {
            const slow::Wire w = r.Pod<slow::Wire>();
            if (!r.done() || !slow::Sane(w) || due_.size() >= 16 || !from_.try_emplace(from, 6, 1).first->second.Take(static_cast<double>(NowMs()))) { ++counters["refused"]; return; }
            due_.push_back({from, w});
        });
        session::OnEvent(kEvSlowEnd, false, [this](PlayerId from, Reader& r) {
            const slow::End e = r.Pod<slow::End>();
            if (!r.done() || !(e.out >= 0 && e.out <= 5)) { ++counters["refused"]; return; }
            slow::NotBegun(due_, from, e.name);
            const auto i = theirs_.find({from, e.name});
            if (i == theirs_.end()) return;
            if (u8* m = Manager ? *Manager : nullptr; m && g_world.in) { g_theirs = true; o_cancel(m, i->second, e.out); g_theirs = false; }
            theirs_.erase(i);
        });
    }
    void Setup() override {
        if (!g_set.on("slow.on", true)) { state = FeatureState::off; return; }
        if (!hook::Install(Add, &OnAdd, &o_add) || !hook::Install(Cancel, &OnCancel, &o_cancel)) { state = FeatureState::failed; Note("a hook is missing: slow motion is each player's own"); return; }
        on_ = true;
    }
    void Stopped() override { g_on = false; }
    void SessionStart() override { due_.clear(); theirs_.clear(); told_.clear(); }
    void Before(float) override {
        g_on = on_ && Acting() && g_world.in;
        std::vector<std::pair<PlayerId, slow::Wire>> due;
        due.swap(due_);
        if (!g_on) { theirs_.clear(); return; }
        for (const auto& [from, w] : due) Begin(from, w);
    }
    void After(float) override {
        std::vector<Begun> begun;
        std::vector<Ended> ended;
        std::vector<u32> names;
        { std::lock_guard l(g_mutex); begun.swap(g_begun); ended.swap(g_ended); names.swap(g_names); }
        for (const u32 n : names) slow::Ours(theirs_, n);
        if (!on_ || !Acting() || !g_world.in) { told_.clear(); return; }
        // In a scene that all watch every game slows down by itself; a player's own scene, menu or room is nobody else's.
        const bool own = g_world.phase != Phase::world || g_world.bit(6) || g_world.bit(0) || g_world.bit(83);
        for (Begun& b : begun) {
            if (own) { ++counters["own"]; continue; }
            std::copy_n(g_world.pos, 3, b.w.pos);
            b.w.area = g_world.area;
            if (!slow::Sane(b.w)) { ++counters["odd"]; continue; }
            session::Send(kEverybody, kEvSlow, BytesOf(b.w));
            told_[b.id] = {b.w.name, NowMs()};
            ++counters["told"];
        }
        for (const Ended& e : ended) if (const auto i = told_.find(e.id); i != told_.end()) {
            session::Send(kEverybody, kEvSlowEnd, BytesOf(slow::End{i->second.name, std::clamp(e.out, 0.f, 5.f)}));
            told_.erase(i);
        }
        std::erase_if(told_, [now = NowMs()](const auto& x) { return now - x.second.ms > 30000; });
    }
    std::string Command(const std::vector<std::string>&) override {
        const u8* m = Manager ? *Manager : nullptr;
        if (!m) return Fail("not now");
        return Ok(Json().Int("running", At<i32>(m, 0x28)).Num("world", At<float>(m, 0x40), 2).Num("player", At<float>(m, 0x44), 2).Int("theirs", static_cast<i64>(theirs_.size())).Fields());
    }

private:
    struct Told { u32 name; u64 ms; };
    static u8* InTable(u8* m, const Guid& name, const char* type) {
        const i32 n = At<i32>(m, 0x18);
        u8** v = At<u8**>(m, 0x20);
        for (i32 i = 0; v && i < n && i < 1000; ++i) for (const std::size_t at : {0x40, 0x48, 0x50, 0x58})
            if (u8* o = v[i] ? At<u8*>(v[i], at) : nullptr; o && At<Guid>(o, 0x10) == name && !std::strcmp(TypeName(o), type)) return o;
        return nullptr;
    }
    void Begin(PlayerId from, const slow::Wire& w) {
        u8* m = Manager ? *Manager : nullptr;
        if (!m || g_world.phase != Phase::world || g_world.bit(6) || g_world.bit(0) || g_world.bit(83) || w.area != g_world.area || Dist(w.pos, g_world.pos) > slow::kNear) { ++counters["not_for_us"]; return; }
        // The same thing may have slowed this game down already. One without a name cannot be told from the next.
        if (IdOf(m, &w.name) != ~0u) { ++counters["ours_too"]; return; }
        Entry e;
        std::copy_n(w.scale, 3, e.scale);
        e.seconds = w.seconds; e.in = w.in; e.out = w.out;
        std::copy_n(w.flags, 5, e.flags);
        e.name = w.name;
        e.priority = w.priority;
        // The game finds no curve by its name. But all that have a name of their own stand in one table, with their curves and sounds.
        bool all = true;
        for (int i = 0; i < 3; ++i) if (w.curves[i]) { e.curves[i] = InTable(m, w.curves[i], "CurveResource"); all &= e.curves[i] != nullptr; }
        if (!all) { ++counters["no_curve"]; std::fill_n(e.curves, 3, nullptr); e.in = std::max(e.in, 0.1f); e.out = std::max(e.out, 0.2f); }      // as slow as that gets, for as long
        if (w.sound) e.sound = InTable(m, w.sound, "GraphSoundResource");
        g_theirs = true;
        const u32 id = o_add(m, &e);
        g_theirs = false;
        theirs_[{from, w.name}] = id;
        if (theirs_.size() > 64) theirs_.clear();
        ++counters["slowed"];
    }

    bool on_ = false;
    std::vector<std::pair<PlayerId, slow::Wire>> due_;
    std::map<PlayerId, Allowance> from_;
    std::map<std::pair<PlayerId, u32>, u32> theirs_;      // whose, and its name: the number it has here
    std::map<u32, Told> told_;                            // by the number it has here
} g_slow;
}  // namespace
} // namespace st2
