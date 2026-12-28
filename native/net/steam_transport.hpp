// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Datagrams over Steam's relay network: ISteamNetworkingMessages by the C functions of the game's own steam_api64.dll. Steam finds
// the way (direct or relayed), hides addresses, and needs no open port. Any number of peers: Steam's address is the account.
//
// Everything above a datagram is link.hpp's: this only sends, receives and answers session requests.
#include <atomic>
#include <mutex>
#include <set>
#include <unordered_map>

#include "../core/transport.hpp"

namespace st2 {

class SteamTransport : public Transport {
public:
    using Log = std::function<void(const std::string&)>;
    // `wants` says whether a stranger may open a session (host: while open; guest: never, it calls first). Called on any thread.
    SteamTransport(std::function<bool(Addr)> wants, Log log);
    ~SteamTransport() override;

    // Finds the interfaces. False while the game has not started Steam yet: call again later. Safe to repeat.
    bool Start();
    bool ok() const { return ready_; }
    u64 self() const { return self_; }
    std::string name() const;             // the account's display name
    const char* missing() const { return missing_; }  // the function that could not be found, for the log

    bool Send(Addr to, const u8* data, std::size_t size) override;
    void Receive(const std::function<void(Addr, const u8*, std::size_t)>& sink) override;
    void Forget(Addr a) override;
    std::string Describe(Addr a) const override;   // masked: "steam:...1234"
    std::string PathOf(Addr a) const override;     // "relay", "direct", "connecting"

    // The invitation friends see: "Join game" in the friends list and the overlay's invite dialog.
    void SetInvite(const std::string& connect);    // empty: none
    bool OpenInviteDialog(const std::string& connect);
    // A friend's invitation accepted while the game runs: the connect string, once. Steam says so from Listen() on, whatever the session goes
    // over. False: the game has not started Steam yet, call again later. Start() does it too.
    static bool Listen();
    static std::string TakeJoinRequest();
    static void PlayJoinRequest(const std::string& connect);       // for tests: what Steam does then, with a callback made by hand

    void OnSessionRequest(Addr from);     // from the callbacks (any thread)

private:
    struct Api;
    std::function<bool(Addr)> wants_;
    Log log_;
    std::unique_ptr<Api> api_;
    const char* missing_ = "";
    std::atomic<bool> ready_{false};
    u64 self_ = 0;
    std::mutex mutex_;
    std::set<Addr> open_;                 // sessions we have accepted or started
};

} // namespace st2
