// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "session.hpp"

#include <timeapi.h>

#include <memory>
#include <thread>

#include "../net/join_code.hpp"
#include "../net/steam_transport.hpp"
#include "../net/udp_transport.hpp"
#include "bind.hpp"
#include "json.hpp"

namespace st2::session {
namespace {

bind::Var<u8> Quitting{"platform", "AppQuitFlag"};   // the game's own way out was taken

std::mutex g_mutex;                         // the objects below; never held while the game runs our code
std::unique_ptr<UdpTransport> g_udp;
std::unique_ptr<SteamTransport> g_steam;
std::unique_ptr<Node> g_node;
std::thread& g_thread = *new std::thread;   // never destroyed: the process may end while it runs
std::atomic<bool> g_run{false};
std::atomic<int> g_state{0};                // 0 off, 1 waiting, 2 joining, 3 up, 4 rejected, 5 failed
std::atomic<int> g_stalls[3]{};             // how often the network's thread stood still for 50, 100, 250 ms or more. The link takes one below 250 for a full line
std::string g_reason, g_invite, g_accepted;
std::atomic<bool> g_wants_in{false};
std::atomic<u32> g_declined{0};
std::map<u8, TypeInfo> g_types;
std::vector<u16> g_host_only;
std::map<u16, std::vector<Handler>> g_handlers;

// The game thread's view, renewed by Pump.
bool g_up = false, g_synced = false;
PlayerId g_self = kNobody;
u32 g_epoch = 0;
u64 g_seen_generation = ~0ull;
std::map<u8, std::vector<Update>> g_updates;

Update Copy(const Object& o) {
    Update u;
    u.key = o.key;
    u.owner = o.owner;
    u.data.reserve(o.fields.size());
    for (const Field& f : o.fields) u.data.push_back(f.data);
    return u;
}

void Fail(const std::string& why) {
    std::lock_guard l(g_mutex);
    g_reason = why;
    g_state = 5;
    LogError("session: %s", why.c_str());
}

// The session's clock. [test] clock=<hours>: the host's PC runs since then, so that a feature that mixes it with its own clock shows on one PC.
u64 Clock() {
    static const u64 more = [] { const auto it = g_set.all.find("test.clock"); return it == g_set.all.end() ? 0 : std::strtoull(it->second.c_str(), nullptr, 10) * 3600000; }();
    return NowMs() + more;
}
// What both players' games must have in common: the version and the moment the exe was built.
std::string GameBuild() {
    if (const auto it = g_set.all.find("test.game"); it != g_set.all.end()) return it->second;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(bind::Base() + reinterpret_cast<const IMAGE_DOS_HEADER*>(bind::Base())->e_lfanew);
    return GameVersion() + Fmt("-%08lx", nt->FileHeader.TimeDateStamp);
}
Addr AddressOf(const JoinCode& c) { return g_steam ? c.steam_id() : c.steam_id() ? 0 : UdpTransport::Parse(c.address); }
// An invitation that was accepted meanwhile. True: `code` leads to a host this game can reach.
bool Asked(JoinCode& code) {
    std::string s = SteamTransport::TakeJoinRequest();
    { std::lock_guard l(g_mutex); if (s.empty()) s.swap(g_accepted); }
    if (s.empty()) return false;
    if (ParseConnectString(s, code) && AddressOf(code)) return true;
    ++g_declined;
    Log("session: an invitation was accepted that this game cannot follow");
    return false;
}
void Follow(NodeConfig& c) {
    JoinCode code;
    if (!Asked(code)) return;
    const Addr to = AddressOf(code);
    if (!c.host && c.secret == code.secret && c.host_addr == to) Log("session: an invitation to the session this game asks for already");
    else if (g_node->Join(code.secret, to)) {
        c.secret = code.secret;
        c.host_addr = to;
        Log("session: an invitation was accepted: another host from now on");
    } else {
        ++g_declined;
        Log("session: an invitation was accepted, but this game is in a session: it has to be quit first");
        return;
    }
    g_wants_in = true;
}

void Loop() {
    SetThreadDescription(GetCurrentThread(), L"st2 net");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    timeBeginPeriod(1);
    const Settings& s = g_set;
    const bool host = HostRole();
    NodeConfig c;
    c.host = host;
    c.secret = s.secret;
    c.build = ST2_VERSION;
    c.game = GameBuild();
    c.name = s.name;
    c.token = s.token;
    c.max_players = static_cast<unsigned>(std::clamp(s.max_players, 2, 250));
    if (host) { c.link.max_receive = 1u << 20; c.link.max_waiting = 16u << 20; }       // only the host sends anything big: his world
    if (!c.token) Random(reinterpret_cast<u8*>(&c.token), 8);
    std::string bad = c.secret.empty() ? "no session secret in st2.ini" : "";

    Transport* t = nullptr;
    if (s.transport == "udp") {
        g_udp = std::make_unique<UdpTransport>(host ? static_cast<u16>(s.port) : u16{0}, s.loopback);
        if (!g_udp->ok()) { Fail(Fmt("UDP port %d is in use", s.port)); return; }
        if (!host && !(c.host_addr = UdpTransport::Parse(s.host)) && bad.empty()) bad = "the host's address is not ip:port";
        t = g_udp.get();
    } else {
        g_state = 1;
        c.host_addr = host ? 0 : std::strtoull(s.host.c_str(), nullptr, 10);
        if (!host && !c.host_addr && bad.empty()) bad = "the host's Steam ID is missing";
        g_steam = std::make_unique<SteamTransport>([host](Addr) { return host; }, [](const std::string& m) { Log("steam: %s", m.c_str()); });
        for (u64 told = 0; g_run && !g_steam->Start(); Sleep(100))
            if (!told++) Log("session: waiting for Steam %s", g_steam->missing());
        if (!g_run) return;
        c.self_addr = c.token = g_steam->self();     // the account says who he is: not a file that can be copied, or be missing after an invitation
        if (c.name.empty()) c.name = g_steam->name();
        t = g_steam.get();
    }
    if (!bad.empty()) {
        Fail(bad);
        if (host) return;
        JoinCode code;                     // an invitation can still help
        while (!Asked(code)) { if (!g_run) return; Sleep(100); }
        c.secret = code.secret;
        c.host_addr = AddressOf(code);
        std::lock_guard l(g_mutex);
        g_reason.clear();
        g_state = 2;
    }
    if (c.name.empty()) c.name = host ? "Host" : "Porter";
    if (host) {
        JoinCode code{s.secret, s.transport == "udp" ? s.host : std::to_string(c.self_addr), ST2_VERSION};
        std::lock_guard l(g_mutex);
        g_invite = FormatCode(code);
        if (g_steam) g_steam->SetInvite(ConnectString(code));
    }
    {
        std::lock_guard l(g_mutex);
        g_node = std::make_unique<Node>(*t, c, [](u8* p, std::size_t n) { Random(p, n); }, [](const std::string& m) { Log("net: %s", m.c_str()); });
        auto k = g_node->lock();
        for (auto& [type, info] : g_types) g_node->replica().Register(type, info);
        for (u16 id : g_host_only) g_node->HostOnly(id);
    }
    bool listens = false;
    u64 listen_ms = 0;
    for (u64 last = NowMs(); g_run && !(Quitting && *Quitting);) {
        const u64 now = NowMs(), gap = now - std::exchange(last, now);
        if (gap >= 50) ++g_stalls[gap >= 250 ? 2 : gap >= 100 ? 1 : 0];
        g_node->Tick(Clock());
        if (!listens && now >= listen_ms) { listens = SteamTransport::Listen(); listen_ms = now + 1000; }     // a session over the local network as well
        Follow(c);
        switch (g_node->state()) {
            case Node::State::up: g_state = 3; break;
            case Node::State::rejected: g_state = 4; break;
            default: g_state = 2;
        }
        Sleep(2);
    }
    g_node->Close(Clock());
    timeEndPeriod(1);
}

Node* Live() { return g_state >= 2 && g_state <= 4 ? g_node.get() : nullptr; }

}  // namespace

bool HostRole() { return g_set.role == "host"; }
bool GuestRole() { return g_set.role == "guest"; }

void Start() {
    if (g_run || (!HostRole() && !GuestRole())) return;
    g_run = true;
    g_state = 2;
    g_thread = std::thread(Loop);
}
void Stop() {
    if (!g_run.exchange(false)) return;
    if (g_thread.joinable()) g_thread.join();
    g_state = 0;
    g_up = false;
}

void Pump() {
    for (auto& [t, v] : g_updates) v.clear();
    Node* n = g_state >= 3 ? Live() : nullptr;
    if (!n) { g_up = false; return; }
    std::vector<Event> events;
    {
        auto l = n->lock();
        g_up = n->state() == Node::State::up;
        g_self = n->self();
        g_synced = g_up && (HostRole() || n->replica().baseline_done());   // with the changes below, which are part of it
        if (g_up && n->generation() != g_seen_generation) { g_seen_generation = n->generation(); ++g_epoch; }
        for (const Change& c : n->replica().TakeChanges()) {
            const Object* o = c.removed ? nullptr : n->replica().Find(c.key);
            Update u;
            if (o) u = Copy(*o);
            u.key = c.key;
            u.fields = c.fields;
            u.added = c.added;
            u.removed = !o;
            u.owner_changed = c.owner;
            g_updates[KeyType(c.key)].push_back(std::move(u));
        }
        events = n->TakeEvents();
    }
    for (Event& e : events) {
        const auto h = g_handlers.find(e.id);
        if (h == g_handlers.end()) { Log("session: event %u has no handler", e.id); continue; }
        for (auto& f : h->second) Guarded("event", [&] { Reader r(e.data); f(e.from, r); });
    }
}

bool Up() { return g_up; }
bool Host() { return g_up && HostRole(); }
bool Guest() { return g_up && GuestRole(); }
PlayerId Self() { return g_up ? g_self : kNobody; }
bool Synced() { return g_up && g_synced; }
u32 Epoch() { return g_epoch; }
std::vector<PlayerId> Players() { Node* n = Live(); if (!n) return {}; auto l = n->lock(); return n->Players(); }
std::string Name(PlayerId id) { Node* n = Live(); if (!n) return {}; auto l = n->lock(); return n->PlayerName(id); }
double Ms() { Node* n = Live(); if (!n) return static_cast<double>(Clock()); auto l = n->lock(); return n->SessionMs(Clock()); }

void Define(u8 type, const char* name, TypeInfo info) {
    // Each of two features with one number would get the other's objects, and one of them would be in nobody's table.
    if (const std::string had = g_types[type].name; !had.empty() && had != name) LogError("session: number %u is taken by both %s and %s", type, had.c_str(), name);
    info.name = name;
    g_types[type] = std::move(info);
}
const std::vector<Update>& Updates(u8 type) { return g_updates[type]; }

bool Create(ObjKey k, PlayerId owner) { Node* n = Live(); if (!n || !g_up) return false; auto l = n->lock(); return n->replica().Create(k, owner) != nullptr; }
bool Set(ObjKey k, unsigned f, const Bytes& b) { return Set(k, f, b.data(), b.size()); }
bool Set(ObjKey k, unsigned f, const void* p, std::size_t s) { Node* n = Live(); if (!n || !g_up) return false; auto l = n->lock(); return n->replica().Set(k, f, p, s); }
bool Remove(ObjKey k) { Node* n = Live(); if (!n || !g_up) return false; auto l = n->lock(); return n->replica().Remove(k); }
bool SetOwner(ObjKey k, PlayerId o) { Node* n = Live(); if (!n || !g_up) return false; auto l = n->lock(); return n->replica().SetOwner(k, o); }
bool Mine(ObjKey k) { Node* n = Live(); if (!n) return false; auto l = n->lock(); return n->replica().Mine(k); }
bool Get(ObjKey k, Update& out) {
    Node* n = Live();
    if (!n) return false;
    auto l = n->lock();
    const Object* o = n->replica().Find(k);
    if (!o) return false;
    out = Copy(*o);
    out.fields = ~0ull;
    return true;
}
std::vector<Update> All(u8 type) {
    std::vector<Update> v;
    Node* n = Live();
    if (!n) return v;
    auto l = n->lock();
    n->replica().ForEach(type, [&](const Object& o) { v.push_back(Copy(o)); v.back().fields = ~0ull; });
    return v;
}
std::size_t Count(u8 type) { Node* n = Live(); if (!n) return 0; auto l = n->lock(); return n->replica().Count(type); }

void OnEvent(u16 id, bool host_only, Handler h) {
    if (host_only) g_host_only.push_back(id);
    g_handlers[id].push_back(std::move(h));
}
bool Send(PlayerId to, u16 id, Bytes data, Chan chan) { Node* n = Live(); if (!n || !g_up) return false; auto l = n->lock(); return n->Send(to, id, std::move(data), chan); }
std::size_t BulkLeft(PlayerId to) { Node* n = Live(); if (!n) return 0; auto l = n->lock(); return n->BulkLeft(to); }
int Arriving() { Node* n = Live(); if (!n) return -1; auto l = n->lock(); return n->BulkArriving(); }
RejectReason Refused() { Node* n = Live(); if (!n) return RejectReason::none; auto l = n->lock(); return n->state() == Node::State::rejected ? n->reject_reason() : RejectReason::none; }
bool HostClosed() { Node* n = Live(); if (!n) return false; auto l = n->lock(); return n->closed(); }
std::string Failure() { std::lock_guard l(g_mutex); return g_state == 5 ? g_reason : ""; }

void Accept(const std::string& connect) { std::lock_guard l(g_mutex); g_accepted = connect; }
void AcceptBySteam(const std::string& connect) { SteamTransport::PlayJoinRequest(connect); }
bool TakeAccepted() { return g_wants_in.exchange(false); }
u32 Declined() { return g_declined; }
const std::string& GameVersion() {
    static const std::string s = [] {
        const HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16) /* RT_VERSION */);
        const HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
        const u8* d = g ? static_cast<const u8*>(LockResource(g)) : nullptr;
        const std::size_t head = 40;       // VS_VERSIONINFO: three numbers and its name, then VS_FIXEDFILEINFO
        if (!d || SizeofResource(nullptr, r) < head + sizeof(VS_FIXEDFILEINFO)) return std::string();
        const auto& f = At<VS_FIXEDFILEINFO>(d, head);
        return f.dwSignature != VS_FFI_SIGNATURE ? std::string() : Fmt("%u.%u.%u.%u", HIWORD(f.dwFileVersionMS), LOWORD(f.dwFileVersionMS), HIWORD(f.dwFileVersionLS), LOWORD(f.dwFileVersionLS));
    }();
    return s;
}

