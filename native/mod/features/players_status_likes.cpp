// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Likes from player to player. The friend who stands before the player is one of the things the game lets him like, as the echo of another porter is: its button,
// its choice of signs, its gesture and voice are the game's. What he gave goes to the friend, whose game shows it with its own counter and notice.
// It stays a gesture: no sum of the game is raised on either side, so it cannot be made into a porter grade. Research: docs/re/likes.md.
#include <cmath>
#include <map>
#include <vector>

#include "../bind.hpp"
#include "../feature.hpp"
#include "../json.hpp"
#include "../name_text.hpp"
#include "players.hpp"
#include "players_status_rules.hpp"

namespace st2 {
namespace {
bind::Var<u8*> Manager{"likes", "LikeManagerPtr"};
bind::Var<u8*> Controllers{"likes", "DSUIControllerPtr"};
struct alignas(8) Place { double pos[3]{}; float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; u32 zero = 0; };
static_assert(sizeof(Place) == 0x40);
bind::Fn<i32(void* unused, char* const* name, const u32* user, u8 type, const Place* at)> AddTarget{"likes", "Likes_AddTarget"};
bind::Fn<void(void* unused, i32 id)> RemoveTarget{"likes", "Likes_RemoveTarget"};
bind::Fn<void(void* unused, i32 id, const Place* at)> MoveTarget{"likes", "Likes_MoveTarget"};
bind::Fn<void(u8* counter, const void* shown)> ShowCounter{"likes", "LikeCounter_Show"};
struct Arg { i64 value = 0; u8 kind = 0; char* text = nullptr; };
static_assert(sizeof(Arg) == 0x18 && offsetof(Arg, kind) == 8 && offsetof(Arg, text) == 0x10);
bind::Fn<void(u8* log, u8* item, u8 priority, const Arg*, const Arg*, const Arg*, const Arg*)> AddNotice{"likes", "InfoLog_Add"};
bind::Fn<void(char** to, const char* text, i32 length)> SetString{"likes", "String_AssignBuffer"};
bind::Fn<void(char** s)> ReleaseString{"likes", "String_Release"};

constexpr u8 kEchoOfPlayer = 50;                // EDSLikeTargetType
constexpr float kChest = 1.2f;
constexpr u32 kFrom = 0x60D53A04;               // the notice for likes from another porter

#pragma pack(push, 1)
struct LikeWire { u16 count = 0; u8 icon = 0; };
#pragma pack(pop)

struct Target {
    int who = friends::kNoOne;
    i32 id = 0;                                 // the game's
    double at[3]{};
};

// What this player gave a target so far. False: the game does not have it any more.
struct Given { i32 count = 0; bool over = false; u8 icon = 0; };
bool Look(i32 id, Given& g) {
    u8* m = *Manager;
    SRWLOCK& lock = At<SRWLOCK>(m, 0x10);
    AcquireSRWLockExclusive(&lock);
    const u8* table = At<u8*>(m, 0);
    bool found = false;
    for (i32 i = 0; table && i < At<i32>(table, 0) && !found; ++i) {
        const u8* r = At<u8**>(table, 8)[i];
        if (!r || At<i32>(r, 0) != id || At<u32>(r, 0xB8) & 6) continue;
        found = true;
        g = {At<i32>(r, 0xC), (At<u32>(r, 0xB8) & 8) != 0, At<u8>(table, 0x61)};
    }
    ReleaseSRWLockExclusive(&lock);
    return found;
}

class Likes : public Feature {
public:
    Likes() : Feature("likes", 12) {}           // after the bodies
    void SessionStart() override { heard_.clear(); again_.clear(); stands_.clear(); }
    void Types() override {
        session::OnEvent(kEvLike, false, [this](PlayerId from, Reader& r) {
            const LikeWire w = r.Pod<LikeWire>();
            if (r.done() && heard_[from].Take(NowMs())) Hear(from, w);
        });
    }
    void Stopped() override { if (t_.id) RemoveTarget(nullptr, t_.id); t_ = {}; }

