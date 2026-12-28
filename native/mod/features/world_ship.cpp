// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The ship, the DHV Magellan. Research: docs/re/world.md 15.
//
// Where it lies is a fact, and facts are shared (campaign_facts.cpp). But only the game of who sails it moves the ship itself. So every game looks
// whether its ship lies where the fact says, and if not moves it the game's own way; who is aboard makes the journey, too. Which places it may
// sail to is no fact: those are the host's, and what a guest's game opens is told to him.
//
// Off unless st2.ini says so for everybody ([ship] on=1): in the only live test the ship did not come after (docs/live-world.md).
#include "../transfer.hpp"
#include "world_common.hpp"
#include "world_rules.hpp"

namespace st2 {
namespace {
using namespace shared_world;

constexpr u32 kShipId = 300;                    // the number of its construction
constexpr u64 kSettles = 4000, kPatience = 30000;

bind::Var<u8*> Ship{"ship", "MagellanManagerPtr"};
bind::Var<u8*> Constructions{"ship", "ConstructionManagerPtr"};
bind::Fn<u8*(u8* mgr, u32 id)> FindById{"ship", "Construction_FindObjectById"};
bind::Fn<u8*()> AnchorOfFact{"ship", "Ship_Anchor"};
bind::Fn<void(u8* mgr, u8* value)> MoveShip{"ship", "Ship_Move"};
bind::Fn<void(u8* mgr, u8 quiet)> Sail{"ship", "Ship_Sail"};
bind::Fn<bool()> Aboard{"ship", "Ship_Aboard"};

#pragma pack(push, 1)
struct OpenWire { u64 may = 0; u8 count = 0; };
struct TellWire { u64 world = 0; u8 place = 0, may = 0; };
#pragma pack(pop)

std::vector<u8*> Anchors() {
    std::vector<u8*> v;
    u8* m = Ship ? *Ship : nullptr;
    u8* r = m ? At<u8*>(m, 0x10) : nullptr;
    u8* list = r ? At<u8*>(r, 0x30) : nullptr;
    u8** a = list ? At<u8**>(list, 0x28) : nullptr;
    for (i32 i = 0; a && i < At<i32>(list, 0x20) && i < 64; ++i) v.push_back(a[i]);
    return v;
}
double Off(const u8* anchor, const u8* ship) { return Apart(At<u16>(ship, 0x32), &At<double>(ship, 0x130), At<u16>(anchor, 0x48), &At<double>(anchor, 0x50)); }
u8* Nearest(const std::vector<u8*>& anchors, const u8* ship) {
    u8* best = nullptr;
    for (u8* a : anchors) if (a && Off(a, ship) < (best ? Off(best, ship) : 2000)) best = a;
    return best;
}

class ShipFeature : public Feature {
public:
    ShipFeature() : Feature("ship", 46) {}
    void Setup() override { if (!g_set.on("ship.on", false)) state = FeatureState::off; }
    void Types() override {
        session::Define(kShip, "ship", TypeInfo{});
        session::OnEvent(kEvShip, false, [this](PlayerId, Reader& r) {
            const TellWire w = r.Pod<TellWire>();
            const std::vector<u8*> a = Anchors();
            if (state == FeatureState::off || !session::Host() || !r.done() || w.world != transfer::World() || !Acting() || w.place >= a.size() || !a[w.place]) return;
            At<u8>(a[w.place], 0xD8) = w.may != 0;
            ++counters["opened_by_guests"];
        });
    }
    void SessionStart() override { known_ = false; wrong_since_ = 0; }

    void After(float) override {
        const u64 now = NowMs();
        if (now < next_ms_) return;
        next_ms_ = now + 500;
        if (!Acting() || !Ship || !*Ship) { known_ = false; wrong_since_ = 0; return; }
        const std::vector<u8*> anchors = Anchors();
        if (anchors.empty()) return;
        Places(anchors, now);
        if (session::Players().size() > 1 || wrong_since_) Follow(anchors, now);
    }

