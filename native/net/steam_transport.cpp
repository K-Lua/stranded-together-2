// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "steam_transport.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace st2 {
namespace {

// Layouts from Valve's public Steamworks headers; the first mod checked them against the running client.
#pragma pack(push, 1)
struct Identity {
    i32 type = 0, size = 0;
    union { u64 steam; u8 raw[128]; } u{};
};
#pragma pack(pop)
static_assert(sizeof(Identity) == 136);
constexpr i32 kIdentitySteam = 16;
struct Message {
    void* data;
    i32 size;
    u32 conn;
    Identity peer;
    // more follows; released through the API
};
static_assert(offsetof(Message, peer) == 16);
constexpr std::size_t kConnInfoSize = 696, kConnInfoFlags = 440;
constexpr i32 kRelayed = 16, kStateConnected = 3;
constexpr int kChannel = 0x5354;                     // the game itself uses 0
constexpr int kUnreliableNoNagle = 1, kAutoRestart = 32;
constexpr int kCfgSendRateMin = 10, kCfgSendRateMax = 11, kCfgSendBuffer = 9;
constexpr int kCbSessionRequest = 1251, kCbJoinRequested = 337;

Identity Id(Addr a) {
    Identity i;
    i.type = kIdentitySteam;
    i.size = 8;
    i.u.steam = a;
    return i;
}

// Steam's own callback object: same virtual functions in the same order as in steam_api_common.h, so the compiler lays them out alike.
class CallbackBase {
public:
    virtual void Run(void* p) = 0;
    virtual void Run(void* p, bool io_failure, u64 call) = 0;
    virtual int GetCallbackSizeBytes() = 0;
    u8 flags = 0;
    int id = 0;
};
SteamTransport* g_transport = nullptr;
std::string g_join;                                  // the newest invitation that was accepted, until somebody takes it
std::mutex g_transport_mutex;                        // a callback may come while the transport is going away
class SessionRequest final : public CallbackBase {
    void Run(void* p) override {
        const auto* from = static_cast<const Identity*>(p);
        std::lock_guard l(g_transport_mutex);
        if (g_transport && from->type == kIdentitySteam) g_transport->OnSessionRequest(from->u.steam);
    }
    void Run(void* p, bool, u64) override { Run(p); }
    int GetCallbackSizeBytes() override { return sizeof(Identity); }
};
struct JoinRequest { u64 friend_id; char connect[256]; };       // as Steam's client posts it
static_assert(sizeof(JoinRequest) == 264);
class JoinRequested final : public CallbackBase {
    void Run(void* p) override {
        char s[257]{};
        std::memcpy(s, static_cast<const JoinRequest*>(p)->connect, sizeof(JoinRequest::connect));
        std::lock_guard l(g_transport_mutex);
        g_join = s;
    }
    void Run(void* p, bool, u64) override { Run(p); }
    int GetCallbackSizeBytes() override { return sizeof(JoinRequest); }
};
// Never unregistered: Steam keeps the pointers, and the game may shut Steam down after us or before us.
SessionRequest* g_session_request = nullptr;
JoinRequested* g_join_requested = nullptr;

}  // namespace

struct SteamTransport::Api {
    void* (*Messages)() = nullptr;
    void* (*Utils)() = nullptr;
    void* (*User)() = nullptr;
    void* (*Friends)() = nullptr;
    int (*Send)(void*, const Identity&, const void*, u32, int, int) = nullptr;
    int (*Receive)(void*, int, Message**, int) = nullptr;
    bool (*Accept)(void*, const Identity&) = nullptr;
    bool (*CloseSession)(void*, const Identity&) = nullptr;
    int (*Info)(void*, const Identity&, void*, void*) = nullptr;
    void (*Release)(Message*) = nullptr;
    void (*InitRelay)(void*) = nullptr;
    bool (*SetInt)(void*, int, i32) = nullptr;
    u64 (*SteamId)(void*) = nullptr;
    const char* (*PersonaName)(void*) = nullptr;
    bool (*SetPresence)(void*, const char*, const char*) = nullptr;
    void (*InviteDialog)(void*, const char*) = nullptr;
    void (*Register)(CallbackBase*, int) = nullptr;
    void *messages = nullptr, *utils = nullptr, *user = nullptr, *friends = nullptr;
};

SteamTransport::SteamTransport(std::function<bool(Addr)> wants, Log log)
    : wants_(std::move(wants)), log_(std::move(log)), api_(std::make_unique<Api>()) {}

SteamTransport::~SteamTransport() {
    {
        std::lock_guard l(g_transport_mutex);
        if (g_transport == this) g_transport = nullptr;
    }
    if (ready_) {
        SetInvite("");
        for (Addr a : open_) api_->CloseSession(api_->messages, Id(a));
    }
}

