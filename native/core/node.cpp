// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "node.hpp"

#include <algorithm>
#include <cstdio>

namespace st2 {
namespace {
constexpr u8 kHello = 1, kWelcome = 2, kReject = 3, kData = 4;
constexpr char kMagic[4] = {'S', 'T', '2', 'L'};
constexpr std::size_t kHelloSize = 400;  // larger than any answer to it: the host is no amplifier
constexpr std::size_t kMac = 16;
constexpr u64 kSilent = 3000;            // a line that says nothing for so long is gone: a living one speaks five times a second
constexpr u16 kEvBaselineDone = 1, kEvDigest = 2, kEvKicked = 3;
constexpr std::size_t kMaxWaiting = 32u << 20;   // bytes of one guest's events that wait for the host's game

void AddMac(Bytes& b, const HmacKey& key) {
    u8 tag[kSha256Size];
    Hmac(key, b.data(), b.size(), tag);
    b.insert(b.end(), tag, tag + kMac);
}
bool MacOk(const u8* d, std::size_t n, const HmacKey& key) {
    if (n < kMac) return false;
    u8 tag[kSha256Size];
    Hmac(key, d, n - kMac, tag);
    return ConstantTimeEqual(tag, d + n - kMac, kMac);
}
// A name comes from another PC and goes into logs, one line each.
std::string OneLine(std::string s) {
    for (char& c : s) if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) c = ' ';
    return s;
}
HmacKey Psk(const std::string& secret) {
    const std::string key = "stranded-together-2/psk/" + secret;
    HmacKey k;
    HmacKeyInit(k, key.data(), key.size());
    return k;
}
LinkKeys Keys(const HmacKey& psk, const u8* ng, const u8* nh, bool host) {
    u8 ctx[32], g2h[kSha256Size], h2g[kSha256Size], sid[kSha256Size];
    std::memcpy(ctx, ng, 16);
    std::memcpy(ctx + 16, nh, 16);
    Kdf(psk, "g2h", ctx, 32, g2h);
    Kdf(psk, "h2g", ctx, 32, h2g);
    Kdf(psk, "sid", ctx, 32, sid);
    LinkKeys k;
    HmacKeyInit(k.tx, host ? h2g : g2h, kSha256Size);
    HmacKeyInit(k.rx, host ? g2h : h2g, kSha256Size);
    std::memcpy(&k.sid, sid, 4);
    return k;
}
}  // namespace

const char* RejectName(RejectReason r) {
    switch (r) {
    case RejectReason::none: return "none";
    case RejectReason::bad_code: return "wrong join code";
    case RejectReason::version: return "different mod version";
    case RejectReason::full: return "the session is full";
    case RejectReason::banned: return "removed by the host";
    case RejectReason::closed: return "the host closed the session";
    case RejectReason::game: return "different game version";
    }
    return "?";
}

Node::Node(Transport& transport, NodeConfig config, Random random, Log log)
    : transport_(transport), config_(std::move(config)), random_(std::move(random)), log_(std::move(log)) {
    config_.max_players = std::clamp(config_.max_players, 2u, 250u);
    psk_ = Psk(config_.secret);
    TypeInfo t;
    t.name = "player";
    t.fields = kPfFields;
    t.interval_ms = 100;
    t.priority = 50;
    replica_.Register(kTypePlayer, t);
    if (config_.host) {
        random_(reinterpret_cast<u8*>(&epoch_), 8);
        self_ = kHost;
        replica_.SetSelf(kHost);
        state_ = State::up;
        PublishPlayer(kHost, config_.name, config_.self_addr, PlayerState::here);
    } else {
        state_ = State::joining;
        random_(ng_, 16);
    }
}
Node::~Node() = default;

void Node::PublishPlayer(PlayerId id, const std::string& name, Addr addr, PlayerState state) {
    const ObjKey k = MakeKey(kTypePlayer, id);
    replica_.Create(k, kHost);
    replica_.Set(k, kPfName, name.data(), name.size());
    replica_.Set(k, kPfAddr, &addr, sizeof addr);
    SetState(id, state);
}
void Node::SetState(PlayerId id, PlayerState state) {
    const u8 s = static_cast<u8>(state);
    replica_.Set(MakeKey(kTypePlayer, id), kPfState, &s, 1);
}
std::string Node::PlayerName(PlayerId id) const {
    const Object* o = replica_.Find(MakeKey(kTypePlayer, id));
    return o ? OneLine(std::string(o->at(kPfName).begin(), o->at(kPfName).end())) : std::string();
}
std::vector<PlayerId> Node::Players() const {
    std::vector<PlayerId> v;
    replica_.ForEach(kTypePlayer, [&](const Object& o) { v.push_back(static_cast<PlayerId>(KeyId(o.key))); });
    std::sort(v.begin(), v.end());
    return v;
}

