// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "replica.hpp"

#include <algorithm>

namespace st2 {
namespace {
constexpr u8 kDead = 1;
constexpr u8 kPart = 2;  // more fields follow: nobody may take the object over on half a state
constexpr u8 kOwn = 4;   // the guest who says this made the object: it may be one the host does not know, or knows only as ended
constexpr std::size_t kEntryHead = 8 + 1 + 1 + 2 + 4 + 4 + 8;  // key, flags, owner, epoch, version, telling, field mask
constexpr std::size_t kGraves = 4096;
constexpr std::size_t kEnded = 1024;
constexpr u64 kSuspectMs = 1500;  // less than the time between two summaries
u64 Mix(u64 x) {
    x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27; x *= 0x94D049BB133111EBull;
    return x ^ x >> 31;
}
bool Later(u16 a, u16 b) { return static_cast<i16>(static_cast<u16>(a - b)) > 0; }
}  // namespace

void Replica::Register(u8 type, TypeInfo info) {
    info.fields = std::min(info.fields, kMaxFields);
    types_[type] = std::move(info);
}
const TypeInfo* Replica::Type(u8 t) const {
    auto it = types_.find(t);
    return it == types_.end() ? nullptr : &it->second;
}
std::vector<PlayerId> Replica::peers() const {
    std::vector<PlayerId> v;
    for (auto& [id, p] : peers_) v.push_back(id);
    return v;
}

std::size_t Replica::Records(PlayerId peer) const {
    auto it = peers_.find(peer);
    return it == peers_.end() ? 0 : it->second.objs.size();
}

void Replica::SetSelf(PlayerId self) {
    if (have_self_ && self != self_) {
        // Another number: what this game made carries the old one, and what carries the new one was made by somebody who had it before.
        std::vector<ObjKey> gone;
        for (auto& [k, o] : objects_) if (IsMade(k) && (MadeBy(k) == self_ || MadeBy(k) == self) && Type(KeyType(k))->players_create) gone.push_back(k);
        for (ObjKey k : gone) { Note(k, 0, false, true, false); objects_.erase(k); }
        // The owners' numbers are of the old session too: another player may have this game's new one.
        for (auto& [k, o] : objects_) o.owner = kNobody;
    }
    self_ = self;
    have_self_ = true;
}

void Replica::Note(ObjKey key, u64 fields, bool added, bool removed, bool owner) {
    auto [it, fresh] = changes_.try_emplace(key);
    Change& c = it->second;
    if (fresh) { c.key = key; c.known = !added; change_order_.push_back(key); }
    if (added) { c.added = true; c.removed = false; }
    if (removed) {
        c.removed = true;
        c.fields = 0;
    } else {
        c.fields |= fields;
    }
    c.owner |= owner;
}

std::vector<Change> Replica::TakeChanges() {
    std::vector<Change> out;
    out.reserve(change_order_.size());
    for (ObjKey k : change_order_) {
        Change& c = changes_[k];
        if (c.added && c.removed) {
            if (!c.known) continue;  // came and went unseen
            c.added = false;
        }
        out.push_back(c);
    }
    changes_.clear();
    change_order_.clear();
    return out;
}

const Object* Replica::Find(ObjKey key) const {
    auto it = objects_.find(key);
    return it == objects_.end() || it->second.dead ? nullptr : &it->second;
}
bool Replica::Mine(ObjKey key) const {
    const Object* o = Find(key);
    return o && o->owner == self_;
}
void Replica::ForEach(u8 type, const std::function<void(const Object&)>& f) const {
    for (auto& [k, o] : objects_) if (KeyType(k) == type && !o.dead) f(o);
}
std::size_t Replica::Count(u8 type) const {
    std::size_t n = 0;
    ForEach(type, [&](const Object&) { ++n; });
    return n;
}

// The version `peer` should stand at. An owner is only told what it cannot know itself: that it owns the thing, the state at that
// moment, and its end.
u32 Replica::Target(const Object& o, PlayerId peer) const {
    if (self_ != kHost) return o.owner == self_ ? o.ver : 0;
    if (o.owner == peer) return o.dead ? o.ver : o.own_ver;
    return o.ver;
}

Replica::PeerObj& Replica::Of(Peer& p, ObjKey key) {
    auto [it, fresh] = p.objs.try_emplace(key);
    if (fresh) it->second.gen = ++clock_;
    return it->second;
}

void Replica::Queue(Peer& p, PlayerId id, const Object& o) {
    const u32 target = Target(o, id);
    if (!target) return;
    PeerObj& po = Of(p, o.key);
    if (po.queued || po.acked >= target) return;
    po.queued = true;
    p.dirty.push_back(o.key);
}
void Replica::Touch(Object& o) {
    for (auto& [id, p] : peers_) Queue(p, id, o);
}

Object* Replica::Create(ObjKey key, PlayerId owner) {
    const TypeInfo* t = Type(KeyType(key));
    if (!t) return nullptr;
    if (owner == kNobody) owner = self_;
    auto it = objects_.find(key);
    if (it != objects_.end() && !it->second.dead) return &it->second;
    if (self_ != kHost && (!t->players_create || !IsMade(key) || MadeBy(key) != self_ || owner != self_)) return nullptr;
    // A key that just died and is made again: the same record goes on, so every version stays above what peers have confirmed.
    Object& o = objects_[key];
    u16 epoch = o.key ? static_cast<u16>(o.epoch + 1) : 0;
    if (auto g = graves_.find(key); !o.key && g != graves_.end()) epoch = static_cast<u16>(g->second.epoch + 1);
    o = Object{};
    o.key = key;
    o.owner = owner;
    o.epoch = epoch;
    o.ver = o.own_ver = ++clock_;
    o.fields.resize(t->fields);
    // Never written is a state like any other: a former owner may have filled a field here that nobody else ever saw.
    for (Field& f : o.fields) f.ver = o.ver;
    // The host may have heard of the end already: only a newer telling than that one is this object.
    if (self_ != kHost && epoch) for (auto& [id, p] : peers_) Forget(Of(p, key));
    Touch(o);
    return &o;
}

bool Replica::Set(ObjKey key, unsigned field, const void* data, std::size_t size) {
    auto it = objects_.find(key);
    if (it == objects_.end() || it->second.dead || it->second.owner != self_) return false;
    Object& o = it->second;
    if (field >= o.fields.size() || size > kMaxField) return false;
    Field& f = o.fields[field];
    if (f.data.size() == size && (!size || std::memcmp(f.data.data(), data, size) == 0)) return true;
    const u8* b = static_cast<const u8*>(data);
    f.data.assign(b, b + size);
    f.ver = o.ver = ++clock_;
    Touch(o);
    return true;
}

bool Replica::Remove(ObjKey key) {
    auto it = objects_.find(key);
    if (it == objects_.end() || it->second.dead) return false;
    Object& o = it->second;
    if (self_ != kHost && o.owner != self_) return false;
    o.dead = true;
    o.ver = ++clock_;
    for (Field& f : o.fields) f.data.clear();
    Touch(o);
    Purge(key);
    return true;
}

bool Replica::SetOwner(ObjKey key, PlayerId owner) {
    auto it = objects_.find(key);
    if (self_ != kHost || it == objects_.end() || it->second.dead) return false;
    Object& o = it->second;
    if (o.owner == owner) return true;
    const PlayerId old = o.owner;
    o.owner = owner;
    ++o.epoch;
    o.ver = o.own_ver = ++clock_;
    // The former owner was never told what it wrote itself, and its last words may not have arrived: it gets the whole state.
    if (auto p = peers_.find(old); p != peers_.end()) {
        Forget(Of(p->second, key));
    }
    if (auto p = peers_.find(owner); p != peers_.end()) Of(p->second, key).in_ver = 0;
    Note(key, 0, false, false, true);
    Touch(o);
    return true;
}

// ------------------------------------------------------------------ peers

void Replica::AddPeer(PlayerId peer) {
    Peer& p = peers_[peer];
    const auto heals = p.heals;
    p = Peer{};
    p.heals = heals;
    if (self_ != kHost) {
        baseline_seen_ = false;
        graves_.clear();
        grave_order_.clear();
        grave_next_ = 0;
        for (auto& [k, o] : objects_) {
            if (o.owner == self_ && IsMade(k) && MadeBy(k) == self_) { o.given = false; continue; }
            o.stale = true;
            o.remote_ver = o.remote_gen = 0;
        }
    }
    PurgeAll();  // he owes no confirmation any more
    for (auto& [k, o] : objects_) {
        if (o.dead) continue;  // it never knew this one
        // An owner knows what he wrote himself, but not if his game was started again. One who only lost the line leaves it unread.
        if (self_ == kHost && o.owner == peer) o.own_ver = o.ver;
        if (!Target(o, peer)) continue;
        Queue(p, peer, o);
        Of(p, k).base = Target(o, peer);
        ++p.baseline_left;
    }
}

void Replica::DropPeer(PlayerId peer) {
    peers_.erase(peer);
    PurgeAll();
}
void Replica::PurgeAll() {
    std::vector<ObjKey> dead;
    for (auto& [k, o] : objects_) if (o.dead) dead.push_back(k);
    for (ObjKey k : dead) Purge(k);
}

void Replica::PlayerLeft(PlayerId player) {
    DropPeer(player);
    std::vector<ObjKey> gone, inherit;
    for (auto& [k, o] : objects_) {
        if (o.dead || o.owner != player) continue;
        const TypeInfo* t = Type(KeyType(k));
        (t && t->dies_with_owner ? gone : inherit).push_back(k);
    }
    for (ObjKey k : gone) { Note(k, 0, false, true, false); Remove(k); }
    for (ObjKey k : inherit) SetOwner(k, kHost);
}

// A dead object is forgotten once every peer that knew it has confirmed the end.
void Replica::Purge(ObjKey key) {
    auto it = objects_.find(key);
    if (it == objects_.end() || !it->second.dead) return;
    for (auto& [id, p] : peers_) {
        auto po = p.objs.find(key);
        if (po != p.objs.end() && (po->second.acked < it->second.ver || po->second.flying)) return;
    }
    for (auto& [id, p] : peers_) {
        auto po = p.objs.find(key);
        if (po == p.objs.end()) continue;
        if (po->second.in_gen) End(p, key, po->second.in_gen);
        p.objs.erase(po);
    }
    if (self_ != kHost) Bury(key, 0, it->second.epoch);
    else if (const TypeInfo* t = Type(KeyType(key)); t && t->players_create && IsMade(key))
        if (auto m = made_.find(MadeBy(key)); m != made_.end() && m->second) --m->second;
    objects_.erase(it);
}
void Replica::Bury(ObjKey key, u32 ver, u16 epoch) {
    if (auto [g, fresh] = graves_.try_emplace(key, Grave{ver, epoch}); !fresh) { g->second = {std::max(ver, g->second.ver), epoch}; return; }
    if (grave_order_.size() < kGraves) { grave_order_.push_back(key); return; }
    graves_.erase(grave_order_[grave_next_]);
    grave_order_[grave_next_] = key;
    grave_next_ = (grave_next_ + 1) % kGraves;
}

void Replica::End(Peer& p, ObjKey key, u32 gen) {
    p.ended.push_back({key, gen});
    if (p.ended.size() > kEnded) p.ended.pop_front();
}

void Replica::Baseline(Peer& p, PeerObj& po) {
    if (po.base) { po.base = 0; if (p.baseline_left) --p.baseline_left; }
}
bool Replica::TakeBaselineDone(PlayerId peer) {
    auto it = peers_.find(peer);
    if (it == peers_.end() || it->second.baseline_told || it->second.baseline_left) return false;
    return it->second.baseline_told = true;
}
void Replica::BaselineDone() {
    std::vector<ObjKey> gone;
    for (auto& [k, o] : objects_) if (o.stale && !o.dead) gone.push_back(k);
    for (ObjKey k : gone) { Note(k, 0, false, true, false); objects_.erase(k); }
    baseline_seen_ = true;
}

// ------------------------------------------------------------------ sending

bool Replica::Encode(const Object& o, PlayerId peer, u32 acked, u32 gen, std::size_t room, Bytes& out, u32& ver) const {
    if (room < kEntryHead) return false;
    const u32 target = Target(o, peer);
    u64 mask = 0;
    std::size_t size = kEntryHead;
    // Whatever does not fit stays for the next packet: the entry then only claims the version it is complete to.
    std::vector<std::pair<u32, unsigned>> want;
    if (!o.dead) for (unsigned i = 0; i < o.fields.size(); ++i)
        if (o.fields[i].ver > acked && o.fields[i].ver <= target) want.push_back({o.fields[i].ver, i});
    std::sort(want.begin(), want.end());
    ver = target;
    for (std::size_t n = 0; n < want.size(); ++n) {
        const std::size_t len = o.fields[want[n].second].data.size() + 2;
        if (size + len > room) {
            if (!n) return false;
            ver = want[n].first - 1;
            break;
        }
        size += len;
        mask |= 1ull << want[n].second;
    }
    Writer w(out);
    w.U64(o.key);
    w.U8(static_cast<u8>((o.dead ? kDead : 0) | (ver < target ? kPart : 0) | (self_ != kHost && !o.given ? kOwn : 0)));
    w.U8(o.owner);
    w.U16(o.epoch);
    w.U32(ver);
    w.U32(gen);
    w.U64(mask);
    for (unsigned i = 0; i < o.fields.size(); ++i) if (mask >> i & 1) w.Blob(o.fields[i].data);
    return true;
}

bool Replica::Fill(PlayerId peer, Bytes& out, std::size_t room, u32& cookie, u64 now_ms) {
    now_ms_ = now_ms;
    auto pit = peers_.find(peer);
    if (pit == peers_.end()) return false;
    Peer& p = pit->second;
    if (!p.ready_built || now_ms >= p.ready_ms + 8) {
        p.ready.clear();
        p.ready_ms = now_ms;
        p.ready_built = true;
        std::vector<std::pair<float, ObjKey>> scored;
        std::size_t keep = 0;
        for (std::size_t i = 0; i < p.dirty.size(); ++i) {
            const ObjKey k = p.dirty[i];
            auto oit = objects_.find(k);
            if (oit == objects_.end()) continue;  // its end is confirmed: nothing is kept of it, no record either
            PeerObj& po = Of(p, k);
            const u32 target = Target(oit->second, peer);
            if (!target || po.acked >= target) { po.queued = false; po.wait_ms = 0; continue; }
            if (!po.wait_ms) po.wait_ms = now_ms;
            p.dirty[keep++] = k;
            if (po.flying && po.sent >= target) continue;  // on its way; Outcome speaks up if it is lost
            const TypeInfo* t = Type(KeyType(k));
            float r = 1;
            if (self_ == kHost && t->relevance && !oit->second.dead) r = std::clamp(t->relevance(peer, k), 0.02f, 1.0f);
            const float wait = static_cast<float>(t->interval_ms) / r;
            const float age = po.last_ms ? static_cast<float>(now_ms - po.last_ms) : 1e6f;
            if (age < wait) continue;
            scored.push_back({t->priority * r * std::min(age / std::max(wait, 1.0f), 100.0f), k});
        }
        p.dirty.resize(keep);
        std::sort(scored.begin(), scored.end());
        for (auto& s : scored) p.ready.push_back(s.second);
    }
    if (!room) return !p.ready.empty();
    std::vector<Peer::Flight> flight;
    unsigned misfits = 0;
    for (std::size_t i = p.ready.size(); i-- > 0 && misfits < 8;) {
        const ObjKey k = p.ready[i];
        auto oit = objects_.find(k);
        if (oit == objects_.end()) { p.ready.erase(p.ready.begin() + static_cast<std::ptrdiff_t>(i)); continue; }
        PeerObj& po = Of(p, k);
        u32 ver = 0;
        const std::size_t before = out.size();
        if (!Encode(oit->second, peer, po.acked, po.gen, room - before, out, ver)) { out.resize(before); ++misfits; continue; }
        flight.push_back({k, ver, po.gen, ver < Target(oit->second, peer)});
        po.sent = std::max(po.sent, ver);
        ++po.flying;
        po.last_ms = now_ms;
        p.ready.erase(p.ready.begin() + static_cast<std::ptrdiff_t>(i));
    }
    if (flight.empty()) return false;
    cookie = p.next_cookie++;
    p.flights[cookie] = std::move(flight);
    return true;
}

void Replica::Outcome(PlayerId peer, u32 cookie, bool delivered) {
    auto pit = peers_.find(peer);
    if (pit == peers_.end()) return;
    Peer& p = pit->second;
    auto fit = p.flights.find(cookie);
    if (fit == p.flights.end()) return;
    const auto flight = std::move(fit->second);
    p.flights.erase(fit);
    for (const auto& [k, ver, gen, part] : flight) {
        auto po = p.objs.find(k);
        if (po == p.objs.end()) continue;
        if (po->second.flying) --po->second.flying;
        auto oit = objects_.find(k);
        const bool current = po->second.gen == gen;
        if (delivered && current) {
            if (ver > po->second.acked) po->second.wait_ms = 0;
            po->second.acked = std::max(po->second.acked, ver);
            if (part) po->second.last_ms = 0;   // the rest of it now: it was due with this, not an interval later (which can be 8 s)
            if (po->second.acked >= po->second.base) Baseline(p, po->second);
        } else if (current) {
            if (po->second.sent == ver) po->second.sent = po->second.acked;
            po->second.last_ms = 0;  // at once, not after another interval
        }
        if (oit != objects_.end()) {
            if (oit->second.dead) { Baseline(p, po->second); Queue(p, peer, oit->second); Purge(k); }
            else Queue(p, peer, oit->second);
        }
    }
}

// ------------------------------------------------------------------ receiving

void Replica::OnBlock(PlayerId from, Reader& r) {
    while (r.ok() && r.left()) {
        const ObjKey key = r.U64();
        const u8 flags = r.U8();
        const PlayerId owner = r.U8();
        const u16 epoch = r.U16();
        const u32 ver = r.U32();
        const u32 gen = r.U32();
        const u64 mask = r.U64();
        std::vector<std::pair<unsigned, Bytes>> f;
        for (unsigned i = 0; i < kMaxFields && r.ok(); ++i) if (mask >> i & 1) f.push_back({i, r.Blob(kMaxField)});
        if (!r.ok()) { ++rejected_; return; }
        const TypeInfo* t = Type(KeyType(key));
        if (!t || (!f.empty() && f.back().first >= t->fields)) { ++rejected_; continue; }
        if (self_ == kHost) ApplyFromGuest(from, key, flags, epoch, ver, gen, f);
        else ApplyFromHost(key, flags, owner, epoch, ver, gen, f);
    }
}

void Replica::ApplyFromHost(ObjKey key, u8 flags, PlayerId owner, u16 epoch, u32 ver, u32 gen, std::vector<std::pair<unsigned, Bytes>>& f) {
    auto it = objects_.find(key);
    // Older than what is here (packets overtake each other)?
    if (it != objects_.end() && (gen < it->second.remote_gen || (gen == it->second.remote_gen && ver <= it->second.remote_ver))) return;
    // This game made it, and has ended it or made it anew since; the host still speaks of the one before. He will hear.
    if (it != objects_.end() && it->second.owner == self_ && !it->second.given && ((flags & kDead) || owner == self_)) {
        const Object& o = it->second;
        if (Later(o.epoch, epoch) || (o.dead && !(flags & kDead) && epoch == o.epoch)) return;
    }
    // Older than its end, or that end once more: what is here now was made after it.
    if (auto g = graves_.find(key); g != graves_.end()) {
        if (flags & kDead ? ver <= g->second.ver : ver < g->second.ver) return;
        if (it == objects_.end() && owner == self_ && IsMade(key) && MadeBy(key) == self_ && !Later(epoch, g->second.epoch)) return;
    }
    if (flags & kDead) {
        Bury(key, ver, epoch);
        if (it == objects_.end()) return;
        const bool known = !it->second.dead;
        objects_.erase(it);
        if (auto p = peers_.find(kHost); p != peers_.end()) p->second.objs.erase(key);
        if (known) Note(key, 0, false, true, false);
        return;
    }
    const bool fresh = it == objects_.end() || it->second.dead;
    Object& o = fresh ? (objects_[key] = Object{}) : it->second;
    if (fresh) {
        o.key = key;
        o.owner = kNobody;
        o.fields.resize(Type(KeyType(key))->fields);
    }
    // Half a state: not to be taken over yet (what is ours already stays ours).
    if ((flags & kPart) && owner == self_ && !(o.owner == self_ && o.epoch == epoch)) owner = kNobody;
    const bool was_mine = !fresh && o.owner == self_ && owner == self_ && o.epoch == epoch;
    const bool new_owner = o.owner != owner || o.epoch != epoch;
    o.owner = owner;
    o.epoch = epoch;
    o.remote_ver = ver;
    o.remote_gen = gen;
    o.stale = false;
    u64 mask = 0;
    if (!was_mine) for (auto& [i, b] : f) {
        if (o.fields[i].data != b) mask |= 1ull << i;
        o.fields[i].data = std::move(b);
        o.fields[i].ver = 0;
    }
    if (owner == self_ && !was_mine) {
        // Ours from here on. The host has all of this: nothing to send until something changes.
        o.ver = o.own_ver = ++clock_;
        o.given = true;
        if (auto p = peers_.find(kHost); p != peers_.end()) {
            PeerObj& po = Of(p->second, key);
            Forget(po);
            po.acked = po.sent = o.ver;
        }
    }
    if (fresh || mask || new_owner) Note(key, mask, fresh, false, new_owner && !fresh);
}

void Replica::ApplyFromGuest(PlayerId from, ObjKey key, u8 flags, u16 epoch, u32 ver, u32 gen, std::vector<std::pair<unsigned, Bytes>>& f) {
    auto pit = peers_.find(from);
    if (pit == peers_.end()) return;
    auto it = objects_.find(key);
    const bool dead = flags & kDead;
    // An object he made himself, in a newer telling than any heard from him on this line: new here, or made anew after its end. The
    // record of the ended one may still be waiting for the others' confirmations, and it may have been another player's, who had his
    // number before him. (Without kOwn it is something he was given; what he wrote before he heard of its end brings nothing back.)
    if (!dead && (flags & kOwn) && Type(KeyType(key))->players_create && IsMade(key) && MadeBy(key) == from) {
        bool anew = false;
        if (it == objects_.end()) {
            anew = true;
            for (const auto& [k, g] : pit->second.ended) anew &= k != key || gen > g;
        } else if (gen > Of(pit->second, key).in_gen) {
            anew = it->second.dead || (it->second.owner == from && Later(epoch, it->second.epoch));
        }
        if (anew) {
            u32& made = made_[from];
            if (it == objects_.end() && made >= kMostMade) { ++rejected_; return; }
            if (it == objects_.end()) ++made;
            if (it != objects_.end()) {
                if (!it->second.dead) Note(key, 0, false, true, false);   // its end never came: the features still know the one before
                it->second.dead = true;
            }
            Create(key, from)->epoch = epoch;
            it = objects_.find(key);
            Of(pit->second, key).in_ver = 0;
            Note(key, 0, true, false, false);
        }
    }
    if (it == objects_.end()) {
        // Its end came before its beginning: that may still be on its way.
        if (dead) End(pit->second, key, gen); else ++rejected_;
        return;
    }
    Object& o = it->second;
    PeerObj& po = Of(pit->second, key);
    po.in_gen = std::max(po.in_gen, gen);
    // The end of something he made anew counts for the one before as well: he may have been quicker than the line.
    const bool skipped = dead && (flags & kOwn) && Later(epoch, o.epoch);
    if (o.dead || o.owner != from || (o.epoch != epoch && !skipped)) {
        // Not its to change (any more). It hears what is true, from the start.
        ++rejected_;
        if (!po.flying) { Forget(po); Queue(pit->second, from, o); }
        return;
    }
    if (ver <= po.in_ver) return;
    po.in_ver = ver;
    if (dead) {
        Note(key, 0, false, true, false);
        Remove(key);
        return;
    }
    u64 mask = 0;
    for (auto& [i, b] : f) {
        if (o.fields[i].data == b) continue;
        o.fields[i].data = std::move(b);
        o.fields[i].ver = o.ver = ++clock_;
        mask |= 1ull << i;
    }
    if (mask) { Note(key, mask, false, false, false); Touch(o); }
}

// ------------------------------------------------------------------ self check

void Replica::WriteDigest(Bytes& out) const {
    struct D { u32 n = 0; u64 x = 0; };
    std::map<u8, D> d;
    for (auto& [k, o] : objects_) {
        if (o.dead || o.stale || o.owner == self_) continue;
        D& e = d[KeyType(k)];
        ++e.n;
        e.x ^= Mix(k ^ Mix(o.remote_ver));
    }
    Writer w(out);
    w.Var(types_.size());
    for (auto& [t, info] : types_) {
        const D& e = d[t];
        w.U8(t);
        w.U32(e.n);
        w.U64(e.x);
    }
}

void Replica::OnDigest(PlayerId from, Reader& r) {
    auto pit = peers_.find(from);
    if (self_ != kHost || pit == peers_.end() || !pit->second.baseline_told) return;
    Peer& p = pit->second;
    struct D { u32 n = 0; u64 x = 0; bool busy = false; };
    std::map<u8, D> d;
    for (auto& [k, o] : objects_) {
        if (o.owner == from) continue;
        D& e = d[KeyType(k)];
        auto po = p.objs.find(k);
        if (o.dead) { e.busy |= po != p.objs.end() && po->second.acked < o.ver; continue; }   // one that others have not confirmed is not his
        if (po == p.objs.end() || po->second.acked < o.ver || po->second.flying) e.busy = true;
        ++e.n;
        e.x ^= Mix(k ^ Mix(o.ver));
    }
    const u64 count = r.Var();
    for (u64 i = 0; i < count; ++i) {
        const u8 t = r.U8();
        const u32 n = r.U32();
        const u64 x = r.U64();
        if (!r.ok()) return;
        const D& e = d[t];
        // Comparable only while the type is at rest; and only a difference that is still there a summary later counts, as this one may
        // have left before our last packet arrived. After a silence several come at once, all of them that old.
        if (e.busy || (n == e.n && x == e.x)) { p.suspect.erase(t); continue; }
        auto [s, fresh] = p.suspect.try_emplace(t, Peer::Suspect{e.x, now_ms_});
        if (fresh || s->second.sum != e.x) { s->second = {e.x, now_ms_}; continue; }
        if (now_ms_ < s->second.at_ms + kSuspectMs) continue;
        p.suspect.erase(s);
        ++p.heals[t];
        if (n > e.n) p.resync = true;
        for (auto& [k, o] : objects_) {
            if (KeyType(k) != t || o.dead || o.owner == from) continue;
            Forget(Of(p, k));  // a new telling, for this player only
            Queue(p, from, o);
        }
    }
}

bool Replica::TakeResync(PlayerId peer) {
    auto it = peers_.find(peer);
    if (it == peers_.end() || !it->second.resync) return false;
    it->second.resync = false;
    return true;
}

std::map<u8, TypeHealth> Replica::Health(PlayerId peer) const {
    std::map<u8, TypeHealth> out;
    for (auto& [t, info] : types_) out[t];
    auto pit = peers_.find(peer);
    if (pit == peers_.end()) return out;
    for (auto& [k, o] : objects_) {
        const u32 target = Target(o, peer);
        if (!target) continue;
        TypeHealth& h = out[KeyType(k)];
        if (!o.dead) ++h.objects;
        auto po = pit->second.objs.find(k);
        if (po != pit->second.objs.end() && po->second.acked >= target) continue;
        ++h.behind;
        if (po != pit->second.objs.end() && po->second.wait_ms && now_ms_ > po->second.wait_ms) h.waiting_ms = std::max(h.waiting_ms, now_ms_ - po->second.wait_ms);
    }
    for (auto& [t, n] : pit->second.heals) out[t].heals = n;
    return out;
}

} // namespace st2
