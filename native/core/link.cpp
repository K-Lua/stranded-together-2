// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "link.hpp"

#include <algorithm>
#include <cmath>

namespace st2 {
namespace {
enum : u8 { kMsgFragment = 1, kMsgBlock = 2, kMsgClose = 3 };
constexpr u8 kData = 4;
constexpr std::size_t kHead = 1 + 4 + 4;             // kind, sid, seq
constexpr std::size_t kInner = 4 + kAckBits / 8 + 8 + 4 + 4;    // ack, bits, clock, echo, echo delay
constexpr std::size_t kHeaders = 28;                 // IP and UDP: the line carries them too
constexpr std::size_t kMaxInFlight = 4096;           // packets
constexpr u64 kStood = 250;                          // ms without a tick: the game stood still
constexpr std::size_t kMaxFragments = (64u << 20) / kFragment + 1;
constexpr std::size_t kMaxOpenMessages = 4096;       // receive side, per channel
void PutBits(Writer& w, const AckBits& b) {
    for (unsigned i = 0; i < kAckBits; i += 64) w.U64((b >> i & AckBits(~0ull)).to_ullong());
}
AckBits TakeBits(Reader& r) {
    AckBits b;
    for (unsigned i = 0; i < kAckBits; i += 64) b |= AckBits(r.U64()) << i;
    return b;
}
}  // namespace

Link::Link(const LinkKeys& keys, const LinkConfig& config, Hooks hooks, u64 now_ms, Line& line)
    : keys_(keys), config_(config), hooks_(std::move(hooks)), last_rx_ms_(now_ms), last_tick_ms_(now_ms), line_(line),
      pace_(config.rate_start) {
    pace_.Restart(now_ms);
    tokens_ = pace_.rate * 0.05;
    line_.links_.push_back(this);
    if (!line_.pace_.found) line_.pace_.rate += config.rate_start;
}
Link::~Link() { std::erase(line_.links_, this); }

bool Link::SendMessage(Chan chan, Bytes message) {
    if (failed_) return false;
    if (message.size() > config_.max_message || queued_ + message.size() > config_.max_queued) {
        failed_ = true;
        return false;
    }
    OutChannel& c = out_[static_cast<unsigned>(chan)];
    OutMessage m;
    m.id = c.next_id++;
    m.state.assign(std::max<std::size_t>(1, (message.size() + kFragment - 1) / kFragment), 0);
    m.open = m.state.size();
    queued_ += message.size();
    c.queued += message.size();
    m.data = std::move(message);
    c.queue.push_back(std::move(m));
    return true;
}

bool Link::PutFragments(Chan chan, Bytes& body, Sent& rec) {
    OutChannel& c = out_[static_cast<unsigned>(chan)];
    bool any = false;
    std::size_t scanned = 0;
    for (OutMessage& m : c.queue) {
        // At most 256 messages of a channel are under way: the receiver's reorder memory stays bounded.
        if (++scanned > 256) break;
        if (m.next >= m.state.size() && !c.lost) continue;
        for (std::size_t i = c.lost ? 0 : m.next; i < m.state.size(); ++i) {
            if (m.state[i] != 0) continue;
            const std::size_t at = i * kFragment, n = std::min(kFragment, m.data.size() - at);
            if (body.size() + n + 20 > kMaxDatagram - kHead - kTagSize) return any;
            Writer w(body);
            w.U8(kMsgFragment);
            w.U8(static_cast<u8>(chan));
            w.Var(m.id);
            w.Var(i);
            w.Var(m.state.size());
            w.Blob(m.data.data() + at, n);
            m.state[i] = 1;
            if (i < m.next) { --c.lost; ++stats_.resent; }
            m.next = std::max(m.next, i + 1);
            rec.frags.push_back({static_cast<u8>(chan), m.id, static_cast<u32>(i)});
            any = true;
        }
    }
    return any;
}

bool Link::WantsToSend() const {
    for (const OutChannel& c : out_) {
        if (c.lost) return true;
        std::size_t scanned = 0;
        for (const OutMessage& m : c.queue) {
            if (++scanned > 256) break;
            if (m.next < m.state.size()) return true;
        }
    }
    return false;
}

void Link::SendPacket(u64 now_ms, bool with_data, bool bulk_first) {
    Bytes body;
    body.reserve(kMaxDatagram);
    Writer w(body);
    w.U32(rx_high_);
    PutBits(w, rx_bits_);
    w.U64(now_ms);
    w.U32(echo_ms_);
    w.U32(static_cast<u32>(echo_rx_ms_ ? now_ms - echo_rx_ms_ : 0));
    Sent rec;
    if (with_data) {
        PutFragments(Chan::control, body, rec);
        PutFragments(Chan::events, body, rec);
        if (bulk_first) PutFragments(Chan::bulk, body, rec);
        while (hooks_.fill) {
            const std::size_t used = body.size() + kHead + kTagSize + 4;
            if (used + 40 > kMaxDatagram) break;
            Bytes block;
            u32 cookie = 0;
            if (!hooks_.fill(block, kMaxDatagram - used, cookie)) { fill_empty_ = true; break; }
            w.U8(kMsgBlock);
            w.Blob(block);
            rec.cookies.push_back(cookie);
        }
        if (!bulk_first) PutFragments(Chan::bulk, body, rec);
    }
    Bytes pkt;
    pkt.reserve(kHead + body.size() + kTagSize);
    Writer p(pkt);
    p.U8(kData);
    p.U32(keys_.sid);
    p.U32(tx_seq_);
    p.Raw(body.data(), body.size());
    u8 tag[kSha256Size];
    Hmac(keys_.tx, pkt.data(), pkt.size(), tag);
    p.Raw(tag, kTagSize);
    rec.seq = tx_seq_++;
    rec.at_ms = now_ms;
    rec.bytes = static_cast<u32>(pkt.size() + kHeaders);
    rec.open = true;
    ++stats_.tx_packets;
    stats_.tx_bytes += pkt.size();
    for (Count* c : {&own_, &shared_}) c->sent += rec.bytes;
    for (double* t : {&tokens_, &line_.tokens_}) *t -= rec.bytes;
    last_tx_ms_ = now_ms;
    ack_owed_ = 0;
    if (!rec.frags.empty() || !rec.cookies.empty()) sent_.push_back(std::move(rec));
    else { rec.open = true; sent_.push_back(std::move(rec)); }
    hooks_.send(pkt.data(), pkt.size());
}

void Link::SendClose(u64 now_ms) {
    Bytes body;
    Writer w(body);
    w.U8(kData);
    w.U32(keys_.sid);
    w.U32(tx_seq_++);
    w.U32(rx_high_);
    PutBits(w, rx_bits_);
    w.U64(now_ms);
    w.U32(0);
    w.U32(0);
    w.U8(kMsgClose);
    u8 tag[kSha256Size];
    Hmac(keys_.tx, body.data(), body.size(), tag);
    w.Raw(tag, kTagSize);
    hooks_.send(body.data(), body.size());
}

bool Link::OnDatagram(const u8* data, std::size_t size, u64 now_ms) {
    if (size < kHead + kInner + kTagSize || data[0] != kData) return false;
    Reader h(data + 1, size - 1);
    if (h.U32() != keys_.sid) return false;
    const u32 seq = h.U32();
    u8 tag[kSha256Size];
    Hmac(keys_.rx, data, size - kTagSize, tag);
    if (!ConstantTimeEqual(tag, data + size - kTagSize, kTagSize)) { ++stats_.bad_tag; return false; }
    // Once only, and not older than what an ack can still name.
    if (seq > rx_high_) {
        const u32 d = seq - rx_high_;
        rx_bits_ <<= d;
        if (rx_high_ && d <= kAckBits) rx_bits_.set(d - 1);
        rx_high_ = seq;
    } else {
        const u32 d = rx_high_ - seq;
        if (d == 0 || d > kAckBits || rx_bits_[d - 1]) { ++stats_.dup; return true; }
        rx_bits_.set(d - 1);
    }
    last_rx_ms_ = now_ms;
    ++stats_.rx_packets;
    stats_.rx_bytes += size;
    Reader r(data + kHead, size - kHead - kTagSize);
    const u32 ack = r.U32();
    const AckBits bits = TakeBits(r);
    const u64 peer_ms = r.U64();
    const u32 echo = r.U32(), echo_delay = r.U32();
    // After a standstill of ours it may have waited here for long: no measure of the line, neither for us nor for the peer.
    const bool stood = now_ms > last_tick_ms_ + kStood;
    if (seq == rx_high_) { echo_ms_ = stood ? 0 : static_cast<u32>(peer_ms); echo_rx_ms_ = now_ms; }
    if (echo && !stood) {
        const double rtt = static_cast<double>(static_cast<i32>(static_cast<u32>(now_ms) - echo - echo_delay));
        if (rtt >= 0 && rtt < 30000) {
            if (srtt_ == 0) { srtt_ = rtt + 0.01; rttvar_ = rtt / 2; }
            rttvar_ += (std::fabs(rtt - srtt_) - rttvar_) / 4;
            srtt_ += (rtt - srtt_) / 8;
            stats_.rtt_ms = srtt_;
            if (!have_clock_ || rtt <= clock_rtt_ + 1 || now_ms > clock_at_ms_ + 20000) {
                clock_offset_ = static_cast<double>(peer_ms) + rtt / 2 - static_cast<double>(now_ms);
                clock_rtt_ = rtt;
                clock_at_ms_ = now_ms;
                have_clock_ = true;
            }
        }
    }
    OnAck(ack, bits, now_ms);
    bool eliciting = false;
    while (r.ok() && r.left()) {
        const u8 kind = r.U8();
        if (kind == kMsgFragment) {
            eliciting = true;
            OnFragment(r);
        } else if (kind == kMsgBlock) {
            eliciting = true;
            const std::size_t n = static_cast<std::size_t>(r.Var());
            const u8* b = r.Take(n);
            if (b && hooks_.block) {
                Reader br(b, n);
                hooks_.block(br);
            }
        } else if (kind == kMsgClose) {
            peer_closed_ = true;
        } else {
            break;
        }
        if (failed_) return true;
    }
    if (eliciting && ack_owed_++ == 0) ack_since_ms_ = now_ms;
    return true;
}

int Link::arriving(Chan c) const {
    const auto& open = in_[static_cast<unsigned>(c)].open;
    return open.empty() ? -1 : static_cast<int>(open.begin()->second.parts.size() * 100 / open.begin()->second.count);
}

void Link::OnFragment(Reader& r) {
    const u8 chan = r.U8();
    const u32 id = static_cast<u32>(r.Var());
    const std::size_t idx = static_cast<std::size_t>(r.Var()), count = static_cast<std::size_t>(r.Var());
    Bytes part = r.Blob(kFragment);
    if (!r.ok() || chan >= kChannels || !count || idx >= count || count > kMaxFragments || (count - 1) * kFragment > config_.max_receive) return;
    // Every part but the last is full, and only a message of 0 bytes has an empty one: what is written down here is never much more than what came.
    if (idx + 1 < count ? part.size() != kFragment : count > 1 && part.empty()) return;
    InChannel& c = in_[chan];
    if (id < c.next_id) return;  // delivered already
    if (id - c.next_id > kMaxOpenMessages) return;
    InMessage& m = c.open[id];
    if (!m.count) m.count = count;
    if (m.count != count || m.parts.contains(static_cast<u32>(idx))) return;
    c.bytes += part.size();
    if (c.bytes > config_.max_waiting) { failed_ = true; return; }
    m.parts.emplace(static_cast<u32>(idx), std::move(part));
    for (auto it = c.open.find(c.next_id); it != c.open.end() && it->second.parts.size() == it->second.count; it = c.open.find(c.next_id)) {
        Bytes all;
        for (const auto& [at, p] : it->second.parts) all.insert(all.end(), p.begin(), p.end());
        c.bytes -= all.size();
        c.open.erase(it);
        ++c.next_id;
        if (hooks_.message) hooks_.message(static_cast<Chan>(chan), all);
    }
}

void Link::Settle(Sent& s, bool delivered, u64 now_ms) {
    const bool late = s.lost;   // it was not lost after all
    s.open = false;
    s.lost = !delivered;
    delivered ? ++stats_.acked : ++stats_.lost;
    stats_.loss = std::max(0.0, stats_.loss + ((delivered ? 0 : 1) - (late ? 1 : stats_.loss)) / 60);
    if (late) { --stats_.lost; slack_ = std::max(slack_, static_cast<double>(now_ms - s.at_ms) - srtt_); }
    for (auto [c, since] : {std::pair{&own_, pace_.since}, std::pair{&shared_, line_.pace_.since}}) {
        if (delivered) c->got += s.bytes;
        if (s.at_ms < since) continue;
        if (late) { --c->lost; continue; }
        ++c->told;
        if (!delivered) ++c->lost;
    }
    for (const FragRef& f : s.frags) {
        OutChannel& c = out_[f.chan];
        if (c.queue.empty() || f.msg < c.queue.front().id) continue;
        const std::size_t at = f.msg - c.queue.front().id;
        if (at >= c.queue.size()) continue;
        OutMessage& m = c.queue[at];
        u8& st = m.state[f.frag];
        if (st == 2) continue;
        if (delivered) {
            if (st == 0) --c.lost;
            st = 2;
            --m.open;
        } else if (st == 1) {
            st = 0;
            ++c.lost;
        }
        while (!c.queue.empty() && c.queue.front().open == 0) {
            queued_ -= c.queue.front().data.size();
            c.queued -= c.queue.front().data.size();
            c.queue.pop_front();
        }
    }
    if (hooks_.outcome) for (u32 k : s.cookies) hooks_.outcome(k, delivered);
}

void Link::OnAck(u32 ack, const AckBits& bits, u64 now_ms) {
    if (ack >= tx_seq_) return;
    acked_high_ = std::max(acked_high_, ack);
    for (Sent& s : sent_) {
        if (s.seq > ack) break;
        if (!s.open && !s.lost) continue;
        const u32 d = ack - s.seq;
        if (d == 0 || (d <= kAckBits && bits[d - 1])) Settle(s, true, now_ms);
    }
}

void Link::DetectLoss(u64 now_ms) {
    const double early = srtt_ + std::max(srtt_ * 0.25 + 15, slack_ + 5), late = std::max(200.0, srtt_ + 4 * rttvar_ + 60);
    for (Sent& s : sent_) {
        if (!s.open) continue;
        const double age = static_cast<double>(now_ms - s.at_ms);
        if (age > late || (acked_high_ >= s.seq + 3 && age > early) || acked_high_ > s.seq + kAckBits) {
            // A bare ack or keepalive carries nothing to repeat and the peer acks it only with its next packet.
            if (s.frags.empty() && s.cookies.empty() && acked_high_ < s.seq + 3) { if (age > 2000) s.open = false; continue; }
            Settle(s, false, now_ms);
        }
    }
    // One taken for lost is kept while an ack can still name it.
    const auto over = [&](const Sent& s) { return !s.open && (!s.lost || acked_high_ > s.seq + kAckBits || now_ms > s.at_ms + 2000); };
    while (!sent_.empty() && over(sent_.front())) sent_.pop_front();
}

// Cuts, to find out whether that helps.
Pace::Did Pace::Try(u64 now_ms, double sent, double takes, double others, double least) {
    before_ = std::clamp(loss, chance, 0.95);
    const double arrives = sent * (1 - before_), less = std::max(least, std::clamp(takes * 0.9, sent * 0.3, sent * 0.85));
    if (!trial_) { was_ = rate; takes_ = takes; }
    trial_ = less < sent * 0.9;
    found = true;
    if (trial_) {
        rate = less;
        after_ = std::min(before_, std::max(others + 0.01, 1 - arrives / less));
        odds_ = seen_ = lost_ = 0;
        step_ = 0.01;
    } else {   // slower than this nobody sends: it has to be put up with
        chance = std::min(kMost, before_);
        checked_ms_ = now_ms;
        step_ = kBold;
    }
    Restart(now_ms);
    return Did::cut;
}

Pace::Did Pace::Step(u64 now_ms, const Count& c, bool queue, double others, double least, double most) {
    const double dt = static_cast<double>(now_ms - from_ms_) / 1000;
    if (dt < 0.25 || (c.told < 20 && dt < 1)) return Did::waited;
    from_ms_ = now_ms;
    const double sent = c.sent / dt, takes = std::max(took_, c.got / dt);
    took_ = c.got / dt;
    // Smoothed over some sixty packets, however long a slow link takes for them: of a few, one or two lost say nothing about the line.
    if (c.told > 0) loss = std::max(0.0, loss + (c.lost / c.told - loss) * c.told / (c.told + 60));
    if (loss < chance) chance += (loss - chance) * c.told / (c.told + 300);   // the weather got better
    const double base = std::min(0.9, std::max(others, chance));
    if (queue) {
        // Holding that down matters more than speed: poses and shots wait in the same queue. What arrives now is what the line takes. A bit
        // less than that shortens the queue; only if it is still there after a while, less again.
        if (now_ms > queued_ms_ + 1500) {
            rate = std::max(least, std::min(rate, takes / (1 - base) * 0.85));
            step_ = 0.003;
            queued_ms_ = now_ms;
            found = true;
        }
        trial_ = false;
        Restart(now_ms);
        return Did::cut;
    }
    queued_ms_ = 0;
    if (c.got <= 0) return Did::looked;   // the line is dead for a moment, which tells nothing
    if (trial_) {
        seen_ += c.told;
        lost_ += c.lost;
        odds_ += c.lost * std::log(before_ / after_) + (c.told - c.lost) * std::log((1 - before_) / (1 - after_));
        if (seen_ >= 20 && lost_ / seen_ > before_ + 0.1) return Try(now_ms, sent, takes, others, least);   // it takes even less than it seemed
        const bool stays = odds_ > 4;
        if (!stays && odds_ > -4 && seen_ <= 200) return Did::looked;
        trial_ = false;
        checked_ms_ = now_ms;
        if (stays) {
            chance = std::min(kMost, (before_ * 60 + lost_) / (60 + seen_));
            rate = std::max(rate, was_);
            step_ = kBold;
            Restart(now_ms);
        } else if (after_ < base + 0.05) {   // less is sent now than the line takes, so what is still lost is not our doing
            chance = std::clamp((chance * 30 + lost_) / (30 + seen_), 0.0, kMost);   // (lost_ is below 0 when more came late than was lost)
            rate = std::max(rate, std::min(takes_ / (1 - chance), was_) * 0.9);
        }
        return Did::looked;
    }
    const bool busy = sent > rate * 0.7;
    if (loss > base + 0.07 + base * 0.4) return Try(now_ms, sent, takes, base, least);
    if (busy && chance > 0.05 && now_ms > checked_ms_ + 10000) return Try(now_ms, sent, takes, others, least);   // is it still so?
    if (busy) {
        rate = std::min(most, rate * (1 + step_) + 256);
        step_ = std::min(kBold, step_ * 1.3);
    }
    return Did::looked;
}

void Line::Tick(u64 now_ms) {
    if (links_.empty()) return;
    const bool stood = now_ms > tick_ms_ + kStood;
    const double dt = static_cast<double>(std::min(now_ms - tick_ms_, kStood)) / 1000;
    tick_ms_ = now_ms;
    for (Link* l : links_) {
        l->Look(now_ms);
        if (stood) l->pace_.Stood(now_ms);
    }
    if (stood) pace_.Stood(now_ms);

    // When this line is full every link feels it. So it is judged by the third of the players who lose least, and those who lose about as much:
    // who loses far more has a poor way of his own, and that may well be most of them.
    std::vector<const Link*> sorted(links_.begin(), links_.end());
    std::sort(sorted.begin(), sorted.end(), [](const Link* a, const Link* b) { return a->stats_.loss < b->stats_.loss; });
    Count sum;
    std::size_t queues = 0, clear = 0;
    const double bearable = sorted[(sorted.size() - 1) / 3]->stats_.loss * 2 + 0.05;
    for (const Link* l : sorted) {
        sum.sent += l->shared_.sent;
        sum.got += l->shared_.got;
        if (l->stats_.loss <= bearable) { sum.lost += l->shared_.lost; sum.told += l->shared_.told; }
        queues += l->queue_;
        clear += l->clear_;
    }
    if (queues * 2 > links_.size() && clear * 3 < links_.size()) queue_ms_ = now_ms;      // a third with nothing in their way: it is not here
    const LinkConfig& config = links_.front()->config_;
    const double n = static_cast<double>(links_.size());
    const Pace::Did did = pace_.Step(now_ms, sum, queue_ms_ == now_ms, 0, config.rate_min * (n + 1) / 2, config.rate_max * n);
    for (Link* l : links_) {
        if (did != Pace::Did::waited) l->shared_ = {};
        if (did == Pace::Did::cut && !l->pace_.trial()) { l->pace_.Restart(now_ms); l->own_ = {}; }
        l->Adapt(now_ms);
    }

    // One packet each in turn, so a narrow line is shared evenly among all who have something to send. While a save is on its way to somebody,
    // every other packet of the whole line begins with it, of several saves in turn: whoever waits for one cannot play, and one packet in two
    // of his own share alone took minutes with seven others on the line.
    tokens_ = std::min(tokens_ + pace_.rate * dt, std::max(pace_.rate * 0.05, 4.0 * kMaxDatagram));
    const auto bulk = [&] {
        for (std::size_t i = 0; i < links_.size(); ++i) if (Link* l = links_[bulk_turn_++ % links_.size()]; l->queued_bytes(Chan::bulk) && l->SendNext(now_ms, true)) return true;
        return false;
    };
    // Who waits for a save does not play yet: of his own packets as well two in three begin with it, and the others' poses wait a little.
    for (std::size_t idle = 0; tokens_ > 0 && idle < links_.size();) {
        if ((bulk_next_ = !bulk_next_) && bulk()) continue;
        Link* l = tokens_ > 0 ? links_[turn_++ % links_.size()] : nullptr;
        idle = l && l->SendNext(now_ms, l->queued_bytes(Chan::bulk) && ++l->turns_ % 3) ? 0 : idle + 1;
    }
    for (Link* l : links_) l->Answer(now_ms);
}

void Link::Look(u64 now_ms) {
    const double dt = static_cast<double>(std::min(now_ms - last_tick_ms_, kStood)) / 1000;
    last_tick_ms_ = now_ms;
    tokens_ = std::min(tokens_ + pace_.rate * dt, std::max(pace_.rate * 0.05, 4.0 * kMaxDatagram));
    slack_ *= 1 - dt / 60;
    DetectLoss(now_ms);
    // The shortest round trip of the last half minute is the line itself; what comes on top is our own data waiting in some router.
    if (now_ms - base_ms_ > 15000) { base_[1] = base_[0]; base_[0] = 0; base_ms_ = now_ms; }
    if (srtt_ > 0 && (srtt_ < base_[0] || base_[0] == 0)) base_[0] = srtt_;
    const double base = base_[1] > 0 ? std::min(base_[0], base_[1]) : base_[0];
    queue_ = srtt_ > base + std::max(50.0, base * 0.5);
    if (srtt_ > 0 && (srtt_ < shortest_ || shortest_ == 0)) shortest_ = srtt_;
    clear_ = srtt_ < shortest_ + std::max(25.0, shortest_ * 0.25);
    if (!queue_) {
        queue_ms_ = now_ms;
        longest_ = srtt_;
    } else {
        longest_ = std::max(longest_, srtt_);
        if (static_cast<double>(now_ms - queue_ms_) > 1200 + 1.5 * longest_) {   // sending less must have shortened it by now, else the way itself has become longer
            if (srtt_ > longest_ - std::min(100.0, (longest_ - base) * 0.3)) {
                base_[0] = base_[1] = srtt_;
                pace_.Bold();
                line_.pace_.Bold();
            }
            queue_ms_ = now_ms;
            longest_ = srtt_;
        }
    }
    fill_empty_ = false;
}

void Link::Adapt(u64 now_ms) {
    const bool own_queue = queue_ && now_ms > line_.queue_ms_ + 1000;
    if (pace_.Step(now_ms, own_, own_queue, line_.pace_.loss, config_.rate_min, config_.rate_max) != Pace::Did::waited) own_ = {};
    stats_.rate = std::min(pace_.rate, line_.pace_.rate);
}

bool Link::SendNext(u64 now_ms, bool bulk_first) {
    if (failed_ || tokens_ <= 0 || sent_.size() >= kMaxInFlight) return false;
    // Is there anything at all? A packet is only built when a stream has work or the state layer says so.
    if (!WantsToSend()) {
        if (!hooks_.fill || fill_empty_) return false;
        Bytes probe;
        u32 cookie = 0;
        // The state layer writes straight into the packet below; asking with no room only tells whether it has work.
        if (!hooks_.fill(probe, 0, cookie)) return false;
    }
    SendPacket(now_ms, true, bulk_first);
    return true;
}

void Link::Answer(u64 now_ms) {
    if (failed_) return;
    const bool ack_due = ack_owed_ && (ack_owed_ >= 16 || now_ms >= ack_since_ms_ + 10);
    if (ack_due || now_ms >= last_tx_ms_ + config_.keepalive_ms) SendPacket(now_ms, false, false);
}

} // namespace st2