std::unique_ptr<Link> Node::MakeLink(PlayerId peer, Addr addr, const LinkKeys& keys, u64 now_ms) {
    Link::Hooks h;
    h.send = [this, addr](const u8* d, std::size_t n) { transport_.Send(addr, d, n); };
    h.message = [this, peer](Chan c, const Bytes& m) { OnMessage(peer, c, m); };
    h.block = [this, peer](Reader& r) { replica_.OnBlock(peer, r); };
    h.fill = [this, peer](Bytes& out, std::size_t room, u32& cookie) { return replica_.Fill(peer, out, room, cookie, now_ms_); };
    h.outcome = [this, peer](u32 cookie, bool ok) { replica_.Outcome(peer, cookie, ok); };
    return std::make_unique<Link>(keys, config_.link, std::move(h), now_ms, line_);
}

// ------------------------------------------------------------------ joining

void Node::SendHello(u64 now_ms) {
    hello_ms_ = now_ms;
    Bytes b;
    Writer w(b);
    w.U8(kHello);
    w.Raw(kMagic, 4);
    w.U16(kProtocol);
    w.Raw(ng_, 16);
    w.Str(config_.build.substr(0, 40));
    w.U64(config_.token);
    w.Str(config_.name.substr(0, 64));
    w.Str(config_.game.substr(0, 40));
    b.resize(kHelloSize - kMac, 0);
    AddMac(b, psk_);
    transport_.Send(config_.host_addr, b.data(), b.size());
}

void Node::Reject(Addr to, RejectReason why, const u8* ng) {
    // At most 20 a second in total.
    if (now_ms_ > reject_window_ms_ + 1000) { reject_window_ms_ = now_ms_; reject_count_ = 0; }
    if (++reject_count_ > 20) return;
    Bytes b;
    Writer w(b);
    w.U8(kReject);
    w.Raw(kMagic, 4);
    w.U8(static_cast<u8>(why));
    w.Raw(ng, 16);
    w.Str(config_.build.substr(0, 40));
    w.Str(config_.game.substr(0, 40));
    AddMac(b, psk_);
    transport_.Send(to, b.data(), b.size());
}

PlayerId Node::FreeId() const {
    for (unsigned i = 1; i < config_.max_players; ++i) {
        const PlayerId id = static_cast<PlayerId>(i);
        if (peers_.count(id)) continue;
        if (std::any_of(pending_.begin(), pending_.end(), [&](const Pending& p) { return p.id == id; })) continue;
        return id;
    }
    return kNobody;
}

