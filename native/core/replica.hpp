// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The shared world: a table of objects, equal in every player's game.
//
// Every shared thing (a player, a cargo piece, an enemy, an order, the weather) is one object: a key that means the same in every
// game, an owner (the player whose game simulates it; the host unless said otherwise) and up to 64 fields of bytes. The host holds
// the truth. An owner's changes go to the host, and the host gives them to EVERY other player by the same code: there is no first
// or second player here.
//
// A peer is not sent messages but brought up to date: per peer and object the replica knows the newest version that peer has
// confirmed, and sends the fields that changed since. A lost packet costs nothing but time, a slow peer skips states instead of
// falling behind, and a peer that joins late or comes back is simply one that has confirmed nothing yet.
//
// Not thread safe: Node locks around it.
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>

#include "bytes.hpp"

namespace st2 {

using PlayerId = u8;
inline constexpr PlayerId kHost = 0, kNobody = 0xFF;
inline constexpr unsigned kMaxFields = 64;
inline constexpr std::size_t kMaxField = 900;  // one field always fits a packet; larger things are bulk messages

using ObjKey = u64;  // type << 56 | id
constexpr ObjKey MakeKey(u8 type, u64 id) { return static_cast<u64>(type) << 56 | (id & 0x00FFFFFFFFFFFFFFull); }
constexpr u8 KeyType(ObjKey k) { return static_cast<u8>(k >> 56); }
constexpr u64 KeyId(ObjKey k) { return k & 0x00FFFFFFFFFFFFFFull; }
// Ids a player may make up without asking anybody: marked, with its number in them, so two players never collide.
inline constexpr u64 kMadeBit = 1ull << 55;
constexpr u64 MadeId(PlayerId by, u32 n) { return kMadeBit | static_cast<u64>(by) << 40 | n; }
constexpr bool IsMade(ObjKey k) { return (k & kMadeBit) != 0; }
constexpr PlayerId MadeBy(ObjKey k) { return static_cast<PlayerId>(k >> 40); }

struct TypeInfo {
    std::string name;
    unsigned fields = 1;
    bool players_create = false;    // a player may create objects of this type (with a made id of its own)
    bool dies_with_owner = false;   // the owner left for good: true = removed, false = the host takes it over
    unsigned interval_ms = 50;      // at most one update per peer and object in this time
    float priority = 1;
    // Host only, optional: how much this object matters to that player now, 0 < r <= 1; it stretches the interval. State is never
    // withheld for good, however far away.
    std::function<float(PlayerId to, ObjKey key)> relevance;
};

struct Field {
    Bytes data;
    u32 ver = 0;
};

struct Object {
    ObjKey key = 0;
    PlayerId owner = kHost;
    u16 epoch = 0;        // one more at every change of owner: late updates of a former owner are recognised
    u32 ver = 0;          // newest change of anything
    u32 own_ver = 0;      // the version at which the present owner got it
    u32 remote_ver = 0;   // guest: the host's version this copy stands at
    u32 remote_gen = 0;   // guest: which telling of the whole object that version belongs to
    bool dead = false;
    bool stale = false;   // guest: not confirmed since the session (re)started
    bool given = false;   // guest: ours because the host said so, not because this game made it
    std::vector<Field> fields;
    const Bytes& at(unsigned f) const { return fields[f].data; }
};

struct Change {
    ObjKey key = 0;
    u64 fields = 0;       // bit per field
    bool added = false, removed = false, owner = false;
    bool known = false;   // it was there before the first of these changes
};

struct TypeHealth {
    u32 objects = 0;   // living objects this peer should have
    u32 behind = 0;    // of those, not confirmed at their newest version
    u64 waiting_ms = 0;  // how long the object that waits longest has made no progress
    u32 heals = 0;     // times the whole type was sent again after its checksum differed
};

class Replica {
public:
    void Register(u8 type, TypeInfo info);
    // Who this game is. Host: SetSelf(kHost). Guest: at every session start; other = a different number than before: objects this
    // game had made are dropped (Changes tells), the features publish them again.
    void SetSelf(PlayerId self);
    PlayerId self() const { return self_; }

    // ---- the game's side
    // Create or find an object this game may write. nullptr: unknown type, or not allowed to make it.
    Object* Create(ObjKey key, PlayerId owner = kNobody);  // kNobody: this game
    bool Set(ObjKey key, unsigned field, const void* data, std::size_t size);  // false: not ours to write; equal bytes cost nothing
    bool Set(ObjKey key, unsigned field, const Bytes& b) { return Set(key, field, b.data(), b.size()); }
    bool Remove(ObjKey key);
    bool SetOwner(ObjKey key, PlayerId owner);  // host only
    const Object* Find(ObjKey key) const;
    bool Mine(ObjKey key) const;
    void ForEach(u8 type, const std::function<void(const Object&)>& f) const;
    std::size_t Count(u8 type) const;
    // What other players changed since the last call, one entry per object however often it changed.
    std::vector<Change> TakeChanges();