    void Before(float) override {
        if (!Manager || !*Manager || !At<u8*>(*Manager, 0x18)) return;
        const u64 now = NowMs();
        Given g;
        if (t_.id && !Look(t_.id, g)) t_ = {};
        std::vector<friends::Near> near_me;
        if (g_world.in && g_world.phase == Phase::world) for (const players::Drawn& b : players::Bodies()) {
            const bool stands = stands_[b.id].Now(b.pos, now);
            if (now >= again_[b.id]) near_me.push_back({b.id, std::hypot(b.pos[0] - g_world.pos[0], b.pos[1] - g_world.pos[1], b.pos[2] - g_world.pos[2]), stands});
        }
        const int who = g.over ? friends::kNoOne : friends::LikeWhom(near_me, t_.who, g.count > 0, i_stand_.Now(g_world.pos, now));
        if (t_.id && who != t_.who) {
            if (g.count > 0) { Send(static_cast<PlayerId>(t_.who), g); again_[static_cast<PlayerId>(t_.who)] = now + friends::kLikeAgain; }
            RemoveTarget(nullptr, t_.id);
            t_ = {};
        }
        if (who == friends::kNoOne) return;
        const players::Drawn* him = nullptr;
        for (const players::Drawn& b : players::Bodies()) if (b.id == who) him = &b;
        if (t_.id && std::hypot(him->pos[0] - t_.at[0], him->pos[1] - t_.at[1], him->pos[2] - t_.at[2]) < 0.1) return;
        Place p;
        std::copy_n(him->pos, 3, t_.at);
        std::copy_n(him->pos, 3, p.pos);
        p.pos[2] += kChest;
        if (t_.id) { MoveTarget(nullptr, t_.id, &p); return; }
        static char* const empty = [] { char* s = nullptr; SetString(&s, "", 0); return s; }();
        const u32 nobody = 0;
        t_.id = AddTarget(nullptr, &empty, &nobody, kEchoOfPlayer, &p);
        t_.who = who;
        ++counters["targets"];
    }

    // state      give <who> <count> <icon>: as if this player had liked him      hear <count> <icon>: as if another one had liked this player
    std::string Command(const std::vector<std::string>& a) override {
        const auto n = [&](std::size_t i) { return std::atoi(a[i].c_str()); };
        if (a.size() == 1 && a[0] == "state") {
            Given g;
            const bool there = t_.id && Look(t_.id, g);
            return Ok(Json().Int("who", t_.who).Int("id", t_.id).Bool("there", there).Int("given", g.count).Bool("over", g.over).Str("last", last_).Fields());
        }
        if (a.size() == 4 && a[0] == "give") { Send(static_cast<PlayerId>(n(1)), {n(2), true, static_cast<u8>(n(3))}); return Ok(); }
        if (a.size() == 3 && a[0] == "hear") { Hear(session::Self(), {static_cast<u16>(n(1)), static_cast<u8>(n(2))}); return Ok(); }
        return Fail("state, give <who> <count> <icon>, hear <count> <icon>");
    }

private:
    void Send(PlayerId to, const Given& g) {
        if (g.count <= 0) return;
        last_ = Fmt("%d to %u, icon %u", g.count, to, g.icon);
        ++counters["given"];
        if (to == players::kEcho || !session::Up()) return;
        const LikeWire w{static_cast<u16>(std::min(g.count, friends::kLikeMost)), g.icon};
        Bytes b(sizeof w);
        std::memcpy(b.data(), &w, sizeof w);
        session::Send(to, kEvLike, std::move(b));
    }
    void Hear(PlayerId from, LikeWire w) {
        w.count = static_cast<u16>(std::min<int>(w.count, friends::kLikeMost));
        if (!w.count || !g_world.in || !*Manager || !*Controllers) return;
        last_ = Fmt("%u from %u, icon %u", w.count, from, w.icon);
        ++counters["heard"];
        const u8* settings = At<u8*>(*Manager, 0x18);
        struct Shown { i64 before = 0, more = 0; i32 none = -1; u32 look = 0, zero = 0, user = 0; u8 flag = 0, player = 1; u8 rest[6]{}; i64 icons[13]{}; } s;
        static_assert(offsetof(Shown, icons) == 0x28);
        s.before = At<i64>(*Manager, 0x20) + At<i64>(*Manager, 0x28);
        s.more = w.count;
        s.look = settings ? At<u32>(settings, 0x38) : 0;
        s.icons[w.icon < 13 ? w.icon : 1] = w.count;
        if (u8* counter = At<u8*>(*Controllers, 0xA8)) ShowCounter(counter, &s);
        u8* log = At<u8*>(*Controllers, 0x10);
        const u8* items = log ? At<u8*>(log, 0x28) : nullptr;
        for (i32 i = 0; items && i < At<i32>(items, 0x20); ++i) {
            u8* item = At<u8**>(items, 0x28)[i];
            if (!item || At<u32>(item, 0x20) != kFrom) continue;
            const std::string friends_name = text::Clean(session::Name(from));
            Arg who{0, 6}, count{w.count, 1}, more{0, 6}, none{};
            for (Arg* a : {&who, &count, &more, &none}) SetString(&a->text, a == &who ? friends_name.data() : "", a == &who ? static_cast<i32>(friends_name.size()) : 0);
            AddNotice(log, item, 0, &who, &count, &more, &none);
            for (Arg* a : {&who, &count, &more, &none}) ReleaseString(&a->text);
            break;
        }
    }

    Target t_;
    friends::Stands i_stand_;
    std::map<PlayerId, friends::Stands> stands_;
    std::map<PlayerId, u64> again_;              // when he can be liked anew
    std::map<PlayerId, friends::Heard> heard_;
    std::string last_;
} g_likes;
}  // namespace
} // namespace st2