void Node::OnHello(Addr from, const u8* data, std::size_t size, u64 now_ms) {
    if (!config_.host || size != kHelloSize) return;
    Reader r(data + 1, size - 1 - kMac);
    const u8* magic = r.Take(4);
    if (!magic || std::memcmp(magic, kMagic, 4) != 0) return;
    const u16 proto = r.U16();
    u8 ng[16];
    std::memcpy(ng, r.Take(16), 16);
    if (!MacOk(data, size, psk_)) { Reject(from, RejectReason::bad_code, ng); return; }
    const std::string build = OneLine(r.Str(40));
    const u64 token = r.U64();
    const std::string name = OneLine(r.Str(64)), game = OneLine(r.Str(40));
    if (!r.ok()) return;
    if (proto != kProtocol || build != config_.build) {
        log_("refused " + name + ": mod version " + build + ", ours is " + config_.build);
        Reject(from, RejectReason::version, ng);
        return;
    }
    if (game != config_.game) {
        log_("refused " + name + ": game version " + game + ", ours is " + config_.game);
        Reject(from, RejectReason::game, ng);
        return;
    }
    if (std::find(banned_.begin(), banned_.end(), token) != banned_.end()) { Reject(from, RejectReason::banned, ng); return; }
    for (Pending& p : pending_) {
        if (p.addr == from && std::memcmp(p.ng, ng, 16) == 0) { SendWelcome(p, now_ms); return; }
    }
    Pending p;
    p.addr = from;
    std::memcpy(p.ng, ng, 16);
    p.token = token;
    p.name = name;
    p.at_ms = now_ms;
    p.id = kNobody;
    // A returning player gets his place back. But a player may have been given a used copy of the mod's folder, and the token with it: he is
    // not the one who is in already, whose line lives on. Which of the two it is shows within three seconds; he asks again until then.
    bool wait = false;
    for (auto& [id, peer] : peers_) {
        if (peer.token != token) continue;
        if (Gone(peer, from, now_ms)) {
            if (p.id == kNobody || peer.addr == from) p.id = id;
            continue;
        }
        if (now_ms > peer.rival_last_ms + 12000) peer.rival_ms = now_ms;      // whom a full session refused asks every 5 s, and one of those may get lost
        peer.rival_last_ms = now_ms;
        if (peer.link->last_rx_ms() < peer.rival_ms + 1000) wait = true;
    }
    if (p.id == kNobody && wait) return;
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&](const Pending& q) { return q.token == token && q.addr == from; }), pending_.end());
    if (p.id == kNobody) p.id = FreeId();
    if (p.id == kNobody) {
        // Full: a place that is only kept for somebody who has been away for a while goes to somebody who is here.
        const Peer* oldest = nullptr;
        for (auto& [id, peer] : peers_) if (!peer.link && now_ms > peer.lost_ms + config_.give_place_ms && (!oldest || peer.lost_ms < oldest->lost_ms)) oldest = &peer;
        if (oldest) { const PlayerId id = oldest->id; Leave(id, "the place was needed"); p.id = id; }
    }
    if (p.id == kNobody || pending_.size() > 64) { Reject(from, RejectReason::full, ng); return; }
    random_(p.nh, 16);
    p.keys = Keys(psk_, ng, p.nh, true);
    SendWelcome(p, now_ms);
    pending_.push_back(std::move(p));
}
// The line of this player is no more: he may have his place back at this address.
bool Node::Gone(const Peer& p, Addr now_at, u64 now_ms) const {
    return !p.link || p.addr == now_at || now_ms > std::max(p.link->last_rx_ms(), stood_ms_) + kSilent;
}

void Node::SendWelcome(const Pending& p, u64 now_ms) {
    Bytes b;
    Writer w(b);
    w.U8(kWelcome);
    w.Raw(kMagic, 4);
    w.Raw(p.ng, 16);
    w.Raw(p.nh, 16);
    w.U8(p.id);
    w.U64(epoch_);
    w.U64(now_ms);
    AddMac(b, psk_);
    transport_.Send(p.addr, b.data(), b.size());
}

void Node::OnWelcome(Addr from, const u8* data, std::size_t size, u64 now_ms) {
    if (config_.host || from != config_.host_addr || state_ == State::up || !MacOk(data, size, psk_)) return;
    Reader r(data + 1, size - 1 - kMac);
    r.Take(4);
    const u8 *ng = r.Take(16), *nh = r.Take(16);
    const PlayerId id = r.U8();
    const u64 epoch = r.U64(), clock = r.U64();
    if (!r.ok() || std::memcmp(ng, ng_, 16) != 0) return;
    // Another session of the host's (he restarted), or another number: nothing of the old one counts.
    if (epoch_ && epoch != epoch_) replica_.SetSelf(kNobody);
    if (epoch != epoch_) clock_ms_ = static_cast<double>(clock) - static_cast<double>(now_ms);   // good enough until the first round trip
    epoch_ = epoch;
    self_ = id;
    replica_.SetSelf(id);
    replica_.AddPeer(kHost);
    Peer& p = peers_[kHost];
    p = Peer{};
    p.id = kHost;
    p.addr = from;
    p.link = MakeLink(kHost, from, Keys(psk_, ng, nh, false), now_ms);
    state_ = State::up;
    reject_ = RejectReason::none;
    ++generation_;
    random_(ng_, 16);  // the next join is another one
    log_("in the session as player " + std::to_string(id));
}

