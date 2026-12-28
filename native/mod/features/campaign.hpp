// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Shared by the parts of the campaign feature (campaign_*.hpp, all compiled as campaign.cpp).
// The host's campaign is everybody's: the host's game decides and publishes, the guests ask and follow the table.
#include <cstring>
#include <deque>
#include <unordered_map>

#include "../hook.hpp"
#include "../json.hpp"
#include "../transfer.hpp"
#include "../world.hpp"
#include "campaign_rules.hpp"

namespace st2::campaign {

// What the parts need to know about this frame.
struct Frame {
    u64 now = 0, world_since = 0, busy_until = 0;
    bool acting = false, host = false, guest = false, others = false;
    bool settled = false;   // the world has stood for a while: what a load still sets up is not taken for news
    bool quiet = false;     // Sam simply stands in the world: no menu, room, scene, result or travel that sets facts for a moment
    bool scene = false;     // a scene of the story plays here, not a terminal's and not one of his own
    bool dying = false;     // dead or fainted now or a moment ago
    PlayerId self = kNobody;
};
extern Frame g_f;

// Parts that no real guest has played yet, and that could change how far the story is: off, unless the settings say so. Then all is as in 0.4.0.
struct Untried {
    bool lost_orders = false;      // campaign.lost_orders: orders for lost cargo are everybody's (campaign_lost.hpp)
    bool offline_orders = false;   // campaign.offline_orders: what a guest ends, gives up or begins while his line is down is told when it is back
    bool fact_sweep = false;       // campaign.fact_sweep: a guest's fact that stays different is set to the host's again, every 10 s
};
inline Untried g_untried;
extern Feature* g_feature;

inline i64& Count(const char* k) { return g_feature->counters[k]; }
inline u64 Mix(u64 h, u64 v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h = (h ^ h >> 30) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ h >> 27) * 0x94D049BB133111EBull;
    return h ^ h >> 31;
}
inline std::string Hex(u64 v) { return Fmt("%016llx", static_cast<unsigned long long>(v)); }
inline bool ParseGuid(const std::string& s, Guid& g) {   // as Str() writes it
    if (s.size() != 32 || s.find_first_not_of("0123456789abcdef") != s.npos) return false;
    u8 b[16];
    for (std::size_t i = 0; i < 16; ++i) b[i] = static_cast<u8>(std::stoul(s.substr(i * 2, 2), nullptr, 16));
    std::memcpy(&g, b, 16);
    return true;
}

// kEvMission carries every question of a guest to the host, and the host's answers. Each names the world it was asked in: a host who loads an
// older save must not carry out what belongs to the world he left.
enum AskKind : u8 { kAskMission, kAnswerMission, kAskFact, kAskQpid, kAskPoints, kAnswerPlace, kAskScene, kRefuseFact, kSceneEnded, kAskCorpus, kAskLost };
#pragma pack(push, 1)
struct Answer { u32 no = 0; u8 ok = 0; };
#pragma pack(pop)
template <class T> bool Tell(PlayerId to, AskKind kind, const T& v) {
    Bytes b;
    Writer w(b);
    w.U8(kind);
    w.U64(transfer::World());
    w.Raw(&v, sizeof v);
    return session::Send(to, kEvMission, std::move(b));
}
template <class T> bool Unpack(const session::Update& u, unsigned field, T& v) {
    if (u.data.size() <= field || u.data[field].size() != sizeof v) return false;
    std::memcpy(&v, u.data[field].data(), sizeof v);
    return true;
}

} // namespace st2::campaign
