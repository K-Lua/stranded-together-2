#pragma once
// Story scenes. A scene that begins for one begins for all who can see it: each game plays it with its own Sam. Nobody waits for a
// player whose game does not have the scene at hand. A skip counts when everybody still watching wants it.
#include <set>

#include "campaign.hpp"
#include "campaign_rules.hpp"
#include "world_rules.hpp"

namespace st2::campaign {

inline bind::Var<u8*> SequenceNetworks{"campaign", "g_SequenceNetworkManager"};
inline bind::Fn<void(u8* instance, void* node)> SceneStart{"campaign", "SeqNetStartInstance"};
inline bind::Fn<u8*(u8* mgr, const Guid* net)> SceneFind{"campaign", "SeqNetFindByGuid"};
inline bind::Fn<u8*(u8* instance)> SceneNode{"campaign", "SeqNetCurrentNode"};                    // the sequence node it stands at
inline bind::Fn<u8*(u8* instance, u8* node)> SceneNodeInstance{"campaign", "SeqNetNodeInstance"};
inline bind::Fn<void(u8* instance, u8* node_instance, u8* visited)> SceneGoto{"campaign", "SeqNetGotoNode"};
inline bind::Fn<bool()> SceneAllowed{"campaign", "CanStartCutscene"};
inline bind::Fn<void(u8* player, const void* transform, int mode, void*, u8)> TeleportSam{"campaign", "PlayerTeleport"};
inline bind::Fn<void(u8* event, float dt)> SkipUpdate{"campaign", "SkipEventUpdate"};
inline bind::Fn<void(u8* event, u8 fade)> SkipExecute{"campaign", "SkipEventExecute"};
inline bind::Fn<bool(u8* event)> SkipAutomatic{"campaign", "SkipEventAutomatic"};
inline bind::Fn<bool(u8* sequence)> SkipReady{"campaign", "SequenceSkipReady"};
inline bind::Var<u8*> SceneUI{"campaign", "g_UIManager"};
inline bind::Fn<void(u8* fader, u32 owner, u8 color, u8 kind, float seconds, u8 drop)> FadeIn{"campaign", "UIFadeIn"};

enum SceneStatus : u8 { kIdle, kWaiting, kWatching, kFinished, kCannot };
inline const char* StatusName(u8 s) { static const char* const n[] = {"idle", "waiting", "watching", "finished", "cannot"}; return s < 5 ? n[s] : "?"; }

#pragma pack(push, 1)
struct Spot { Guid net, node; double pos[3]{}; u16 area = 0; u8 local = 0; };    // local: a small scene, only for who is near where it began
struct SceneWire { u32 serial = 0; Spot at; double ms = 0; PlayerId by = kNobody; u8 on = 0; };                        // object 0, the host's
struct WatchWire { u32 serial = 0; u8 status = kIdle, skip = 0; bool operator==(const WatchWire&) const = default; };  // made(player, 0)
#pragma pack(pop)

namespace sh {
inline std::atomic<bool> shared{false}, agreed{false}, wish{false};
inline std::atomic<u32> held{0};
inline decltype(SkipUpdate)::Ptr o_update;
inline decltype(SkipExecute)::Ptr o_execute;

// The pause menu makes the screen black before it asks for the skip. While the others still watch, this player goes on watching too.
inline void SeeAgain() {
    u8* fader = SceneUI && *SceneUI ? At<u8*>(*SceneUI, 0x90) : nullptr;
    if (fader) FadeIn(fader, 0x4337FAFD, At<u8>(fader, 0x10), 4, 0, 0);
}
inline void OnExecute(u8* event, u8 fade) {
    if (shared && !SkipAutomatic(event)) {    // a skip the scene makes by itself is part of the scene
        wish = true;
        if (!agreed) { ++held; SeeAgain(); return; }
    }
    o_execute(event, fade);
}
inline void OnUpdate(u8* event, float dt) {
    o_update(event, dt);
    if (!shared || !wish || !agreed || At<u8>(event, 0x48)) return;
    u8 *res = At<u8*>(event, 0x38), *seq = At<u8*>(event, 0x40);
    if (res && seq && !At<u8>(seq, 0x338) && At<i32>(seq, 0x34C) < At<i32>(seq, 0x33C) && SkipReady(seq)) o_execute(event, At<u8>(res, 0x40));
}
} // namespace sh

class Scenes {
public:
    bool Setup() {
        return hook::Install(SkipExecute, sh::OnExecute, &sh::o_execute) && hook::Install(SkipUpdate, sh::OnUpdate, &sh::o_update);
    }
    void SessionStart() {
        me_ = {};
        me_key_ = MakeKey(kScene, MadeId(session::Self(), 0));
        session::Create(me_key_);
        session::Put(me_key_, 0, me_);
        if (session::HostRole()) { scene_.on = 0; session::Create(MakeKey(kScene, 0)); session::Put(MakeKey(kScene, 0), 0, scene_); }
        else { scene_ = {}; if (session::Update u; session::Get(MakeKey(kScene, 0), u)) Learn(u); }
    }
    void NewWorld(bool loaded) {
        cut_ = false;
        key_ = looked_ = skip_ = {};
        fetch_at_ = 0;
        if (!loaded) return;
        seen_.clear();
        if (!session::HostRole()) return;
        scene_.on = 0;         // it was one of the world that is gone; here the same scene may come once more
        scene_.at = {};
        session::Put(MakeKey(kScene, 0), 0, scene_);
    }
    void OnAsk(PlayerId from, const Spot& at) { if (session::Host()) Announce(at, from); }