void Node::OnReject(Addr from, const u8* data, std::size_t size, u64 now_ms) {
    if (config_.host || from != config_.host_addr || size < 1 + 4 + 1 + 16 + 1 + kMac) return;
    Reader r(data + 1, size - 1 - kMac);
    r.Take(4);
    const RejectReason why = static_cast<RejectReason>(r.U8());
    const u8* ng = r.Take(16);
    if (!r.ok()) return;
    if (why == RejectReason::closed) {  // "no such session here": only a hint, anybody could send it
        stale_hint_ms_ = now_ms;
        return;
    }
    if (std::memcmp(ng, ng_, 16) != 0 || state_ == State::up) return;
    // With another secret the host cannot prove itself; believed for showing only: asking goes on, slower.
    if (!MacOk(data, size, psk_) && why != RejectReason::bad_code) return;
    const std::string build = OneLine(r.Str(40)), game = OneLine(r.Str(40));
    if (reject_ != why) log_(std::string("the host refused: ") + RejectName(why) + " (his version " + build + ", game " + game + ")");
    host_build_ = why == RejectReason::version ? build : "";
    host_game_ = why == RejectReason::game ? game : "";
    reject_ = why;
    reject_at_ms_ = now_ms;
    state_ = State::rejected;
}

void Node::Commit(Pending& p, u64 now_ms) {
    auto it = peers_.find(p.id);
    const bool back = it != peers_.end() && it->second.token == p.token && Gone(it->second, p.addr, now_ms);
    if (it != peers_.end() && !back) return;
    Peer& peer = peers_[p.id];
    peer.id = p.id;
    peer.token = p.token;
    peer.name = p.name;
    peer.addr = p.addr;
    peer.lost_ms = peer.rival_last_ms = 0;
    peer.synced = peer.flooded = false;
    peer.waiting = 0;
    peer.link = MakeLink(p.id, p.addr, p.keys, now_ms);
    PublishPlayer(p.id, p.name, p.addr, PlayerState::joining);
    replica_.AddPeer(p.id);
    log_(p.name + (back ? " is back as player " : " joined as player ") + std::to_string(p.id));
}

void Node::Lose(Peer& p, const char* why, u64 now_ms) {
    log_("the line to " + (config_.host ? p.name : std::string("the host")) + " is down: " + why);
    p.link.reset();
    p.lost_ms = now_ms ? now_ms : 1;
    transport_.Forget(p.addr);
    replica_.DropPeer(p.id);
    if (config_.host) SetState(p.id, PlayerState::away);
}

void Node::Leave(PlayerId id, const char* why) {
    auto it = peers_.find(id);
    if (it == peers_.end()) return;
    log_(it->second.name + " left (" + why + ")");
    if (it->second.link) transport_.Forget(it->second.addr);
    peers_.erase(it);
    replica_.PlayerLeft(id);
    replica_.Remove(MakeKey(kTypePlayer, id));
}

bool Node::Kick(PlayerId id, bool ban, u64 now_ms) {
    auto it = peers_.find(id);
    if (!config_.host || it == peers_.end()) return false;
    if (ban) banned_.push_back(it->second.token);
    if (it->second.link) it->second.link->SendClose(now_ms);
    Leave(id, "removed by the host");
    return true;
}

// ------------------------------------------------------------------ messages

bool Node::Deliver(PlayerId to, u16 id, PlayerId from, PlayerId target, const Bytes& data, Chan chan) {
    auto it = peers_.find(to);
    if (it == peers_.end() || !it->second.link) return false;
    Bytes m;
    m.reserve(data.size() + 4);
    Writer w(m);
    w.U16(id);
    w.U8(from);
    w.U8(target);
    w.Raw(data.data(), data.size());
    return it->second.link->SendMessage(chan, std::move(m));
}

bool Node::Send(PlayerId to, u16 id, Bytes data, Chan chan) {
    if (state_ != State::up) return false;
    if (to == self_) { events_.push_back({id, self_, std::move(data)}); return true; }
    if (!config_.host) return Deliver(kHost, id, self_, to, data, chan);
    if (to != kEverybody) return Deliver(to, id, kHost, to, data, chan);
    bool all = true;
    for (auto& [pid, p] : peers_) if (p.link) all &= Deliver(pid, id, kHost, to, data, chan);
    return all;
}

