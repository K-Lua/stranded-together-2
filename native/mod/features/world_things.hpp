// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What the animals in the shelter, broken things of the level and the looks of structures share. All three work the same way:
//   host:   his game is the truth. It is compared with the table a few times a second, whoever changed it.
//   guests: compare their game with what it was when it was last alike, and tell the host what their player changed. Only when nothing they said
//           is open any more is their game brought to the table. A change is never a total, so two players at one moment do not undo each other.
#include "../transfer.hpp"
#include "world_common.hpp"
#include "world_things_rules.hpp"

namespace st2::things {

u32 Loads();              // how many saves and worlds this game has read: what was remembered of it before is of the old one

template <class T> void Add(Bytes& b, const T& v) { Writer(b).Raw(&v, sizeof v); }

// The way of a guest's words to the host, each counted once.
class Words {
public:
    enum Side { nowhere, host, guest };                    // guest: also while his line is down, for he still stands in the session's world
    explicit Words(u16 event) : event_(event) {}
    void Open(std::function<void(PlayerId, Reader&)> act) {
        session::OnEvent(event_, false, [this, act = std::move(act)](PlayerId from, Reader& r) {
            if (session::Host()) {
                const Head h = r.Pod<Head>();
                // Of another world, or the host is loading: not answered, so he says it again, or stands in another world soon.
                if (!r.ok() || h.world != transfer::World() || !Feature::Acting()) return;
                const shared_world::Word w = ears_.Hear(h.run, h.first, h.seq);
                if (w == shared_world::Word::early) return;
                if (w == shared_world::Word::counts) act(from, r);
                Bytes b;
                Add(b, h.run);
                Add(b, h.seq);
                session::Send(from, event_, std::move(b));
                return;
            }
            const u32 run = r.U32(), seq = r.U32();
            if (r.done() && from == kHost && run == run_) said_.Heard(seq, NowMs());
        });
    }
    // Once a frame, first of all. True: another world was loaded, and nothing of the old one counts.
    bool Turned() {
        const u64 world = transfer::World();
        const u32 loads = Loads();
        if (world != world_) { said_.Forget(); ears_.Forget(); }
        const bool other = world != world_ || loads != loads_;
        world_ = world;
        loads_ = loads;
        if (session::Guest() && Feature::Acting() && said_.Again(NowMs())) for (const Said::Open& o : said_.open()) Tell(o);
        return other;
    }
    Side side() const { return !g_world.in ? nowhere : session::HostRole() ? (Feature::Acting() ? host : nowhere) : session::GuestRole() && world_ ? guest : nowhere; }
    void Say(Bytes b) { Tell(said_.Say(std::move(b), NowMs())); }
    bool Calm() const { return Feature::Acting() && said_.Calm(NowMs()); }
    std::size_t open() const { return said_.open().size(); }
    u64 world() const { return world_; }

private:
#pragma pack(push, 1)
    struct Head { u64 world = 0; u32 run = 0, first = 0, seq = 0; };
#pragma pack(pop)
    void Tell(const Said::Open& o) {
        if (!session::Guest()) return;
        Bytes b;
        Add(b, Head{world_, run_, said_.open().front().seq, o.seq});
        b.insert(b.end(), o.data.begin(), o.data.end());
        session::Send(kHost, event_, std::move(b));
    }
    const u16 event_;
    const u32 run_ = static_cast<u32>(GetTickCount64() * 2654435761u ^ GetCurrentProcessId() ^ 0x7Au);
    Said said_;
    Ears ears_;
    u64 world_ = 0;
    u32 loads_ = 0;
};

} // namespace st2::things
