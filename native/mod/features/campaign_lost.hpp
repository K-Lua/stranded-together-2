// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Orders the game makes up on the spot: cargo that somebody lost, which can be handed in where it was meant to go. Every game counts them from the same
// number on, so the same number stood for another order in each. Here every player's game counts in a range of its own, and a number means one order for all.
// The other games do not have the order at all: the host's game tells what it was made of, and they make it with the game's own queue. From then on it is
// an order like any other (campaign_missions.hpp). The piece itself, with the order's number on it, is the cargo's matter.
#include <set>

#include "campaign_missions.hpp"

namespace st2::campaign {

inline bind::Fn<void(void* list, const void* record)> LostAppend{"campaign", "MissionLostAppend"};      // the list the game makes such orders from in its next update

#pragma pack(push, 1)
struct LostWire {                                             // the game's own record, all plain data
    u64 piece = 0;                                            // the order's number, and which piece of it
    u16 area = 0; u8 a[2]{}; i32 to = -1, b = 0; u32 name = 0; u8 c[8]{};
    u64 linked = 0; u8 d[8]{};
    float pos[4]{};
    u8 e[16]{};
    u64 id() const { return piece & 0xE00FFFFFFFFFFFFFull; }
};
#pragma pack(pop)
static_assert(sizeof(LostWire) == 0x50 && offsetof(LostWire, name) == 0x14 && offsetof(LostWire, linked) == 0x20 && offsetof(LostWire, pos) == 0x30);

class Lost {
public:
    explicit Lost(Missions& m) : missions_(m) {}
    void SessionStart() {
        made_.clear();
        asks_.clear();
        next_ = 0;
    }
    void NewWorld(bool loaded) {
        if (!loaded) return;
        asks_.clear();
        since_.clear();
        tried_.clear();
        seen_.clear();
    }
    void OnAsk(PlayerId from, const LostWire& w) {
        if (g_untried.lost_orders && IsLost(w.id()) && LostRange(w.id()) == from && SaneSpot(w) && asks_.size() < 64) asks_.push_back({from, w});
    }
    void Before() {
        if (!g_untried.lost_orders || !g_f.acting || !g_f.settled || g_f.now < next_ || !LostAppend) return;
        next_ = g_f.now + 500;
        std::map<u64, const u8*> here;
        Missions::ForEach([&](const u8* i) { if (IsLost(At<u64>(i, 0x28))) here[At<u64>(i, 0x28)] = i; });
        for (const auto& [id, i] : here) seen_[id] = g_f.now;
        if (g_f.guest) {
            KeepRange(here);
            std::set<u64> shared;
            for (const session::Update& u : session::All(kLost)) {
                LostWire w;
                if (!Unpack(u, 0, w)) continue;
                shared.insert(w.id());
                if (!here.contains(w.id())) Make(w, kHost);
            }
            AskForOwn(here, shared);
        } else {
            Publish(here);
            for (const auto& [from, w] : std::exchange(asks_, {})) Make(w, from);
        }
    }
    std::string List() const {
        std::vector<std::string> v;
        Missions::ForEach([&](const u8* i) {
            const u64 id = At<u64>(i, 0x28);
            if (!IsLost(id)) return;
            const LostWire w = Record(i);
            session::Update u;
            v.push_back(Json().Str("id", Hex(id)).Int("run", At<u16>(i, 0x22)).Int("open", At<u8>(i, 0x20)).Str("piece", Hex(w.piece)).Int("area", w.area).Int("to", w.to).Str("name", Fmt("%08x", w.name))
                .Str("linked", Hex(w.linked)).Raw("pos", Fmt("[%.1f,%.1f,%.1f]", w.pos[0], w.pos[1], w.pos[2])).Bool("piece_here", HasPiece(id)).Bool("shared", session::Get(MakeKey(kLost, id), u)).Object());
        });
        const u32* c = Counter();
        return Json().Int("count", static_cast<i64>(v.size())).Str("counter", Fmt("%07x", c ? *c : 0)).Raw("orders", JsonList(v, [](const std::string& s) { return s; })).Fields();
    }

private:
    static bool SaneSpot(const LostWire& w) { return std::all_of(w.pos, w.pos + 3, [](float v) { return v > -1e5f && v < 1e5f; }); }
    static LostWire Record(const u8* info) {
        LostWire w;
        if (const u8* made = At<u8*>(info, 0x10)) std::memcpy(&w, made + 0x70, sizeof w);
        return w;
    }
    static u32* Counter() {
        u8* impl = Missions::Impl();
        u8* c = impl ? At<u8*>(impl, 0xE0) : nullptr;
        return c ? reinterpret_cast<u32*>(c + 0x3BA0) : nullptr;
    }
    static bool HasPiece(u64 id) {
        const u8* m = *CargoManager;
        const u8* b = m ? At<u8*>(m, 0x38) : nullptr;
        for (i32 n = b ? At<i32>(m, 0x30) : 0; n > 0; --n, b += 0x160) if (!((At<u64>(b, 0x28) ^ id) << 16)) return true;
        return false;
    }
    // A guest's world came out of the host's save, with the host's count. Numbers of orders that are over stay in the table and are not used again.
    void KeepRange(const std::map<u64, const u8*>& here) {
        u32* c = Counter();
        if (!c || LostRange(*c) == g_f.self) return;
        const auto used = [&](u64 id) { if (IsLost(id) && LostRange(id) == g_f.self) used_ = std::max(used_, static_cast<u32>(id) & 0xFFFFFF); };
        for (const auto& [id, i] : here) used(id);
        for (const auto& [id, r] : missions_.rows_) if (r.has) used(id);
        const u32 was = *c;
        InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(c), static_cast<LONG>(static_cast<u32>(g_f.self) << 24 | (used_ + 1)), static_cast<LONG>(was));
    }
    void Publish(const std::map<u64, const u8*>& here) {
        for (const auto& [id, i] : here) {
            if (!Active(At<u16>(i, 0x22)) || made_.contains(id)) continue;
            const LostWire w = Record(i);
            const ObjKey k = MakeKey(kLost, id);
            if (w.id() != id || !session::Create(k) || !session::Put(k, 0, w)) continue;
            made_.insert(id);
            Count("lost_orders_shared")++;
        }
        std::erase_if(made_, [&](u64 id) {
            const auto i = here.find(id);
            return (i == here.end() || !Active(At<u16>(i->second, 0x22))) && session::Remove(MakeKey(kLost, id));
        });
    }
    // The game makes it in its next update and asks for its start by itself, unless it is busy: then that is left to do.
    void Make(const LostWire& w, PlayerId by) {
        u8 *c = Missions::Ctrl(), *i = Missions::Info(w.id());
        if (!c || (g_f.guest && !missions_.Runs(w.id()))) return;
        // He may just have handed it in, and the host has not followed yet: it must not begin once more.
        if (const auto s = seen_.find(w.id()); !i && ((s != seen_.end() && g_f.now - s->second < 15000) || missions_.pend_.contains(w.id()))) return;
        u64& tried = tried_[w.id()];
        if (tried && g_f.now - tried < 5000) return;
        tried = g_f.now;
        if (i) { if (At<u16>(i, 0x22) == 10 && !MissionBusy(c, 0)) { const u32 args[2] = {0, 0xFFFFFFFFu}; Missions::Begin(c, i, args, Guid{}, by); } return; }
        Missions::Expect(w.id(), kStart, by);
        const HoldSrw hold(c + 0x70, HoldSrw::exclusive);
        LostAppend(At<u8*>(c, 8), &w);
        Count("lost_orders_made")++;
        Log("campaign: the order for lost cargo %s is made here as well", Hex(w.id()).c_str());
    }
    // What this guest's own game made up. Its piece may be one that the others have already, under their order: then the cargo has put that one's number on
    // it, and the order without a piece goes by itself (Missions::Scan).
    void AskForOwn(const std::map<u64, const u8*>& here, const std::set<u64>& shared) {
        std::erase_if(since_, [&](const auto& x) { return !here.contains(x.first) || shared.contains(x.first); });
        for (const auto& [id, i] : here) {
            if (LostRange(id) != g_f.self || shared.contains(id) || !Active(At<u16>(i, 0x22)) || missions_.Known(id)) continue;
            u64& t = since_.try_emplace(id, g_f.now - 5000).first->second;
            if (g_f.now - t < 10000 || !HasPiece(id)) continue;
            t = g_f.now;
            missions_.Keep(id, g_f.now + 15000);
            Tell(kHost, kAskLost, Record(i));
            Count("lost_orders_asked")++;
        }
    }

    Missions& missions_;
    std::set<u64> made_;                                      // host: in the table
    std::deque<std::pair<PlayerId, LostWire>> asks_;
    std::map<u64, u64> since_, tried_, seen_;                 // guest: when it last asked for an order of its own (or first saw it); when one was last made here; when it was last there
    u64 next_ = 0;
    u32 used_ = 0;
};

} // namespace st2::campaign
