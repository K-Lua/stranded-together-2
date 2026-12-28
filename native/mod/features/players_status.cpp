// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// How every player is and what he is doing. Each game says of its own Sam how much health and stamina he has left and whether he lies there; what he
// is doing is in his presence already. Nothing is shown from here: the name and the map ask. Research: docs/re/player-entity.md 5.
#include "../bind.hpp"
#include "../feature.hpp"
#include "../json.hpp"
#include "../title_text.hpp"
#include "map_rules.hpp"
#include "players_status.hpp"

namespace st2 {
namespace {
using namespace friends;

bind::Var<u8> Application{"menu", "g_Application"};

std::vector<Friend> g_all;

class Status : public Feature {
public:
    Status() : Feature("friends", 11) {}         // after the bodies, before the names and the map
    void Types() override {
        TypeInfo t;
        t.players_create = t.dies_with_owner = true;
        t.interval_ms = 250;
        session::Define(kVitals, "vitals", t);
    }
    void SessionStart() override {
        session::Create(Key(session::Self()));
        others_.clear();
        g_all.clear();
        next_ = 0;
    }
    void Stopped() override { g_all.clear(); }

    void Before(float) override {
        const u64 now = NowMs();
        if (now >= next_) { next_ = now + 100; Look(now); }
        counters["friends"] = static_cast<i64>(g_all.size());
    }
    void After(float) override {
        if (!session::Up() || !g_world.in || !g_world.player) return;
        // The block the game writes for its HUD, every frame.
        const u8* block = g_world.player + 0x290;
        own_ = {Steps(At<float>(block, 0xE8), At<float>(block, 0xEC)), Steps(At<float>(block, 0xF0), At<float>(block, 0xF8)), LiesBy(&At<u32>(block, 0x244))};
        if (test_) own_ = *test_;
        session::Put(Key(session::Self()), 0, own_);
    }

    // state      act <health 0..32> <stamina 0..32> <0 up, 1 unconscious, 2 asleep, 3 resting>|off: what this game tells the others about its player
    std::string Command(const std::vector<std::string>& a) override {
        if (a.size() == 1 && a[0] == "state")
            return Ok(Json().Raw("own", Fmt("[%u,%u,%u]", own_.health, own_.stamina, static_cast<unsigned>(own_.lies))).Raw("friends", JsonList(g_all, [](const Friend& f) {
                return Json().Int("who", f.id).Int("sign", static_cast<i64>(f.sign)).Str("says", Said(f.sign)).Num("line", f.line.full, 2).Bool("red", f.line.red).Int("area", f.area)
                    .Raw("pos", Fmt("[%.1f,%.1f,%.1f]", f.pos[0], f.pos[1], f.pos[2])).Object();
            })).Fields());
        if (a.size() == 2 && a[0] == "act" && a[1] == "off") { test_.reset(); return Ok(); }
        if (a.size() == 4 && a[0] == "act") {
            const auto n = [&](std::size_t i, int most) { return static_cast<u8>(std::clamp(std::atoi(a[i].c_str()), 0, most)); };
            test_ = VitalsWire{n(1, kFull), n(2, kFull), static_cast<Lies>(n(3, 3))};
            return Ok();
        }
        return Fail("state, act <health> <stamina> <lies>|off");
    }

private:
    struct Other { map::Spot spot; Steady steady; };
    static ObjKey Key(PlayerId id) { return MakeKey(kVitals, MadeId(id, 0)); }
    template <class T> static bool Read(const session::Update& u, T& out) {
        if (u.data.empty() || u.data[0].size() != sizeof out) return false;
        std::memcpy(&out, u.data[0].data(), sizeof out);
        return true;
    }
    static bool Away(PlayerId id) {
        session::Update u;
        return session::Get(MakeKey(kPlayers, id), u) && u.data.size() > kPfState && !u.data[kPfState].empty() && u.data[kPfState][0] == static_cast<u8>(PlayerState::away);
    }
    void Look(u64 now) {
        std::map<PlayerId, Other> seen;
        g_all.clear();
        if (Acting()) for (const session::Update& u : session::All(kPresence)) {
            PresenceWire p;
            if (u.owner == session::Self() || u.key != MakeKey(kPresence, MadeId(u.owner, 0)) || !Read(u, p)) continue;
            const auto old = others_.find(u.owner);
            Other& o = seen[u.owner] = old == others_.end() ? Other{} : old->second;
            map::See(o.spot, p, Away(u.owner), now);
            VitalsWire v;                       // whole and well until his game has said something else
            if (session::Update x; session::Get(Key(u.owner), x)) Read(x, v);
            Friend f;
            f.id = u.owner;
            f.sign = o.steady.Take(SignOf(p, v), now);
            if (static_cast<Phase>(p.phase) == Phase::world) f.line = LifeOf(v);
            if (!o.spot.with) continue;
            if (map::Seen(o.spot, now)) { f.area = o.spot.area; std::copy_n(o.spot.pos, 3, f.pos); }
            g_all.push_back(f);
        }
        others_.swap(seen);
    }
    std::map<PlayerId, Other> others_;
    std::optional<VitalsWire> test_;
    VitalsWire own_;
    u64 next_ = 0;
} g_status;
}  // namespace

const std::vector<friends::Friend>& friends::All() { return g_all; }
const friends::Friend* friends::Find(PlayerId id) {
    const auto f = std::find_if(g_all.begin(), g_all.end(), [&](const Friend& x) { return x.id == id; });
    return f == g_all.end() ? nullptr : &*f;
}
std::string friends::Said(Sign s) {
    const int language = Application ? At<i32>(Application.at, 0x98) : 0;
    return s == Sign::loading ? title::Text(language, title::Said::loading) : WordsFor(language, s);
}
} // namespace st2
