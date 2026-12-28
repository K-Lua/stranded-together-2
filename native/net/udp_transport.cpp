// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "udp_transport.hpp"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>

#include <atomic>
#include <cstdio>

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

namespace st2 {

UdpTransport::UdpTransport(u16 port, bool loopback) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return;
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) { WSACleanup(); return; }
    socket_ = s;
    u_long nonblocking = 1;
    ioctlsocket(s, FIONBIO, &nonblocking);
    // Without this a peer that is gone (ICMP port unreachable) makes the next recvfrom fail for everybody.
    BOOL off = FALSE;
    DWORD n = 0;
    WSAIoctl(s, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &n, nullptr, nullptr);
    int buffer = 4 << 20;  // a save arrives in bursts, and a loading game may keep the thread off the CPU for a while
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&buffer), sizeof buffer);
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&buffer), sizeof buffer);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(loopback ? INADDR_LOOPBACK : INADDR_ANY);
    if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) return;
    int len = sizeof a;
    getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
    port_ = ntohs(a.sin_port);
    ok_ = true;
}

UdpTransport::~UdpTransport() {
    if (socket_ != INVALID_SOCKET) { closesocket(socket_); WSACleanup(); }
}

Addr UdpTransport::Parse(const std::string& s) {
    const std::size_t colon = s.rfind(':');
    if (colon == std::string::npos) return 0;
    in_addr ip{};
    if (inet_pton(AF_INET, s.substr(0, colon).c_str(), &ip) != 1) return 0;
    const int port = std::atoi(s.c_str() + colon + 1);
    if (port <= 0 || port > 65535) return 0;
    return Make(ntohl(ip.s_addr), static_cast<u16>(port));
}

static std::atomic<u64> s_cut_until{0};
static bool IsCut() { return GetTickCount64() < s_cut_until; }
void UdpTransport::Cut(u64 ms) { s_cut_until = GetTickCount64() + ms; }

bool UdpTransport::Send(Addr to, const u8* data, std::size_t size) {
    if (!ok_ || size > kMaxDatagram) return false;
    if (IsCut()) return true;      // sent, and nothing comes back
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<u16>(to));
    a.sin_addr.s_addr = htonl(static_cast<u32>(to >> 16));
    return sendto(socket_, reinterpret_cast<const char*>(data), static_cast<int>(size), 0, reinterpret_cast<sockaddr*>(&a), sizeof a) == static_cast<int>(size);
}

void UdpTransport::Receive(const std::function<void(Addr, const u8*, std::size_t)>& sink) {
    if (!ok_) return;
    u8 buf[2048];
    for (int i = 0; i < 4096; ++i) {
        sockaddr_in a{};
        int len = sizeof a;
        const int n = recvfrom(socket_, reinterpret_cast<char*>(buf), sizeof buf, 0, reinterpret_cast<sockaddr*>(&a), &len);
        if (n < 0) {
            if (WSAGetLastError() == WSAEMSGSIZE) continue;
            return;
        }
        if (IsCut()) continue;
        sink(Make(ntohl(a.sin_addr.s_addr), ntohs(a.sin_port)), buf, static_cast<std::size_t>(n));
    }
}

std::string UdpTransport::Describe(Addr a) const {
    char b[32];
    const u32 ip = static_cast<u32>(a >> 16);
    std::snprintf(b, sizeof b, "%u.%u.%u.%u:%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255, static_cast<unsigned>(a & 0xFFFF));
    return b;
}

} // namespace st2