    std::string Command(const std::vector<std::string>& a) override {
        const std::vector<u8*> anchors = Anchors();
        if (!g_world.in || anchors.empty()) return Fail("no world");
        const std::string c = a.empty() ? "state" : a[0];
        const u8* ship = FindById(*Constructions, kShipId);
        if (c == "state") {
            const u8* by_fact = AnchorOfFact();
            const u8* lies = ship ? Nearest(anchors, ship) : nullptr;
            int i = 0, fact = -1, here = -1;
            for (const u8* x : anchors) { if (x == by_fact) fact = i; if (x && x == lies) here = i; ++i; }
            Json j;
            j.Int("fact", fact).Int("lies", here).Bool("aboard", Aboard()).Bool("ship", ship != nullptr).Bool("entity", ship && At<u8*>(ship, 0x38));
            if (const u8* f = At<u8*>(At<u8*>(At<u8*>(*Ship, 0x10), 0x30), 0x30)) j.Str("fact_id", Str(At<Guid>(f, 0x10)));
            if (ship) j.Int("area", At<u16>(ship, 0x32)).Num("x", At<double>(ship, 0x130), 1).Num("y", At<double>(ship, 0x138), 1).Num("z", At<double>(ship, 0x140), 1);
            return Ok(j.Fields() + ",\"places\":" + JsonList(anchors, [&](const u8* x) {
                return Json().Int("area", At<u16>(x, 0x48)).Num("x", At<double>(x, 0x50), 0).Num("y", At<double>(x, 0x58), 0).Num("z", At<double>(x, 0x60), 0).Bool("may", At<u8>(x, 0xD8) != 0).Str("value", Str(At<Guid>(At<u8*>(x, 0x40), 0x10))).Num("off", ship ? Off(x, ship) : -1, 0).Object();
            }));
        }
        const std::size_t i = a.size() > 1 ? std::strtoul(a[1].c_str(), nullptr, 10) : ~std::size_t{0};
        if (i >= anchors.size()) return Fail("state | sail <place> | move <place> | may <place> <0|1>");
        if (c == "sail") {                      // what the ship's own menu does
            if (Travels()) return Fail("not now");
            At<u8*>(*Ship, 0xC8) = anchors[i];
            Sail(*Ship, 0);
            return Ok();
        }
        if (c == "move") {                      // what this game does when somebody else sailed
            if (Travels() || !At<u8*>(anchors[i], 0x40)) return Fail("not now");
            MoveShip(*Ship, At<u8*>(anchors[i], 0x40));
            return Ok();
        }
        if (c == "may" && a.size() > 2) { At<u8>(anchors[i], 0xD8) = a[2] == "1"; return Ok(); }
        return Fail("state | sail <place> | move <place> | may <place> <0|1>");
    }

private:
    static bool Travels() { return g_world.phase != Phase::world || g_world.bit(10) || g_world.bit(13) || g_world.bit(31) || At<u8*>(*Ship, 0xC8); }
    static u64 May(const std::vector<u8*>& a) {
        u64 m = 0;
        for (std::size_t i = 0; i < a.size(); ++i) if (a[i] && At<u8>(a[i], 0xD8)) m |= 1ull << i;
        return m;
    }
    void Places(const std::vector<u8*>& a, u64 now) {
        const ObjKey key = MakeKey(kShip, 0);
        const u64 may = May(a);
        if (session::Host()) {
            session::Create(key);
            session::Put(key, 0, OpenWire{may, static_cast<u8>(a.size())});
            return;
        }
        session::Update u;
        OpenWire w;
        if (!session::Get(key, u) || u.data.empty() || !Load(u.data[0], w) || w.count != a.size()) return;
        if (known_ && may != may_) {            // this player's game opened or closed one
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (!((may ^ may_) >> i & 1)) continue;
                const TellWire t{transfer::World(), static_cast<u8>(i), static_cast<u8>(may >> i & 1)};
                Bytes b(sizeof t);
                std::memcpy(b.data(), &t, sizeof t);
                session::Send(kHost, kEvShip, std::move(b));
                ++counters["told"];
            }
            may_ = may;
            told_ms_ = now;
            return;
        }
        if (now - told_ms_ < 3000) return;      // the host's answer is on its way
        for (std::size_t i = 0; i < a.size(); ++i) if (a[i] && (may ^ w.may) >> i & 1) At<u8>(a[i], 0xD8) = w.may >> i & 1;
        may_ = w.may;
        known_ = true;
    }
    void Follow(const std::vector<u8*>& a, u64 now) {
        const u8* ship = FindById(*Constructions, kShipId);
        u8* want = AnchorOfFact();
        const u8* at = ship ? Nearest(a, ship) : nullptr;
        if (!at || !want || at == want || !At<u8*>(want, 0x40) || Travels()) { wrong_since_ = 0; return; }
        if (!wrong_since_) wrong_since_ = now;
        if (now - wrong_since_ < kSettles || now < again_ms_) return;
        again_ms_ = now + kPatience;
        Guarded("the ship", [&] {
            if (Aboard()) { At<u8*>(*Ship, 0xC8) = want; Sail(*Ship, 0); }
            else MoveShip(*Ship, At<u8*>(want, 0x40));
        });
        ++counters["moved"];
        Log("ship: moved to where it was sailed");
    }

    u64 next_ms_ = 0, wrong_since_ = 0, again_ms_ = 0, told_ms_ = 0, may_ = 0;
    bool known_ = false;
} g_feature;
} // namespace
} // namespace st2