    void Before() {
        for (const auto& u : session::Updates(kScene)) if (!u.id()) Learn(u);
        if (!g_f.acting) { sh::shared = false; sh::wish = false; if (session::Up()) Status(kCannot); return; }
        Join();
    }
    void After(bool dead) {
        waking_.Step(g_f.now, dead, g_world.bit(6) || g_world.bit(20), g_world.phase == Phase::world || g_world.phase == Phase::room);
        if (!g_f.acting) return;
        // PrivateRoom, HeartmanRoom, Onsen, DirectIntoPrivateRoom, StayPrivateRoom, RaceMode, VR and coming back from death: a player's own business
        const bool any = g_world.bit(6);
        own_ = waking_.on && !(any && SharedPlays());
        const bool ours = any && !own_ && !g_world.bit(3) && !g_world.bit(25) && !g_world.bit(27) && !g_world.bit(32) && !g_world.bit(38) && !g_world.bit(54) && !g_world.bit(55) && !g_world.bit(69);
        if (!any) { std::copy_n(g_world.pos, 3, stood_); stood_area_ = g_world.area; }      // the scene may move Sam
        bool small_one = false;
        const Guid k = ours ? Key(small_one) : Guid{};
        const bool cut = static_cast<bool>(k);
        if (k && k != key_) {
            key_ = k;
            bool loading = false;
            Spot at = Playing(k, &loading);
            fetch_at_ = loading ? g_f.now + 2000 : 0;
            std::copy_n(stood_, 3, at.pos);
            at.area = stood_area_;
            at.local = small_one;
            if (!loading) Log("campaign: a story scene: network %s, node %s", Str(at.net).c_str(), Str(at.node).c_str());
            if (loading) {}                      // nobody else needs to see this game load
            else if (!at.net) Count("scenes_unknown")++;
            else {
                seen_.insert(at.node);
                const bool part = here_ == at.net && g_f.now - cut_at_ < 4000;      // a long scene has many parts, with short gaps
                here_ = at.net;
                if (!part && !(scene_.on && scene_.at.net == here_)) {
                    if (g_f.host) Announce(at, g_f.self);
                    else campaign::Tell(kHost, kAskScene, at);
                }
            }
        }
        cut_ = cut;
        if (cut) cut_at_ = g_f.now;
        else key_ = {}, fetch_at_ = 0;
        if (fetch_at_ && g_f.now >= fetch_at_) Fetch();
        const bool mine = scene_.on && here_ == scene_.at.net;
        if (mine && cut) { if (me_.status != kWatching) { Count("scenes_watched")++; Status(kWatching); } }
        else if (me_.status == kWatching && !(mine && g_f.now - cut_at_ < 4000)) Status(kFinished);
        const bool shared = scene_.on && me_.status == kWatching;
        const bool skipping = cut && key_ == skip_;
        if (!shared) sh::wish = skipping;
        sh::agreed = skipping || (shared && Agreed());
        sh::shared = shared || skipping;
        if (shared && sh::wish && !me_.skip) { me_.skip = 1; Tell(); Log("campaign: a wish to skip; %s", sh::agreed ? "everybody agrees" : "others still watch"); }
        Count("skips_held") = sh::held;
        if (g_f.host && scene_.on && g_f.now - since_ > 9000 && g_f.now >= next_end_) {
            next_end_ = g_f.now + 250;
            if (!StillOn()) { scene_.on = 0; session::Put(MakeKey(kScene, 0), 0, scene_); Log("campaign: scene %u is over for everybody", scene_.serial); }
        }
    }
    bool InScene() const { return cut_; }
    std::string State() const {
        std::vector<std::string> v;
        for (const auto& u : session::All(kScene)) if (WatchWire w; u.id() && Unpack(u, 0, w) && w.serial == scene_.serial)
            v.push_back(Json().Int("player", u.owner).Str("status", StatusName(w.status)).Bool("skip", w.skip).Object());
        return Json().Int("serial", scene_.serial).Bool("on", scene_.on).Str("net", Str(scene_.at.net)).Int("by", scene_.by).Bool("cutscene", cut_).Bool("own", own_).Str("me", StatusName(me_.status))
            .Bool("wish", sh::wish).Bool("agreed", sh::agreed).Raw("players", JsonList(v, [](const std::string& s) { return s; })).Object();
    }
    std::string List() const {     // the networks at hand, and the node each stands at
        std::vector<std::string> v;
        EachNet([&](u8* i, const Guid& net) { u8* n = Busy(i) ? SceneNode(i) : nullptr; v.push_back(Json().Str("net", Str(net)).Str("node", n ? Str(At<Guid>(n, 0x10)) : "").Object()); });
        return Json().Raw("scenes", JsonList(v, [](const std::string& s) { return s; })).Int("seen", static_cast<i64>(seen_.size())).Fields();
    }
    std::string PressStart(const std::string& net, const std::string& node) {
        Spot at;
        if (!ParseGuid(net, at.net) || !ParseGuid(node, at.node)) return "a network and a node are 32 hex digits each";
        return Play(at) ? "" : "not at hand here";
    }
    std::string PressSkip() { if (!sh::shared) return "no shared scene is running here"; sh::wish = true; return {}; }

private:
    static u8* Resident(const Guid& g) { u8* m = SequenceNetworks ? *SequenceNetworks : nullptr; return m ? SceneFind(m, &g) : nullptr; }
    static bool Busy(const u8* i) { return At<i32>(i, 0x70) || At<u64>(i, 0x100) || At<u64>(i, 0x108); }
    template <class F> static void EachNet(F f) {
        u8* m = SequenceNetworks ? *SequenceNetworks : nullptr;
        if (!m) return;
        auto* lock = reinterpret_cast<SRWLOCK*>(m + 0xA0);
        AcquireSRWLockShared(lock);
        const i32 n = At<i32>(m, 0);
        u8** v = At<u8**>(m, 8);
        std::vector<u8*> all;
        if (v && n > 0 && n < 10000) all.assign(v, v + n);
        ReleaseSRWLockShared(lock);
        for (u8* i : all) if (u8* res = i ? At<u8*>(i, 0x58) : nullptr) f(i, At<Guid>(res, 0x10));
    }
    // The game's own list of the cutscenes that play, by their sequence: a map in the state object, entries of 0x1C. Kind 1 and 7 are the great
    // scenes of the story. Kind 0 are small ones, and also all that happens at a terminal (delivery, results, gifts): that is the player's own.
    static Guid Key(bool& small_one) {
        const u8* gs = game::GameState ? *game::GameState : nullptr;
        const u8* map = gs ? At<u8*>(gs, 0x188) : nullptr;
        const u8* e = map ? At<u8*>(map, 0) : nullptr;
        const i32 cap = map ? At<i32>(map, 0xC) : 0;
        for (i32 i = 0; e && i < cap && i < 4096; ++i, e += 0x1C) {
            const u8 kind = At<u8>(e, 0x14);
            if (!At<u32>(e, 0x18) || !(kind == 1 || kind == 7 || (kind == 0 && !g_world.bit(0) && !g_world.bit(83)))) continue;
            small_one = kind == 0;
            return At<Guid>(e, 0);
        }
        return {};
    }
    // The network whose present node plays that sequence. loading: the game only shows a black screen until the place of the next scene is there.
    static Spot Playing(const Guid& sequence, bool* loading = nullptr) {
        Spot at;
        EachNet([&](u8* i, const Guid& net) {
            u8* n = !at.net && Busy(i) ? SceneNode(i) : nullptr;
            const u8* s = n ? At<u8*>(n, 0x20) : nullptr;
            if (!s || At<Guid>(s, 0x10) != sequence) return;
            at.net = net, at.node = At<Guid>(n, 0x10);
            if (const char* type = At<const char*>(reinterpret_cast<u8* (*)(u8*)>((*reinterpret_cast<void***>(n))[0])(n), 0x40); type && loading)
                *loading = !std::strcmp(type, "SequenceNetworkWaitLoadingNode");
        });
        return at;
    }
    // The story goes on for all, also for a player far away. His game then waits in the dark for a place that only loads around Sam,
    // and it would wait forever: he is taken to where the others' scene began.
    void Fetch() {
        fetch_at_ = g_f.now + 10000;             // should it not have helped
        if (!scene_.at.net || scene_.by == g_f.self || scene_.at.area != g_world.area || g_f.now - since_ > 300000 || !g_world.player) return;
        if (Apart(g_world.area, g_world.pos, scene_.at.area, scene_.at.pos) < 100) return;
        struct { double pos[3]; float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; u32 pad = 0; } t;
        std::copy_n(scene_.at.pos, 3, t.pos);
        Count("scenes_fetched")++;
        Log("campaign: taken to the scene, which cannot load from here");
        TeleportSam(g_world.player, &t, 2, nullptr, 0);
    }
    // Does the scene of the session play here? It is never the player's own, whenever it begins.
    bool SharedPlays() {
        bool small_one = false;
        const Guid k = scene_.on ? Key(small_one) : Guid{};
        if (!k) return false;
        if (k != looked_) { looked_net_ = Playing(k).net; looked_ = looked_net_ ? k : Guid{}; }
        return looked_net_ == scene_.at.net;
    }
    // Most networks run all the time and wait at some node: the scene is a step to another node, as the network's own conditions make it.
    static bool Play(const Spot& at) {
        u8* i = Resident(at.net);
        const u8* res = i && At<u64>(i, 0xF0) ? At<u8*>(i, 0x58) : nullptr;
        if (!res) return false;
        const i32 n = At<i32>(res, 0x28);
        u8** v = At<u8**>(res, 0x30);
        for (i32 k = 0; v && k < n && k < 10000; ++k) {
            if (!v[k] || At<Guid>(v[k], 0x10) != at.node) continue;
            if (!Busy(i)) SceneStart(i, v[k]);
            else {
                alignas(16) u8 visited[0x210]{};
                SceneGoto(i, SceneNodeInstance(i, v[k]), visited);
            }
            return true;
        }
        return false;
    }
    void Tell() { session::Put(me_key_, 0, me_); }
    void Status(u8 s) {
        if (me_.status == s && me_.serial == scene_.serial) return;
        me_.serial = scene_.serial;
        me_.status = s;
        if (s != kWatching) me_.skip = 0;
        Tell();
    }
    void Learn(const session::Update& u) {
        SceneWire w;
        if (session::HostRole() || !Unpack(u, 0, w)) return;
        const bool fresh = w.on && w.serial != scene_.serial;
        scene_ = w;
        if (fresh) Fresh(session::Ms() - w.ms > 8000);    // a late joiner finds it half over
    }
    void Fresh(bool late) {
        since_ = g_f.now;
        tried_ = false;
        // Whoever is in the next scene already is through with this one: a wish to skip that waited for the others is granted.
        if (sh::wish && cut_ && here_ != scene_.at.net) skip_ = key_;
        sh::wish = false;
        Status(late ? kCannot : kWaiting);
        Log("campaign: scene %u: network %s, begun by player %u%s", scene_.serial, Str(scene_.at.net).c_str(), scene_.by, late ? ", too late for this game" : "");
    }
    void Announce(const Spot& at, PlayerId by) {
        if (!at.net || (scene_.on && scene_.at.net == at.net)) return;                                // begun by another game too
        if (scene_.at.net == at.net && scene_.at.node == at.node && g_f.now - since_ < 120000) return;   // a player who comes to it later sees it alone
        if (scene_.on && StillOn() && !Watched(by)) { Count("scenes_beside")++; return; }          // one at a time: this one stays a player's own
        ++scene_.serial;
        scene_.at = at;
        scene_.ms = session::Ms();
        scene_.by = by;
        scene_.on = 1;
        session::Put(MakeKey(kScene, 0), 0, scene_);
        Count("scenes_announced")++;
        Fresh(false);
    }
    // Every game's own scripts usually start it too: they get a moment; then it is started here, if it can be.
    void Join() {
        if (!scene_.on || me_.serial != scene_.serial || me_.status != kWaiting || cut_) return;
        const u64 t = g_f.now - since_;
        // In the room, dead or loading: it will not be seen here, and nobody has to wait to find out.
        const bool away = t > 1000 && (g_world.phase == Phase::room || g_world.phase == Phase::dead || g_world.phase == Phase::loading);
        if (t > 8000 || away || (!tried_ && Far())) { Count("scenes_missed")++; Log("campaign: scene %u cannot be seen here", scene_.serial); Status(kCannot); return; }
        if (t < 700 || tried_ || g_world.phase != Phase::world || !g_f.quiet || !SceneAllowed()) return;
        tried_ = true;
        if (seen_.contains(scene_.at.node) || !Play(scene_.at)) { Count("scenes_missed")++; Log("campaign: scene %u %s", scene_.serial, seen_.contains(scene_.at.node) ? "was seen here before" : "is not at hand here"); Status(kCannot); return; }
        Count("scenes_joined")++;
    }
    bool Far() const { return scene_.at.local && Apart(stood_area_, stood_, scene_.at.area, scene_.at.pos) > 100; }
    // f(status, skip) of every other player for the present scene; one who has not said anything yet counts as waiting for a while.
    // One whose line is down keeps the place for minutes and its last word with it, one who still joins has seen nothing: they hold nobody up.
    static bool LineUp(PlayerId p) {
        session::Update u;
        return session::Get(MakeKey(kPlayers, p), u) && u.data.size() > kPfState && !u.data[kPfState].empty() && u.data[kPfState][0] == static_cast<u8>(PlayerState::here);
    }
    template <class F> bool Others(F f) const {
        for (const PlayerId p : session::Players()) {
            if (p == g_f.self || !LineUp(p)) continue;
            session::Update u;
            WatchWire w;
            const bool there = session::Get(MakeKey(kScene, MadeId(p, 0)), u) && Unpack(u, 0, w) && w.serial == scene_.serial;
            if (f(there ? w.status : g_f.now - since_ < 3000 ? u8{kWaiting} : u8{kIdle}, there && w.skip)) return true;
        }
        return false;
    }
    // Did this player see the present scene? Then what begins next in his game is how it goes on.
    bool Watched(PlayerId p) const {
        session::Update u;
        WatchWire w = me_;
        if (p != g_f.self && !(session::Get(MakeKey(kScene, MadeId(p, 0)), u) && Unpack(u, 0, w))) return false;
        return w.serial == scene_.serial && (w.status == kWatching || w.status == kFinished);
    }
    bool Agreed() const { return !Others([](u8 s, bool skip) { return s == kWaiting || (s == kWatching && !skip); }); }
    bool StillOn() const { return me_.status == kWaiting || me_.status == kWatching || Others([](u8 s, bool) { return s == kWaiting || s == kWatching; }); }

    SceneWire scene_;
    WatchWire me_;
    ObjKey me_key_ = 0;
    Guid here_, key_;                 // the network of the last scene in this game; the sequence that plays now
    Guid skip_;                       // the sequence that everybody agreed to skip, though the next scene has begun
    std::set<Guid> seen_;             // the nodes played here since the last load
    double stood_[3]{};               // where Sam was before it
    u16 stood_area_ = 0;
    u64 since_ = 0, next_end_ = 0, cut_at_ = 0;
    u64 fetch_at_ = 0;                // when to take Sam to the scene; 0: this game does not wait for its place
    Guid looked_, looked_net_;        // the sequence whose network was looked up last, while he wakes
    Waking waking_;
    bool cut_ = false, tried_ = false;
    bool own_ = false;                // the scenes that play now belong to a death
};

} // namespace st2::campaign