void Node::OnMessage(PlayerId peer, Chan chan, const Bytes& m) {
    Reader r(m);
    const u16 id = r.U16();
    PlayerId from = r.U8();
    const PlayerId to = r.U8();
    if (!r.ok()) return;
    if (config_.host) from = peer;  // nobody speaks for somebody else
    Bytes data(m.begin() + 4, m.end());
    if (id < 16) {
        if (id == kEvBaselineDone && !config_.host) {
            replica_.BaselineDone();
            log_("the host's world is here in full");
        }
        if (id == kEvDigest && config_.host) { Reader d(data); replica_.OnDigest(peer, d); }
        return;
    }
    if (config_.host) {
        if (auto h = host_only_.find(id); h != host_only_.end()) { log_("dropped a host-only message " + std::to_string(id) + " from a guest"); return; }
        if (to == kEverybody) {
            for (auto& [pid, p] : peers_) if (pid != peer && p.link) Deliver(pid, id, from, to, data, chan);
        } else if (to != kHost) {
            Deliver(to, id, from, to, data, chan);
            return;
        }
    }
    if (config_.host) {
        // The game's thread takes them once a frame, but not while it loads: one guest must not fill the memory meanwhile.
        auto it = peers_.find(peer);
        if (it == peers_.end() || it->second.flooded) return;
        it->second.waiting += data.size() + sizeof(Event);
        if (it->second.waiting > kMaxWaiting) { it->second.flooded = true; return; }
    }
    events_.push_back({id, from, std::move(data)});
}

std::vector<Event> Node::TakeEvents() {
    std::vector<Event> v;
    v.swap(events_);
    for (auto& [id, p] : peers_) p.waiting = 0;
    return v;
}
std::size_t Node::BulkLeft(PlayerId to) const {
    auto it = peers_.find(to);
    return it == peers_.end() || !it->second.link ? 0 : it->second.link->queued_bytes(Chan::bulk);
}
int Node::BulkArriving() const {
    auto it = peers_.find(kHost);
    return it == peers_.end() || !it->second.link ? -1 : it->second.link->arriving(Chan::bulk);
}

// ------------------------------------------------------------------ the clockwork

void Node::OnDatagram(Addr from, const u8* data, std::size_t size, u64 now_ms) {
    if (!size) return;
    if (data[0] != kData) {
        if (size < 5 + kMac || std::memcmp(data + 1, kMagic, 4) != 0) return;
        if (data[0] == kHello) OnHello(from, data, size, now_ms);
        else if (data[0] == kWelcome) OnWelcome(from, data, size, now_ms);
        else if (data[0] == kReject) OnReject(from, data, size, now_ms);
        return;
    }
    if (size < 9) return;
    u32 sid;
    std::memcpy(&sid, data + 1, 4);
    for (auto& [id, p] : peers_) if (p.link && p.addr == from && p.link->sid() == sid) { p.link->OnDatagram(data, size, now_ms); return; }
    if (!config_.host) return;
    for (std::size_t i = 0; i < pending_.size(); ++i) {
        Pending& p = pending_[i];
        if (p.addr != from || p.keys.sid != sid) continue;
        if (size <= kTagSize) return;              // before the subtraction below: too short a packet must not become a huge length
        u8 tag[kSha256Size];
        Hmac(p.keys.rx, data, size - kTagSize, tag);
        if (!ConstantTimeEqual(tag, data + size - kTagSize, kTagSize)) return;
        Pending q = std::move(p);
        pending_.erase(pending_.begin() + static_cast<std::ptrdiff_t>(i));
        Commit(q, now_ms);
        if (auto it = peers_.find(q.id); it != peers_.end() && it->second.link && it->second.link->sid() == sid) it->second.link->OnDatagram(data, size, now_ms);
        return;
    }
    // A guest of a session that is gone (this game was restarted): it need not wait for its timeout.
    const u8 none[16]{};
    Reject(from, RejectReason::closed, none);
}

