// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// A datagram transport: unordered, lossy, at most kMaxDatagram bytes. Reliability, order, authentication and sessions live above
// it (link.hpp), so Steam, UDP and the in-memory test network behave the same.
#include <functional>
#include <string>

#include "bytes.hpp"

namespace st2 {

inline constexpr std::size_t kMaxDatagram = 1180;  // below Steam's 1200-byte unreliable MTU and any sane internet path

// Steam: the 64-bit SteamID. UDP: ip << 16 | port. 0 = nobody.
using Addr = u64;

class Transport {
public:
    virtual ~Transport() = default;
    virtual bool Send(Addr to, const u8* data, std::size_t size) = 0;
    // Calls sink for every datagram that has arrived.
    virtual void Receive(const std::function<void(Addr from, const u8* data, std::size_t size)>& sink) = 0;
    // The peer's session is over: free what the transport keeps for it.
    virtual void Forget(Addr) {}
    virtual std::string Describe(Addr a) const { return std::to_string(a); }
    // "relay", "direct", "udp" ... for the status page.
    virtual std::string PathOf(Addr) const { return "?"; }
};

} // namespace st2
