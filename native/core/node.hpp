// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A player's end of the session: the host with a Link to every guest, or a guest with one Link to the host.
//
// Joining: HELLO (the guest proves it knows the session's secret) -> WELCOME (the host proves it too, gives the player number) ->
// the first data packet under keys made from both sides' nonces. A guest that loses the line keeps asking; the host knows it by
// its token and gives it its old number and everything it owned, once the old line is really gone: two players may bring the same token. A game that is loading never drops out: the node runs on a
// thread of its own, not on the game's.
//
// Tick() is that thread's; everything else may be called from any thread while holding lock().
#include <map>
#include <memory>
#include <mutex>
#include <optional>

#include "link.hpp"
#include "replica.hpp"

namespace st2 {

inline constexpr PlayerId kEverybody = 0xFE;   // every player but the sender
inline constexpr u16 kProtocol = 2;
inline constexpr u8 kTypePlayer = 1;           // the list of players is itself shared state, written by the host
enum PlayerField : unsigned { kPfName = 0, kPfAddr = 1, kPfPing = 2, kPfState = 3, kPfFields = 4 };
enum class PlayerState : u8 { joining = 0, here = 1, away = 2 };  // away: the line is down, the place is kept

enum class RejectReason : u8 { none, bad_code, version, full, banned, closed, game };
const char* RejectName(RejectReason r);

struct NodeConfig {
    bool host = false;
    std::string secret;           // from the join code
    std::string name;
    std::string build;            // both ends must run the same build of the mod
    std::string game;             // and of the game
    Addr host_addr = 0;           // guest
    Addr self_addr = 0;           // for the player list (SteamID)
    u64 token = 0;                // guest: who he is, over restarts of the game: his Steam account, or a random number that is kept
    unsigned max_players = 8;     // the host included; up to 250
    u64 keep_place_ms = 5 * 60000;     // for somebody whose line broke
    u64 give_place_ms = 2 * 60000;     // in a full session it goes to who asks after this time
    LinkConfig link;
};

struct Event {
    u16 id = 0;
    PlayerId from = kHost;
    Bytes data;
};

struct PeerStatus {
    PlayerId id = 0;
    std::string name;
    PlayerState state = PlayerState::joining;
    Addr addr = 0;
    LinkStats link;
    std::size_t queued = 0;
    bool synced = false;
    std::map<u8, TypeHealth> health;
};

class Node {
public:
    enum class State : u8 { off, joining, up, rejected };
    using Random = std::function<void(u8*, std::size_t)>;
    using Log = std::function<void(const std::string&)>;

    Node(Transport& transport, NodeConfig config, Random random, Log log);
    ~Node();

    std::unique_lock<std::recursive_mutex> lock() { return std::unique_lock(mutex_); }
    void Tick(u64 now_ms);
    void Close(u64 now_ms);  // says goodbye
    // Guest, while not in a session: another one from now on. Nothing of the old one counts. False: he is in one.
    bool Join(const std::string& secret, Addr host_addr);

    Replica& replica() { return replica_; }
    State state() const { return state_; }
    RejectReason reject_reason() const { return reject_; }
    const std::string& host_build() const { return host_build_; }   // his version of the mod, when that is why he refuses
    const std::string& host_game() const { return host_game_; }     // the same for the game
    PlayerId self() const { return self_; }
    bool host() const { return config_.host; }
    std::string PlayerName(PlayerId id) const;
    std::vector<PlayerId> Players() const;  // everybody in the session, this game included

    // Reliable, in order per channel. Guests reach each other through the host; `from` is what the host vouches for.
    // Ids below 16 are the node's own. An id only the host may send is dropped when a guest sends it.
    void HostOnly(u16 id) { host_only_[id] = true; }
    bool Send(PlayerId to, u16 id, Bytes data, Chan chan = Chan::events);
    std::vector<Event> TakeEvents();
    // Bytes of bulk data still on the way to a peer (the host's save): for progress and pacing.
    std::size_t BulkLeft(PlayerId to) const;
    int BulkArriving() const;               // guest: percent of the bulk message that is coming in, -1 = none
    bool closed() const { return closed_; } // guest: the host said goodbye, the line did not just break