const char* StateName() {
    static const char* const names[] = {"off", "waiting", "joining", "up", "rejected", "failed"};
    return names[g_state.load()];
}
std::string Invite() { std::lock_guard l(g_mutex); return g_invite; }
void OpenInvite() {
    std::lock_guard l(g_mutex);
    JoinCode c;
    if (g_steam && ParseCode(g_invite, c) == CodeStatus::ok) g_steam->OpenInviteDialog(ConnectString(c));
}

std::string StatusJson() {
    Json j;
    std::string reason;
    { std::lock_guard l(g_mutex); reason = g_reason; }
    Node* n = Live();
    std::string host_version, host_game;
    if (n) {
        auto l = n->lock();
        if (n->state() == Node::State::rejected) {
            const RejectReason why = n->reject_reason();
            reason = why == RejectReason::game ? "game_version" : RejectName(why);     // the launcher's words for them
            host_version = n->host_build();
            host_game = n->host_game().substr(0, n->host_game().find('-'));
        }
    }
    j.Str("role", g_set.role).Str("state", StateName()).Str("reason", reason);
    if (!host_version.empty()) j.Str("host_version", host_version);
    if (!host_game.empty()) j.Str("host_game", host_game);
    std::vector<PeerStatus> peers;
    struct Seen { PlayerId id; std::string name; u8 state; PresenceWire at; bool has; };
    std::vector<Seen> seen;
    PlayerId self = kNobody;
    if (n) {
        auto l = n->lock();
        self = n->self();
        peers = n->Status();
        n->replica().ForEach(kTypePlayer, [&](const Object& o) {
            Seen s{static_cast<PlayerId>(KeyId(o.key)), {}, 0, {}, false};
            const Bytes& name = o.at(kPfName);
            s.name.assign(name.begin(), name.end());
            if (!o.at(kPfState).empty()) s.state = o.at(kPfState)[0];
            if (const Object* p = n->replica().Find(MakeKey(kPresence, MadeId(s.id, 0))); p && p->at(0).size() == sizeof(PresenceWire)) {
                std::memcpy(&s.at, p->at(0).data(), sizeof s.at);
                s.has = true;
            }
            seen.push_back(std::move(s));
        });
    }
    std::sort(seen.begin(), seen.end(), [](const Seen& a, const Seen& b) { return a.id < b.id; });
    j.Int("self", self == kNobody ? -1 : self);
    j.Raw("session", Json().Int("players", static_cast<long long>(seen.size())).Int("max", g_set.max_players).Bool("code_ok", HostRole() && !Invite().empty())
        .Raw("stalls", Fmt("[%d,%d,%d]", g_stalls[0].load(), g_stalls[1].load(), g_stalls[2].load())).Object());
    std::vector<const Seen*> others;
    for (const Seen& s : seen) if (s.id != self) others.push_back(&s);
    j.Raw("players", JsonList(others, [&](const Seen* s) {
        static const char* const states[] = {"joining", "here", "away"};
        Json p;
        p.Int("id", s->id).Str("name", s->name).Str("state", states[s->state < 3 ? s->state : 0]);
        if (s->has) {
            p.Str("phase", s->at.phase < static_cast<u8>(Phase::count) ? kPhaseNames[s->at.phase] : "?").Int("area", s->at.area);
            p.Raw("pos", Fmt("[%.1f,%.1f,%.1f]", s->at.pos[0], s->at.pos[1], s->at.pos[2]));
        }
        for (const PeerStatus& q : peers) {
            if (q.id != s->id) continue;
            Transport* t = g_steam ? static_cast<Transport*>(g_steam.get()) : g_udp.get();
            p.Num("ping", q.link.rtt_ms, 0).Num("loss", q.link.loss, 3).Str("path", t ? t->PathOf(q.addr) : "?");
            static std::mutex rm;
            static std::map<PlayerId, std::pair<u64, std::array<u64, 4>>> last;  // bytes per second
            std::lock_guard rl(rm);
            auto& [at, v] = last[q.id];
            const u64 now = NowMs();
            if (now - at >= 1000) {
                const double sec = static_cast<double>(now - at) / 1000;
                const bool again = q.link.tx_bytes < v[0];
                v[2] = again ? 0 : static_cast<u64>(static_cast<double>(q.link.tx_bytes - v[0]) / sec);
                v[3] = again ? 0 : static_cast<u64>(static_cast<double>(q.link.rx_bytes - v[1]) / sec);
                v[0] = q.link.tx_bytes; v[1] = q.link.rx_bytes;
                at = now;
            }
            u32 behind = 0, heals = 0;
            std::string types;
            for (auto& [type, h] : q.health) {
                behind += h.behind;
                heals += h.heals;
                const auto it = g_types.find(type);
                if (!types.empty()) types += ',';
                types += Quote(it == g_types.end() ? type == kTypePlayer ? "players" : std::to_string(type) : it->second.name) + ':' +
                         Json().Int("objects", h.objects).Int("behind", h.behind).Int("behind_ms", static_cast<long long>(h.waiting_ms)).Int("heals", h.heals).Object();
            }
            p.Int("up", static_cast<long long>(v[2])).Int("down", static_cast<long long>(v[3])).Int("queued", static_cast<long long>(q.queued));
            p.Bool("synced", q.synced).Int("behind", behind).Int("heals", heals).Raw("types", '{' + types + '}');
        }
        return p.Object();
    }));
    return j.Fields();
}

} // namespace st2::session
