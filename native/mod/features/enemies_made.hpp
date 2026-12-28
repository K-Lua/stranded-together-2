// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Enemies the game makes in the middle of play (reinforcements, drones, mech dogs, mech bikes): no spawn point of the level has placed them, so
// nothing in them says which one is meant in another game. What they are made from does: their SpawnSetup, and with it and an identity of our
// choice any game can make the same one. Offsets: docs/re/enemies.md.
#include <deque>
#include <memory>
#include <unordered_map>

#include "enemies_game.hpp"

namespace st2::npc {

inline bind::Fn<u8*(u8* info)> SpawnBody{"enemies", "EntitySpawnBody"};
inline bind::Fn<void(u8** info, const void* wt, u8* setup, const void* facts, const Guid* id)> InfoFromSetup{"enemies", "EntitySpawnInfoFromSetup"};
inline bind::Fn<void(u8* info, void* source)> SpawnStart{"enemies", "EntitySpawnStart"};
inline bind::Fn<u8*(void* unused, const Guid* id)> EntityBy{"enemies", "FindEntityByGuid"};
inline bind::Fn<u8*(void* unused, const Guid* id)> ObjectBy{"enemies", "FindObjectByUUID"};
inline bind::Fn<void(u8* e)> TakeOut{"enemies", "EntityRemoveAsync"};
inline bind::Var<u8> SetupRtti{"enemies", "SpawnSetup_rtti"};
inline bind::Var<u8*> Streaming{"enemies", "StreamingManagerPtr"};
inline bind::Var<u8> NoPath{"enemies", "EmptyPathString"};
inline bind::Fn<void(u8* mgr, void* ref, void* path, const Guid* id)> Subscribe{"enemies", "StreamingManager_Register"};
inline bind::Fn<void(u8* mgr, void* ref, char priority)> LoadRef{"enemies", "StreamingManager_Load"};
inline bind::Fn<void(void* unused, void* ref)> DropRef{"enemies", "StreamingRef_Release"};
inline bind::Fn<bool(u8* sys, const Guid* id)> IsRoot{"enemies", "StreamingSystem_HasRoot"};

// What the entities without a spawn point's name were made from. Written where the game makes them, on any thread.
class Origins {
public:
    void Saw(const Guid& entity, const Guid& setup) {
        std::lock_guard l(m_);
        if (!of_.emplace(entity.a ^ entity.b, setup).second) return;
        order_.push_back(entity.a ^ entity.b);
        if (order_.size() > kMost) { of_.erase(order_.front()); order_.pop_front(); }
    }
    Guid Of(const Guid& entity) {
        std::lock_guard l(m_);
        const auto i = of_.find(entity.a ^ entity.b);
        return i == of_.end() ? Guid{} : i->second;
    }
private:
    static constexpr std::size_t kMost = 4096;   // cargo and effects are made this way too: the kind is only known once it stands there
    std::mutex m_;
    std::unordered_map<u64, Guid> of_;           // the entities' identities are random: half of it is enough of a name
    std::deque<u64> order_;
};

inline u8* Loaded(const void* ref) {   // what a reference of the engine's points to, once it is there
    const u64* box = static_cast<const u64*>(ref);
    return box && box[0] && static_cast<signed char>(box[1] >> 52) < 0 ? At<u8*>(reinterpret_cast<u8*>(box[0]), 0x20) : nullptr;
}

// What brings a kind into memory that does not come with the place: the smallest of the archive's roots that lead to its setup
// (tools/re/ds2_archive.py near). A helper comes with what his player carries, a boss with its mission.
inline Guid RootOf(u8 type) {
    switch (type) {
        case 30: return {0x594107fca9c46729ull, 0x7d2ed54a742e9982ull};
        case 36: case 35: return {0x6c4d7469a297c326ull, 0xc5adceda2ae8dcb1ull};
        case 37: return {0xae4d4e8cd093c1f5ull, 0x7a17097396cca280ull};
        case 38: return {0xe34d93abd6090fdeull, 0x41af1a429f8036a5ull};
        case 49: return {0x904052837d46367eull, 0x4197f48bf4d7118cull};
        case 50: return {0x7c4f6bd14e43bd77ull, 0xb50cc95cdb1ef986ull};
        case 53: return {0x684a371387a3291eull, 0x25428b620dfca793ull};
        default: return {};
    }
}

// The setups others' enemies are made from. Mostly in memory already, as that comes with the place; else brought, and kept while they are used.
class Setups {
public:
    u8* Get(const Guid& id, u8 type, u64 now) {  // nullptr: not yet, or never
        auto& h = held_[id];
        if (!h) h = std::make_unique<Held>();
        h->used = now;
        // The name came from another player: what it leads to here must be a setup before anything is made of it.
        if (u8* s = ObjectBy(nullptr, &id)) return Slot<void*(void*)>(s, 0)(s) == SetupRtti.at ? s : nullptr;
        u8* mgr = *Streaming;
        u8* sys = mgr ? At<u8*>(mgr, 0x578) : nullptr;
        const Guid root = !sys || h->ref ? Guid{} : IsRoot(sys, &id) ? id : RootOf(type);
        if (!root || !IsRoot(sys, &root)) return nullptr;
        Subscribe(mgr, &h->ref, NoPath.at, &root);
        LoadRef(mgr, &h->ref, 7);
        return nullptr;
    }
    void Tidy(u64 now) { std::erase_if(held_, [&](auto& x) { return now - x.second->used > 60000; }); }
    void Clear() { held_.clear(); }
private:
    struct Held {                                // the engine keeps the reference's address
        void* ref = nullptr;
        u64 used = 0;
        ~Held() { if (ref) DropRef(nullptr, &ref); }
    };
    std::map<Guid, std::unique_ptr<Held>> held_;
};

inline void LetInfo(u8* info) { if (info && InterlockedDecrement(reinterpret_cast<long*>(info + 8)) == 0) Slot<void(void*, u8)>(info, 0)(info, 1); }
// Begins to make one; the engine finishes it within some frames. The identity must be free: two of the same end the game.
inline u8* Make(u8* setup, const void* wt, const Guid& id) {
    struct { i32 n = 0, pad = 0; void* at = nullptr; } none;
    u8* info = nullptr;
    InfoFromSetup(&info, wt, setup, &none, &id);
    if (!info) return nullptr;
    At<u8>(info, 0x99) = 0;                      // not onto the ground: a drone flies, and the place is known
    SpawnStart(info, nullptr);
    return info;
}

} // namespace st2::npc
