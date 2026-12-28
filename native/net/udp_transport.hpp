// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Datagrams over UDP: LAN play, and the test runs (two games on one PC).
#include "../core/transport.hpp"

namespace st2 {

class UdpTransport : public Transport {
public:
    // port 0: any. loopback: reachable from this PC only (no firewall question, nothing leaves the machine).
    UdpTransport(u16 port, bool loopback);
    ~UdpTransport() override;
    UdpTransport(const UdpTransport&) = delete;
    UdpTransport& operator=(const UdpTransport&) = delete;

    bool ok() const { return ok_; }
    u16 port() const { return port_; }
    static Addr Make(u32 ip_host_order, u16 port) { return static_cast<Addr>(ip_host_order) << 16 | port; }
    static Addr Parse(const std::string& ip_port);  // "192.168.1.5:27020"; 0 = not one

    bool Send(Addr to, const u8* data, std::size_t size) override;
    void Receive(const std::function<void(Addr, const u8*, std::size_t)>& sink) override;
    std::string Describe(Addr a) const override;
    std::string PathOf(Addr) const override { return "udp"; }
    static void Cut(u64 ms);      // for tests: as if the cable were out for so long, for every socket of this process

private:
    std::uintptr_t socket_ = ~static_cast<std::uintptr_t>(0);
    u16 port_ = 0;
    bool ok_ = false;
};

} // namespace st2
