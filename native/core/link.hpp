// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// One authenticated connection to one peer, after the handshake (node.cpp does that). Every peer gets its own Link with its own
// sequence numbers, rate and reliable streams: a slow or lossy player never holds up another one. What all links of a game send
// together goes through one line to the internet: Line finds out what that takes and lets the links send in turn.
//
// What it carries:
//   * reliable ordered messages on a few independent channels (control, events, bulk), cut into fragments and resent one by one;
//   * blocks the caller writes at the moment a packet leaves ("fill"), with a cookie that comes back as delivered or lost. State
//     replication uses these: a lost packet is answered with the newest state, never with the old bytes, so nothing queues up.
#include <array>
#include <bitset>
#include <deque>
#include <functional>
#include <map>

#include "crypto.hpp"
#include "transport.hpp"

namespace st2 {

enum class Chan : u8 { control = 0, events = 1, bulk = 2 };
inline constexpr unsigned kChannels = 3;
inline constexpr std::size_t kTagSize = 12;
inline constexpr std::size_t kFragment = 1000;
// How many packets before the newest one an ack tells about. A packet that comes later than so many others is sent again for nothing.
inline constexpr unsigned kAckBits = 128;
using AckBits = std::bitset<kAckBits>;

struct LinkConfig {
    // The least is that of one player's link; for the line of all it is half of that per player: 0.5 Mbit/s of the host's upload with eight.
    double rate_min = 16 * 1024, rate_start = 128 * 1024, rate_max = 3072 * 1024;  // bytes per second
    u64 keepalive_ms = 200, timeout_ms = 10000;
    std::size_t max_message = 64u << 20;      // one reliable message (a save is a few MB)
    std::size_t max_queued = 128u << 20;      // all reliable bytes waiting: beyond it the link fails instead of eating memory
    std::size_t max_receive = 64u << 20;      // one message from the other side: a longer one is never begun
    std::size_t max_waiting = 128u << 20;     // per channel: bytes from there that wait for a part before them
};

struct LinkStats {
    u64 tx_packets = 0, rx_packets = 0, tx_bytes = 0, rx_bytes = 0, lost = 0, acked = 0, resent = 0, bad_tag = 0, dup = 0;
    double rtt_ms = 0, loss = 0, rate = 0;
};

struct LinkKeys {
    HmacKey tx, rx;
    u32 sid = 0;
};

// What became of the packets of some time: bytes sent and bytes that arrived, packets lost and packets known to be lost or not.
struct Count { double sent = 0, got = 0, lost = 0, told = 0; };

// How much may be sent a second: more and more while it gets through, less when it does not. Lost packets alone do not say that a line is
// full: Wi-Fi loses some however little is sent. So every cut for lost packets is a trial: it is right if hardly anything is lost after it, and
// is taken back if as much is lost as before. It lasts until the packets have settled the question, be they few or many a second.
class Pace {
public:
    explicit Pace(double start) : rate(start) {}
    enum class Did { waited, looked, cut };
    // `others`: the loss that is not this one's doing. `queue`: our own data waits in some router.
    Did Step(u64 now_ms, const Count& c, bool queue, double others, double least, double most);
    void Restart(u64 now_ms) { since = from_ms_ = now_ms; loss = chance; }
    void Stood(u64 now_ms) { if (trial_) rate = std::max(rate, was_); trial_ = false; Restart(now_ms); }   // the game stood still: what was measured says nothing
    void Bold() { step_ = kBold; }   // the last cut was for nothing
    bool trial() const { return trial_; }

    double rate;             // bytes per second
    double loss = 0;         // lately, of the packets sent since the last cut
    double chance = 0;       // the loss there is whatever we send
    bool found = false;      // it was too much once
    u64 since = 0;           // packets sent earlier went at another rate and do not count

private:
    Did Try(u64 now_ms, double sent, double takes, double others, double least);

    u64 from_ms_ = 0;
    double took_ = 0;        // arrived per second, the time before
    double step_ = kBold;    // how much more to try next: small after a cut, then bolder
    u64 queued_ms_ = 0;      // the last cut because of a queue; 0 = there is none
    bool trial_ = false;
    u64 checked_ms_ = 0;     // when the last one ended
    double was_ = 0;         // before the trial: the rate,
    double takes_ = 0;       // what arrived of it
    double before_ = 0;      // and the loss
    double after_ = 0;       // the loss to expect now if the line was full
    double odds_ = 0;        // how much more likely chance is than a full line, as a logarithm
    double seen_ = 0, lost_ = 0;
    static constexpr double kBold = 0.4, kMost = 0.4;
};

// The line to the internet that all links of one game share. What it takes is found out once, for all of them together: links that guess
// alone fill each other's gaps, and some starve. A Link's own Pace only holds back for what is narrow or lossy on that player's side.
class Link;
class Line {
public:
    void Tick(u64 now_ms);   // for all its links

private:
    friend class Link;
    std::vector<Link*> links_;
    std::size_t turn_ = 0, bulk_turn_ = 0;
    bool bulk_next_ = false;
    Pace pace_{0};
    double tokens_ = 0;
    u64 tick_ms_ = 0, queue_ms_ = 0;
};

class Link {
public:
    struct Hooks {
        std::function<void(const u8*, std::size_t)> send;
        std::function<void(Chan, const Bytes&)> message;
        std::function<void(Reader&)> block;
        // Writes at most `room` bytes and a cookie; false = nothing to send now.
        std::function<bool(Bytes& out, std::size_t room, u32& cookie)> fill;
        std::function<void(u32 cookie, bool delivered)> outcome;
    };

