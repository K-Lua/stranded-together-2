// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Who is where, doing what: the first shared object of every player, and what "who is loading" is read from.
#include <cmath>

#include "../feature.hpp"
#include "../title.hpp"
#include "../transfer.hpp"
#include "presence_rules.hpp"

namespace st2 {
namespace {
class Presence : public Feature {
public:
    Presence() : Feature("presence", 0) {}
    void Types() override {
        TypeInfo t;
        t.fields = 1;
        t.players_create = true;
        t.dies_with_owner = true;
        t.interval_ms = 200;
        session::Define(kPresence, "presence", t);
        TypeInfo s;
        s.interval_ms = 200;
        session::Define(kSession, "session", s);
    }
    void SessionStart() override {
        session::Create(MakeKey(kPresence, MadeId(session::Self(), 0)));
        if (session::Host()) session::Create(MakeKey(kSession, 0));
        else {
            transfer::HostPlays(0);    // another host, perhaps: unknown until it says so
            // The same one says nothing if he still plays what he played before the line was lost.
            if (session::Update u; session::Get(MakeKey(kSession, 0), u)) Hear(u);
        }
    }
    void Before(float) override {
        if (session::Host()) return;
        for (const auto& u : session::Updates(kSession)) Hear(u);
    }
    void After(float) override {
        if (NowMs() < next_) return;
        next_ = NowMs() + 200;
        PresenceWire w;
        w.area = g_world.area;
        w.phase = static_cast<u8>(g_world.phase);
        w.flags = (transfer::InSession() && g_world.in ? kInSession : 0) | (title::NewGame() ? kNewGame : 0);
        for (int i = 0; i < 3; ++i) w.pos[i] = std::round(g_world.pos[i] * 10) / 10;
        w.bits[0] = g_world.bits[0];
        w.bits[1] = g_world.bits[1];
        presence::Remember(w, last_);
        last_ = w;              // with the line down as well: he may go to the title menu meanwhile
        if (!session::Up()) return;
        if (session::Host()) session::Put(MakeKey(kSession, 0), 0, transfer::World());
        session::Put(MakeKey(kPresence, MadeId(session::Self(), 0)), 0, w);
        counters["players"] = static_cast<i64>(session::Count(kPresence));
    }
    // accept <text>: what happens when the player accepts an invitation in Steam, with the text Steam would hand over. steam <text>: the same,
    // by way of the callback that Steam calls, made by hand.
    std::string Command(const std::vector<std::string>& args) override {
        if (args.size() < 3 || (args[0] != "accept" && args[0] != "steam")) return Fail("accept|steam +st2_join <code>");
        (args[0] == "steam" ? session::AcceptBySteam : session::Accept)(args[1] + ' ' + args[2]);
        return Ok();
    }
private:
    static void Hear(const session::Update& u) {
        u64 world = 0;
        if (u.removed || u.data.empty() || u.data[0].size() != sizeof world) return;
        std::memcpy(&world, u.data[0].data(), sizeof world);
        transfer::HostPlays(world);
    }
    u64 next_ = 0;
    PresenceWire last_;
} g_presence;
}  // namespace
} // namespace st2