    // ---- the link's side
    void AddPeer(PlayerId peer);      // a new or renewed session: nothing confirmed yet
    void DropPeer(PlayerId peer);
    void PlayerLeft(PlayerId player);  // host: for good: its objects are removed or taken over
    bool Fill(PlayerId peer, Bytes& out, std::size_t room, u32& cookie, u64 now_ms);
    void Outcome(PlayerId peer, u32 cookie, bool delivered);
    void OnBlock(PlayerId from, Reader& r);
    // Host: true once, when everything that existed when the peer joined has reached it.
    bool TakeBaselineDone(PlayerId peer);
    // Guest: the host said the baseline is complete: whatever it did not mention no longer exists.
    void BaselineDone();
    bool baseline_done() const { return baseline_seen_; }

    // Self check: a guest's summary per type; the host compares and sends a type again whose copy differs.
    void WriteDigest(Bytes& out) const;
    void OnDigest(PlayerId from, Reader& r);
    // Host: the peer has things that do not exist: only a renewed session (a fresh baseline) settles that. True once.
    bool TakeResync(PlayerId peer);
    std::map<u8, TypeHealth> Health(PlayerId peer) const;
    const TypeInfo* Type(u8 t) const;
    std::vector<PlayerId> peers() const;
    std::size_t Records(PlayerId peer) const;   // objects kept track of for this peer
    u64 rejected() const { return rejected_; }
    // Host: so many objects that he made himself a guest may have at a time. Honest ones have some dozens.
    static constexpr u32 kMostMade = 4096;

private:
    struct PeerObj {
        u32 acked = 0, sent = 0, in_ver = 0, in_gen = 0;
        u16 flying = 0;
        // Which telling this is: the clock when the peer last had to hear everything from the start. Older confirmations no longer
        // count, and the peer takes a newer telling even where its version numbers are lower than what it has.
        u32 gen = 0;
        u32 base = 0;      // still to be confirmed before the peer has the whole table: what it was when he came. (Not what it is by now:
                           // among things that never stand still he would wait for seconds.)
        bool queued = false;
        u64 last_ms = 0;
        u64 wait_ms = 0;   // since when nothing newer was confirmed though there is something; 0 = up to date
    };
    struct Peer {
        std::unordered_map<ObjKey, PeerObj> objs;
        std::vector<ObjKey> dirty;
        std::vector<ObjKey> ready;   // sorted, best last
        u64 ready_ms = 0;
        bool ready_built = false;
        struct Flight { ObjKey key; u32 ver; u32 gen; bool part; };   // part: not all of it fitted into the packet
        std::unordered_map<u32, std::vector<Flight>> flights;
        u32 next_cookie = 1;
        std::size_t baseline_left = 0;
        bool baseline_told = false;
        // Host: objects that ended, and the last telling heard of each: what this guest said of one before it knew may come late and
        // must not bring it back. (What it makes anew under the same key is a newer telling.)
        std::deque<std::pair<ObjKey, u32>> ended;
        std::map<u8, u32> heals;
        struct Suspect { u64 sum = 0, at_ms = 0; };
        std::map<u8, Suspect> suspect;   // a type whose checksum differed: what ours was, and since when
        bool resync = false;
    };

    u32 Target(const Object& o, PlayerId peer) const;
    void Touch(Object& o);
    void Queue(Peer& p, PlayerId id, const Object& o);
    bool Encode(const Object& o, PlayerId peer, u32 acked, u32 gen, std::size_t room, Bytes& out, u32& ver) const;
    PeerObj& Of(Peer& p, ObjKey key);
    void Purge(ObjKey key);
    void PurgeAll();
    void Bury(ObjKey key, u32 ver, u16 epoch);
    void Note(ObjKey key, u64 fields, bool added, bool removed, bool owner);
    void ApplyFromHost(ObjKey key, u8 flags, PlayerId owner, u16 epoch, u32 ver, u32 gen, std::vector<std::pair<unsigned, Bytes>>& f);
    void ApplyFromGuest(PlayerId from, ObjKey key, u8 flags, u16 epoch, u32 ver, u32 gen, std::vector<std::pair<unsigned, Bytes>>& f);
    void Baseline(Peer& p, PeerObj& po);
    void End(Peer& p, ObjKey key, u32 gen);
    void Forget(PeerObj& po) { po.acked = po.sent = 0; po.last_ms = 0; po.gen = ++clock_; }

    PlayerId self_ = kHost;
    bool have_self_ = false;
    std::map<u8, TypeInfo> types_;
    std::unordered_map<ObjKey, Object> objects_;
    std::map<PlayerId, Peer> peers_;
    std::unordered_map<ObjKey, Change> changes_;
    std::vector<ObjKey> change_order_;
    u32 clock_ = 0;
    u64 now_ms_ = 0;      // of the last Fill
    // Guest: removed objects, the host's version of their end and which one under that key it was: a late packet revives nothing, and
    // what is made anew under the key is told from the one before.
    struct Grave { u32 ver = 0; u16 epoch = 0; };
    std::unordered_map<ObjKey, Grave> graves_;
    std::vector<ObjKey> grave_order_;
    std::size_t grave_next_ = 0;
    bool baseline_seen_ = false;
    u64 rejected_ = 0;
    std::map<PlayerId, u32> made_;   // host: how many records there are of objects that guests made, by who made them
};

} // namespace st2