void Node::Tick(u64 now_ms) {
    std::lock_guard g(mutex_);
    if (now_ms > now_ms_ + 1000) stood_ms_ = now_ms;
    now_ms_ = now_ms;
    if (!joining_since_ms_) joining_since_ms_ = now_ms;
    transport_.Receive([&](Addr from, const u8* d, std::size_t n) { OnDatagram(from, d, n, now_ms); });
    if (!config_.host) {
        auto it = peers_.find(kHost);
        if (state_ == State::up && it != peers_.end() && it->second.link) {
            Link& l = *it->second.link;
            if (l.has_clock()) clock_ms_ = l.clock_offset_ms();
            // A stranger can send the hint, so it only counts when the host is silent as well.
            const bool gone = stale_hint_ms_ && now_ms < stale_hint_ms_ + 1000 && now_ms > l.last_rx_ms() + 1500;
            const char* why = l.failed() ? "too much was waiting to be sent" : l.peer_closed() ? "the host closed it"
                              : l.TimedOut(now_ms) ? "nothing heard for 10 s" : gone ? "the host started another session" : nullptr;
            if (why) {
                closed_ = l.peer_closed();
                Lose(it->second, why, now_ms);
                state_ = State::joining;
                joining_since_ms_ = now_ms;
                stale_hint_ms_ = 0;
            }
        }
        if (state_ != State::up) {
            const u64 wait = state_ == State::rejected ? 5000 : now_ms < joining_since_ms_ + 30000 ? 300 : 1500;
            if (now_ms >= hello_ms_ + wait) SendHello(now_ms);
        }
    } else {
        pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&](const Pending& p) { return now_ms > p.at_ms + 10000; }), pending_.end());
        std::vector<PlayerId> leave;
        for (auto& [id, p] : peers_) {
            if (!p.link) {
                if (now_ms > p.lost_ms + config_.keep_place_ms) leave.push_back(id);
                continue;
            }
            if (p.link->peer_closed()) { leave.push_back(id); continue; }
            if (p.link->failed()) { Lose(p, "too much was waiting", now_ms); continue; }
            if (p.flooded) { p.link->SendClose(now_ms); Lose(p, "he sent more than this game could take", now_ms); continue; }
            if (p.link->TimedOut(now_ms)) { Lose(p, "nothing heard for 10 s", now_ms); continue; }
            if (replica_.TakeResync(id)) { p.link->SendClose(now_ms); Lose(p, "its copy of the world differed, starting afresh", now_ms); continue; }
            if (replica_.TakeBaselineDone(id)) {
                p.synced = true;
                Deliver(id, kEvBaselineDone, kHost, id, {}, Chan::control);
                SetState(id, PlayerState::here);
                log_(p.name + " has the whole world state");
            }
            if (now_ms > p.ping_ms + 2000) {
                p.ping_ms = now_ms;
                const u16 ping = static_cast<u16>(std::min(p.link->stats().rtt_ms, 60000.0));
                if (std::abs(static_cast<int>(ping) - p.ping_told) > 5 + p.ping_told / 8) {
                    p.ping_told = ping;
                    replica_.Set(MakeKey(kTypePlayer, id), kPfPing, &ping, 2);
                }
            }
        }
        for (PlayerId id : leave) Leave(id, peers_[id].link ? "said goodbye" : "did not come back");
    }
    if (!config_.host && state_ == State::up && replica_.baseline_done() && now_ms > digest_ms_ + 2000) {
        digest_ms_ = now_ms;
        Bytes d;
        replica_.WriteDigest(d);
        Deliver(kHost, kEvDigest, self_, kHost, d, Chan::control);
    }
    line_.Tick(now_ms);
}

bool Node::Join(const std::string& secret, Addr host_addr) {
    std::lock_guard g(mutex_);
    if (config_.host || state_ == State::up) return false;
    config_.secret = secret;
    config_.host_addr = host_addr;
    psk_ = Psk(secret);
    peers_.clear();
    replica_.SetSelf(kNobody);
    state_ = State::joining;
    reject_ = RejectReason::none;
    epoch_ = hello_ms_ = joining_since_ms_ = stale_hint_ms_ = 0;
    closed_ = false;
    random_(ng_, 16);
    return true;
}

void Node::Close(u64 now_ms) {
    std::lock_guard g(mutex_);
    for (auto& [id, p] : peers_) if (p.link) for (int i = 0; i < 3; ++i) p.link->SendClose(now_ms);
    if (config_.host) return;
    peers_.clear();
    state_ = State::off;
}

std::vector<PeerStatus> Node::Status() const {
    std::vector<PeerStatus> v;
    for (auto& [id, p] : peers_) {
        PeerStatus s;
        s.id = id;
        s.name = config_.host ? p.name : PlayerName(kHost);
        s.addr = p.addr;
        s.state = !p.link ? PlayerState::away : (config_.host ? p.synced : replica_.baseline_done()) ? PlayerState::here : PlayerState::joining;
        s.synced = config_.host ? p.synced : replica_.baseline_done();
        if (p.link) { s.link = p.link->stats(); s.queued = p.link->queued_bytes(); }
        s.health = replica_.Health(id);
        v.push_back(std::move(s));
    }
    return v;
}

} // namespace st2