    Link(const LinkKeys& keys, const LinkConfig& config, Hooks hooks, u64 now_ms, Line& line);
    ~Link();
    Link(const Link&) = delete;

    bool SendMessage(Chan chan, Bytes message);  // false: too large, or the queue is full (failed() is then true)
    // True when the datagram belonged to this session (authentic); its contents have been delivered through the hooks.
    bool OnDatagram(const u8* data, std::size_t size, u64 now_ms);
    void SendClose(u64 now_ms);

    bool failed() const { return failed_; }
    bool peer_closed() const { return peer_closed_; }
    bool TimedOut(u64 now_ms) const { return now_ms > last_rx_ms_ + config_.timeout_ms; }
    u64 last_rx_ms() const { return last_rx_ms_; }
    std::size_t queued_bytes() const { return queued_; }
    std::size_t queued_bytes(Chan c) const { return out_[static_cast<unsigned>(c)].queued; }
    int arriving(Chan c) const;  // how much of the message that is on its way to us is here, in percent; -1: none is
    // Peer clock minus ours, from the sample with the smallest round trip.
    double clock_offset_ms() const { return clock_offset_; }
    bool has_clock() const { return have_clock_; }
    const LinkStats& stats() const { return stats_; }
    u32 sid() const { return keys_.sid; }

private:
    friend class Line;
    struct OutMessage {
        u32 id = 0;
        Bytes data;
        std::vector<u8> state;  // per fragment: 0 to send, 1 in flight, 2 delivered
        std::size_t open = 0;   // fragments not delivered yet
        std::size_t next = 0;   // every fragment below was handed out at least once or is done
    };
    struct OutChannel {
        std::deque<OutMessage> queue;
        u32 next_id = 0;
        std::size_t queued = 0;
        std::size_t lost = 0;   // fragments to send again
    };
    struct InMessage {
        std::map<u32, Bytes> parts;   // those that are here. Room for all of them is not made because somebody says how many there will be
        std::size_t count = 0;
    };
    struct InChannel {
        std::map<u32, InMessage> open;
        u32 next_id = 0;
        std::size_t bytes = 0;
    };
    struct FragRef { u8 chan; u32 msg; u32 frag; };
    struct Sent {
        u32 seq = 0;
        u64 at_ms = 0;
        u32 bytes = 0;
        bool open = false, lost = false;   // lost: taken for lost, though it may only be late
        std::vector<FragRef> frags;
        std::vector<u32> cookies;
    };

    void SendPacket(u64 now_ms, bool with_data, bool bulk_first);
    bool PutFragments(Chan chan, Bytes& body, Sent& rec);
    void OnAck(u32 ack, const AckBits& bits, u64 now_ms);
    void Settle(Sent& s, bool delivered, u64 now_ms);
    void OnFragment(Reader& r);
    void Look(u64 now_ms);           // the parts of Line::Tick
    void Adapt(u64 now_ms);
    bool SendNext(u64 now_ms, bool bulk_first);
    void Answer(u64 now_ms);
    void DetectLoss(u64 now_ms);
    bool WantsToSend() const;

    LinkKeys keys_;
    LinkConfig config_;
    Hooks hooks_;
    std::array<OutChannel, kChannels> out_;
    std::array<InChannel, kChannels> in_;
    std::deque<Sent> sent_;
    u32 tx_seq_ = 1;
    u32 rx_high_ = 0;
    AckBits rx_bits_;  // bit i: rx_high_ - 1 - i arrived
    unsigned ack_owed_ = 0;
    u64 ack_since_ms_ = 0;
    u32 acked_high_ = 0;
    u64 last_rx_ms_, last_tx_ms_ = 0, last_tick_ms_;
    double tokens_ = 0, srtt_ = 0, rttvar_ = 0;
    double base_[2]{};       // the shortest round trip of this quarter of a minute and of the one before
    double slack_ = 0;       // how much later than usual packets still came: nothing is taken for lost before that
    bool queue_ = false;     // our data waits in some router
    bool clear_ = true;      // surely not: hardly longer than the shortest round trip there ever was
    double shortest_ = 0;
    u64 queue_ms_ = 0;       // since when, or since the last look at whether it gets shorter
    double longest_ = 0;     // the longest round trip since then
    Line& line_;
    Pace pace_;              // of this player's own way, behind the line
    Count own_, shared_;     // what became of our packets, for pace_ and for the line's
    u64 base_ms_ = 0;
    bool fill_empty_ = false;
    unsigned turns_ = 0;     // while a save is on its way to him
    std::size_t queued_ = 0;
    bool failed_ = false, peer_closed_ = false;
    bool have_clock_ = false;
    double clock_offset_ = 0, clock_rtt_ = 0;
    u64 clock_at_ms_ = 0;
    u32 echo_ms_ = 0;       // the peer's send time in the newest packet
    u64 echo_rx_ms_ = 0;
    LinkStats stats_;
};

} // namespace st2