    // Guest: the host's session clock now, in ms; without a line it runs on as it was last known. Host: its own. Poses and events are
    // stamped with it. Two PCs' own clocks lie hours or days apart.
    double SessionMs(u64 now_ms) const { return static_cast<double>(now_ms) + clock_ms_; }

    // Host.
    bool Kick(PlayerId id, bool ban, u64 now_ms);
    std::vector<PeerStatus> Status() const;
    u64 generation() const { return generation_; }  // one more at every (re)join of this guest

private:
    struct Peer {
        PlayerId id = 0;
        u64 token = 0;
        std::string name;
        Addr addr = 0;
        std::unique_ptr<Link> link;
        u64 lost_ms = 0;
        u64 rival_ms = 0, rival_last_ms = 0;   // somebody else with his token asks: since when, and the last time
        bool synced = false;
        std::size_t waiting = 0;               // host: bytes of his events that the game has not taken yet
        bool flooded = false;                  // and there were too many of them
        u16 ping_told = 0;
        u64 ping_ms = 0;
    };
    struct Pending {
        Addr addr = 0;
        u8 ng[16]{}, nh[16]{};
        LinkKeys keys;
        u64 token = 0, at_ms = 0;
        PlayerId id = 0;
        std::string name;
    };

    void OnDatagram(Addr from, const u8* data, std::size_t size, u64 now_ms);
    void OnHello(Addr from, const u8* data, std::size_t size, u64 now_ms);
    void OnWelcome(Addr from, const u8* data, std::size_t size, u64 now_ms);
    void OnReject(Addr from, const u8* data, std::size_t size, u64 now_ms);
    void SendHello(u64 now_ms);
    void Reject(Addr to, RejectReason why, const u8* ng);
    void SendWelcome(const Pending& p, u64 now_ms);
    void Commit(Pending& p, u64 now_ms);
    bool Gone(const Peer& p, Addr now_at, u64 now_ms) const;
    std::unique_ptr<Link> MakeLink(PlayerId peer, Addr addr, const LinkKeys& keys, u64 now_ms);
    void OnMessage(PlayerId peer, Chan chan, const Bytes& m);
    void Lose(Peer& p, const char* why, u64 now_ms);
    void Leave(PlayerId id, const char* why);
    void PublishPlayer(PlayerId id, const std::string& name, Addr addr, PlayerState state);
    void SetState(PlayerId id, PlayerState state);
    bool Deliver(PlayerId to, u16 id, PlayerId from, PlayerId target, const Bytes& data, Chan chan);
    PlayerId FreeId() const;

    Transport& transport_;
    NodeConfig config_;
    Random random_;
    Log log_;
    mutable std::recursive_mutex mutex_;
    HmacKey psk_{};
    Replica replica_;
    State state_ = State::off;
    RejectReason reject_ = RejectReason::none;
    std::string host_build_, host_game_;
    PlayerId self_ = kNobody;
    Line line_;                   // of all links in peers_, and outlives them
    std::map<PlayerId, Peer> peers_;
    std::vector<Pending> pending_;
    std::vector<u64> banned_;
    std::map<u16, bool> host_only_;
    std::vector<Event> events_;
    u8 ng_[16]{};
    u64 epoch_ = 0;               // host: this session; a guest that sees another one starts afresh
    u64 hello_ms_ = 0, joining_since_ms_ = 0, stale_hint_ms_ = 0, digest_ms_ = 0;
    u64 reject_at_ms_ = 0, reject_window_ms_ = 0;
    unsigned reject_count_ = 0;
    u64 generation_ = 0;
    bool closed_ = false;
    double clock_ms_ = 0;         // guest: the host's clock minus ours
    u64 now_ms_ = 0, stood_ms_ = 0;   // when this game last stood still: what was sent to it meanwhile is not read yet
};

} // namespace st2