bool SteamTransport::Start() {
    if (ready_) return true;
    const HMODULE dll = GetModuleHandleW(L"steam_api64.dll");
    if (!dll) { missing_ = "steam_api64.dll"; return false; }
    Api& a = *api_;
    missing_ = "";
    const auto get = [&](auto& f, const char* name) {
        f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
        if (!f && !*missing_) missing_ = name;
    };
    get(a.Messages, "SteamAPI_SteamNetworkingMessages_SteamAPI_v002");
    get(a.Utils, "SteamAPI_SteamNetworkingUtils_SteamAPI_v004");
    get(a.User, "SteamAPI_SteamUser_v023");
    get(a.Friends, "SteamAPI_SteamFriends_v017");
    get(a.Send, "SteamAPI_ISteamNetworkingMessages_SendMessageToUser");
    get(a.Receive, "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel");
    get(a.Accept, "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser");
    get(a.CloseSession, "SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser");
    get(a.Info, "SteamAPI_ISteamNetworkingMessages_GetSessionConnectionInfo");
    get(a.Release, "SteamAPI_SteamNetworkingMessage_t_Release");
    get(a.InitRelay, "SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess");
    get(a.SetInt, "SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueInt32");
    get(a.SteamId, "SteamAPI_ISteamUser_GetSteamID");
    get(a.PersonaName, "SteamAPI_ISteamFriends_GetPersonaName");
    get(a.SetPresence, "SteamAPI_ISteamFriends_SetRichPresence");
    get(a.InviteDialog, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialogConnectString");
    get(a.Register, "SteamAPI_RegisterCallback");
    if (*missing_) return false;
    // Null until the game has initialised Steam.
    if (!(a.user = a.User()) || !(a.messages = a.Messages()) || !(a.utils = a.Utils()) || !(a.friends = a.Friends())) return false;
    if (!(self_ = a.SteamId(a.user))) return false;
    a.InitRelay(a.utils);
    // Steam's defaults are made for a game's trickle. Pacing is link.hpp's: it measures what each line really carries.
    a.SetInt(a.utils, kCfgSendRateMin, 256 * 1024);
    a.SetInt(a.utils, kCfgSendRateMax, 2048 * 1024);
    a.SetInt(a.utils, kCfgSendBuffer, 2048 * 1024);
    {
        std::lock_guard l(g_transport_mutex);
        g_transport = this;
    }
    if (!g_session_request) {
        g_session_request = new SessionRequest;
        a.Register(g_session_request, kCbSessionRequest);
    }
    Listen();
    ready_ = true;
    log_("steam: ready as " + Describe(self_));
    return true;
}

std::string SteamTransport::name() const {
    const char* n = ready_ ? api_->PersonaName(api_->friends) : nullptr;
    return n ? n : "";
}

bool SteamTransport::Send(Addr to, const u8* data, std::size_t size) {
    if (!ready_ || !to || to == self_) return false;
    const int r = api_->Send(api_->messages, Id(to), data, static_cast<u32>(size), kUnreliableNoNagle | kAutoRestart, kChannel);
    if (r == 1) {
        std::lock_guard l(mutex_);
        open_.insert(to);
    }
    return r == 1;
}

void SteamTransport::Receive(const std::function<void(Addr, const u8*, std::size_t)>& sink) {
    if (!ready_) return;
    Message* m[64];
    for (int round = 0; round < 64; ++round) {
        const int n = api_->Receive(api_->messages, kChannel, m, 64);
        for (int i = 0; i < n; ++i) {
            if (m[i]->peer.type == kIdentitySteam && m[i]->size > 0) sink(m[i]->peer.u.steam, static_cast<const u8*>(m[i]->data), static_cast<std::size_t>(m[i]->size));
            api_->Release(m[i]);
        }
        if (n < 64) return;
    }
}

void SteamTransport::Forget(Addr a) {
    if (!ready_ || !a) return;
    {
        std::lock_guard l(mutex_);
        if (!open_.erase(a)) return;
    }
    api_->CloseSession(api_->messages, Id(a));
}

void SteamTransport::OnSessionRequest(Addr from) {
    if (!ready_ || !from || from == self_) return;
    const bool ok = wants_ && wants_(from);
    log_("steam: " + Describe(from) + (ok ? " asks for a session: accepted" : " asks for a session: refused"));
    if (!ok) return;
    std::lock_guard l(mutex_);
    if (api_->Accept(api_->messages, Id(from))) open_.insert(from);
}

bool SteamTransport::Listen() {
    if (g_join_requested) return true;
    const HMODULE dll = GetModuleHandleW(L"steam_api64.dll");
    const auto user = dll ? reinterpret_cast<void* (*)()>(GetProcAddress(dll, "SteamAPI_SteamUser_v023")) : nullptr;
    const auto add = dll ? reinterpret_cast<void (*)(CallbackBase*, int)>(GetProcAddress(dll, "SteamAPI_RegisterCallback")) : nullptr;
    if (!user || !add || !user()) return false;      // not before the game has initialised Steam
    g_join_requested = new JoinRequested;
    add(g_join_requested, kCbJoinRequested);
    return true;
}
std::string SteamTransport::TakeJoinRequest() {
    std::lock_guard l(g_transport_mutex);
    return std::exchange(g_join, {});
}
void SteamTransport::PlayJoinRequest(const std::string& connect) {
    static JoinRequested s_own;
    JoinRequest r{};
    std::memcpy(r.connect, connect.data(), std::min(connect.size(), sizeof r.connect - 1));
    CallbackBase* to = g_join_requested ? g_join_requested : &s_own;
    (*reinterpret_cast<void (***)(void*, void*)>(to))[1](to, &r);      // the second function, as steam_api64.dll does
}

std::string SteamTransport::Describe(Addr a) const {
    char b[32];
    std::snprintf(b, sizeof b, "steam:...%04u", static_cast<unsigned>(a % 10000));
    return b;
}
std::string SteamTransport::PathOf(Addr a) const {
    if (!ready_) return "off";
    alignas(8) u8 info[kConnInfoSize + 64]{};
    const int state = api_->Info(api_->messages, Id(a), info, nullptr);
    if (state != kStateConnected) return state == 0 ? "none" : "connecting";
    i32 flags = 0;
    std::memcpy(&flags, info + kConnInfoFlags, 4);
    return flags & kRelayed ? "relay" : "direct";
}

void SteamTransport::SetInvite(const std::string& connect) {
    if (ready_) api_->SetPresence(api_->friends, "connect", connect.c_str());
}
bool SteamTransport::OpenInviteDialog(const std::string& connect) {
    if (!ready_) return false;
    api_->InviteDialog(api_->friends, connect.c_str());
    return true;
}

} // namespace st2
