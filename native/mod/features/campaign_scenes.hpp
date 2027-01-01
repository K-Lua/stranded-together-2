// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Story scenes. A scene that begins for one begins for all who can see it: each game plays it with its own Sam. Nobody waits for a
// player whose game does not have the scene at hand. A skip counts when everybody still watching wants it. Who is on the other map, dead, in
// his room or in a load misses the scene and goes on playing; his game takes the story up where it stands when the others are through.
// Players who are apart can be in different scenes at the same time: the table holds a few, and each player takes part in one of them.
#include <set>

#include "campaign.hpp"
#include "campaign_rules.hpp"
#include "world_holograms.hpp"
#include "world_rules.hpp"

namespace st2::campaign {

inline bind::Var<void**> MenuRoot{"menus", "g_UIManager"};            // in a group of its own: without it only what Menus is for does not work
inline bind::Fn<void(u8* state, u32 bit)> StateClear{"menus", "GameStateClear"};
inline bind::Var<u8*> SequenceNetworks{"campaign", "g_SequenceNetworkManager"};
inline bind::Fn<void(u8* instance, void* node)> SceneStart{"campaign", "SeqNetStartInstance"};
inline bind::Fn<u8*(u8* mgr, const Guid* net)> SceneFind{"campaign", "SeqNetFindByGuid"};
inline bind::Fn<u8*(u8* instance)> SceneNode{"campaign", "SeqNetCurrentNode"};                    // the sequence node it stands at
inline bind::Fn<u8*(u8* instance, u8* node)> SceneNodeInstance{"campaign", "SeqNetNodeInstance"};
inline bind::Fn<void(u8* instance, u8* node_instance, u8* visited)> SceneGoto{"campaign", "SeqNetGotoNode"};
inline bind::Fn<void(u8* instance, u8 now, u8 how)> SceneStop{"campaign", "SeqNetStopInstance"};
inline bind::Fn<u8*(void*, const Guid* place)> ScenePlace{"campaign", "SceneByGuid"};
inline bind::Fn<bool()> SceneAllowed{"campaign", "CanStartCutscene"};
inline bind::Fn<void(u8* player, const void* transform, int mode, void*, u8)> TeleportSam{"campaign", "PlayerTeleport"};
inline bind::Fn<void(u8* event, float dt)> SkipUpdate{"campaign", "SkipEventUpdate"};
inline bind::Fn<void(u8* event, u8 fade)> SkipExecute{"campaign", "SkipEventExecute"};
inline bind::Fn<bool(u8* event)> SkipAutomatic{"campaign", "SkipEventAutomatic"};
inline bind::Fn<bool(u8* sequence)> SkipReady{"campaign", "SequenceSkipReady"};
inline bind::Var<u8*> SceneUI{"campaign", "g_UIManager"};
inline bind::Fn<void(u8* fader, u32 owner, u8 color, u8 kind, float seconds, u8 drop)> FadeIn{"campaign", "UIFadeIn"};
inline bind::Var<u8*> GroupStreaming{"players", "StreamingManagerPtr"};
inline bind::Var<u8> NoGroupPath{"players", "EmptyPathString"};
inline bind::Fn<void(u8* mgr, void* ref, void* path, const Guid* id)> GroupSubscribe{"players", "StreamingManager_Register"};
inline bind::Fn<void(u8* mgr, void* ref, char priority)> GroupLoad{"players", "StreamingManager_Load"};
inline bind::Fn<bool(u8* sys, const Guid* id)> IsGroup{"players", "StreamingSystem_HasRoot"};
inline bind::Fn<u8*(void* unused, const Guid* id)> LoadedObject{"players", "FindObjectByUUID"};
inline bind::Fn<u8*(u64 size)> ActorMemory{"players", "EngineAlloc"};
inline bind::Fn<u8*(u8* mem, const void* transform, u8* resource, const Guid* id)> ActorInfo{"players", "EntitySpawnInfoCtor"};
inline bind::Fn<void(u8* info, void* source)> ActorSpawn{"players", "EntitySpawnStart"};

enum SceneStatus : u8 { kIdle, kWaiting, kWatching, kFinished, kCannot };
inline const char* StatusName(u8 s) { static const char* const n[] = {"idle", "waiting", "watching", "finished", "cannot"}; return s < 5 ? n[s] : "?"; }

#pragma pack(push, 1)
struct Spot { Guid net, node; double pos[3]{}; u16 area = 0; u8 local = 0; };    // local: a small scene, only for who is near where it began
struct SceneWire { u32 serial = 0; Spot at; double ms = 0; PlayerId by = kNobody; u8 on = 0; };                        // objects 0 to 3, the host's
struct EndWire { Guid net, node; u32 serial = 0; };                                                                     // named by its network, the host's: where the story stands after it
struct WatchWire { u32 serial = 0; u8 status = kIdle, skip = 0, beat = 0; bool operator==(const WatchWire&) const = default; };  // made(player, 0)
#pragma pack(pop)

namespace sh {
inline std::atomic<bool> shared{false}, agreed{false}, wish{false};
inline std::atomic<const u8*> playing{nullptr};      // the sequence they are about: the next scene can begin before the feature's own step has seen it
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
    if (res && seq && seq == playing && !At<u8>(seq, 0x338) && At<i32>(seq, 0x34C) < At<i32>(seq, 0x33C) && SkipReady(seq)) o_execute(event, At<u8>(res, 0x40));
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
        if (session::HostRole()) {
            for (u32 k = 0; k < kSlots; ++k) session::Create(MakeKey(kScene, k)), Off(k);
            for (const auto& [net, w] : std::map(ends_)) TellEnd(w);
        } else {
            scene_ = {};
            slots_ = {};
            for (u32 k = 0; k < kSlots; ++k) if (session::Update u; session::Get(MakeKey(kScene, k), u)) Learn(u);
        }
    }
    void NewWorld(bool loaded) {
        cut_ = false;
        key_ = looked_ = skip_ = {};
        if (loaded || g_world.area != spot_area_) fetched_at_ = landed_at_ = 0;      // the ground that loads around him is no new world
        dark_.clear();
        next_look_ = 0;
        if (!loaded) return;
        seen_.clear();
        stands_.clear();
        joined_ = {};
        parked_.clear();
        missed_.clear();
        late_.clear();
        told_.clear();
        begun_.clear();
        ends_.clear();
        if (!session::HostRole()) return;
        for (const auto& u : session::All(kScene)) if (u.id() >= kSlots && !IsMade(u.key)) session::Remove(u.key);
        for (u32 k = 0; k < kSlots; ++k) slots_[k].w.at = {}, Off(k);         // they were those of the world that is gone; here the same scene may come once more
    }
    void OnAsk(PlayerId from, const Spot& at) { if (session::Host() && SanePlace(at.pos)) Announce(at, from); }
    // The first who is through with it says where its network stands then.
    void OnEnded(const EndWire& w) {
        const auto b = begun_.find(w.net);
        if (!session::Host() || b == begun_.end() || b->second != w.serial || !w.node || ends_.contains(w.net)) return;
        TellEnd(w);
    }

    void Stopped() {      // he skips as in his own game, and nobody waits for him
        sh::shared = sh::agreed = sh::wish = false;
        sh::playing = nullptr;
        if (session::Up()) Status(kCannot);
    }

    void Before() {
        for (const auto& u : session::Updates(kScene)) if (u.id() < kSlots) Learn(u);
        Pick();
        Beat();
        if (!g_f.acting) {
            sh::shared = false;
            const bool in_it = me_.serial == scene_.serial && (me_.status == kWaiting || me_.status == kWatching) && g_world.phase == Phase::loading;
            if (session::Up() && DarkForAMoment(in_it, g_world.area == scene_.at.area, g_f.now - cut_at_)) { dark_until_ = g_f.now; return; }
            sh::wish = false;
            if (session::Up()) Status(kCannot);
            return;
        }
        Join();
    }
    void After(bool dead) {
        waking_.Step(g_f.now, dead, g_world.bit(6) || g_world.bit(20), g_world.phase == Phase::world || g_world.phase == Phase::room);
        if (!g_f.acting) return;
        Lighten();
        Land();
        // PrivateRoom, HeartmanRoom, Onsen, DirectIntoPrivateRoom, StayPrivateRoom, RaceMode, VR, a rest and coming back from death: a player's own business
        const bool any = g_world.bit(6);
        own_ = waking_.on && !(any && SharedPlays());
        const bool ours = any && !own_ && !g_world.bit(3) && !g_world.bit(25) && !g_world.bit(27) && !g_world.bit(32) && !g_world.bit(38) && !g_world.bit(54) && !g_world.bit(55) && !g_world.bit(69) && !Resting();
        if (!any) { std::copy_n(g_world.pos, 3, stood_); stood_area_ = g_world.area; }      // the scene may move Sam
        bool small_one = false;
        const Guid k = ours ? Key(small_one) : Guid{};
        const bool cut = static_cast<bool>(k);
        if (k && k != key_) {
            key_ = k;
            bool loading = false;
            Spot at = Playing(k, &loading);
            std::copy_n(stood_area_ == g_world.area ? stood_ : g_world.pos, 3, at.pos);
            at.area = g_world.area;
            at.local = small_one;
            if (!loading) Log("campaign: a story scene: network %s, node %s", Str(at.net).c_str(), Str(at.node).c_str());
            if (loading) {}                      // nobody else needs to see this game load
            else if (!at.net) Count("scenes_unknown")++;
            else {
                seen_.insert(at.node);
                const bool part = here_ == at.net && g_f.now - LastPicture() < 4000;      // a long scene has many parts, with short gaps
                if (here_ != at.net) Through(), here_serial_ = 0;
                if (joined_ != at.net) joined_ = {};
                here_ = at.net;
                missed_.erase(here_);
                late_.erase(here_);
                if (const int s = SlotOf(here_); s >= 0) { if (s != slot_) Enter(s, false); }      // others are in it already
                else if (!part) {
                    if (g_f.host) Announce(at, g_f.self);
                    else campaign::Tell(kHost, kAskScene, at);
                }
            }
        }
        cut_ = cut;
        if (cut) cut_at_ = g_f.now;
        else key_ = {};
        if (here_ && !cut && g_f.now - LastPicture() > 4000) { if (joined_ == here_) joined_ = {}; Through(); }
        Unstick();
        FreeMenus();
        const bool mine = scene_.on && here_ == scene_.at.net;
        if (mine && cut) { here_serial_ = scene_.serial; if (me_.status != kWatching) { Count("scenes_watched")++; Status(kWatching); } }
        else if (me_.status == kWatching && !(mine && g_f.now - LastPicture() < 4000)) Status(kFinished);
        // It leaves everybody at one spot. When no next one has followed for 4 s and he stands in the world, the guests go a step aside (players.cpp).
        if (me_.status == kWatching) together_ = true;
        if (together_ && me_.status != kWatching && !cut && g_f.quiet && g_world.phase == Phase::world) { together_ = false; g_scene_over = g_f.now; }
        const bool shared = scene_.on && me_.status == kWatching;
        const bool skipping = cut && key_ == skip_;
        if (!shared || (skip_ && !skipping)) sh::wish = skipping;      // the wish was about the scene that is over now
        if (!skipping) skip_ = {};
        sh::agreed = skipping || (shared && Agreed());
        sh::shared = shared || skipping;
        const u8* i = cut && here_ ? Resident(here_) : nullptr;
        const u8* p = i ? At<u8*>(i, 0x128) : nullptr;
        sh::playing = p ? p - 0x20 : nullptr;
        if (shared && sh::wish && !me_.skip) { me_.skip = 1; Tell(); Log("campaign: a wish to skip; %s", sh::agreed ? "everybody agrees" : "others still watch"); }
        Count("skips_held") = sh::held;
        if (g_f.host && g_f.now >= next_end_) {
            next_end_ = g_f.now + 250;
            for (u32 n = 0; n < kSlots; ++n) if (slots_[n].w.on && g_f.now - slots_[n].since > 9000 && !StillOn(slots_[n])) { Off(n); Log("campaign: scene %u is over for everybody", slots_[n].w.serial); }
        }
    }
    bool InScene() const { return cut_; }
    std::string State() const {
        std::vector<std::string> v;
        for (const auto& u : session::All(kScene)) if (WatchWire w; IsMade(u.key) && Unpack(u, 0, w) && w.serial == scene_.serial)
            v.push_back(Json().Int("player", u.owner).Str("status", StatusName(w.status)).Bool("skip", w.skip).Object());
        std::vector<const Slot*> on;
        for (const Slot& s : slots_) if (s.w.on) on.push_back(&s);
        return Json().Raw("all", JsonList(on, [](const Slot* s) { return Json().Int("serial", s->w.serial).Str("net", Str(s->w.at.net)).Int("by", s->w.by).Object(); })).Int("serial", scene_.serial).Bool("on", scene_.on).Str("net", Str(scene_.at.net)).Int("by", scene_.by).Bool("cutscene", cut_).Bool("own", own_).Str("me", StatusName(me_.status))
            .Bool("wish", sh::wish).Bool("agreed", sh::agreed)
            .Int("dark", static_cast<i64>(dark_.size())).Int("parked", static_cast<i64>(parked_.size())).Int("missed", static_cast<i64>(missed_.size())).Raw("players", JsonList(v, [](const std::string& s) { return s; })).Object();
    }
    std::string List() const {     // the networks at hand, and the node each stands at
        std::vector<std::string> v;
        EachNet([&](u8* i, const Guid& net) { u8* n = Busy(i) ? SceneNode(i) : nullptr; v.push_back(Json().Str("net", Str(net)).Str("node", n ? Str(At<Guid>(n, 0x10)) : "").Object()); });
        return Json().Raw("scenes", JsonList(v, [](const std::string& s) { return s; })).Int("seen", static_cast<i64>(seen_.size())).Fields();
    }
    std::string PressStart(const std::string& net, const std::string& node) {
        Spot at;
        if (!ParseGuid(net, at.net) || !ParseGuid(node, at.node)) return "a network and a node are 32 hex digits each";
        u8* i = Resident(at.net);      // as the game would step it, even into the dark
        return i && Goto(i, at.node) ? "" : "not at hand here";
    }
    // A scene's data mostly comes with its order. For a test: brings the group of the game's data that has it, and keeps it. A network is there once the
    // actor that carries it stands in the world: that one is made when it is asked for again, with the actor's name.
    std::string PressBring(const std::string& root, const std::string& actor) {
        static void* ref = nullptr;    // the engine keeps its address: one for a run
        Guid id;
        if (!actor.empty()) {
            if (!ParseGuid(actor, id)) return "an actor is 32 hex digits";
            u8* what = ref && LoadedObject && ActorMemory && ActorInfo && ActorSpawn ? LoadedObject(nullptr, &id) : nullptr;
            u8* mem = what ? ActorMemory(0x200) : nullptr;
            if (!mem) return "it is not loaded";
            struct { double pos[3]; float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}, pad = 0; } here;      // the scene leaves Sam where its actor stands
            std::copy_n(g_world.pos, 3, here.pos);
            id.b ^= NowMs();           // the engine wants a name that is free
            u8* info = ActorInfo(mem, &here, what, &id);
            At<u8>(info, 0x99) = 0;    // not onto the ground
            InterlockedIncrement(reinterpret_cast<long*>(info + 8));
            ActorSpawn(info, nullptr);
            return {};
        }
        if (!ParseGuid(root, id)) return "a group is 32 hex digits";
        u8* mgr = GroupStreaming ? *GroupStreaming : nullptr;
        u8* sys = mgr ? At<u8*>(mgr, 0x578) : nullptr;
        if (!sys || !NoGroupPath || !GroupSubscribe || !GroupLoad || !IsGroup || !IsGroup(sys, &id)) return "this game has no such group";
        if (ref) return "one was brought already";
        GroupSubscribe(mgr, &ref, NoGroupPath.at, &id);
        GroupLoad(mgr, &ref, 7);
        return {};
    }
    std::string PressSkip() { if (!sh::shared) return "no shared scene is running here"; sh::wish = true; return {}; }

private:
    static u8* Resident(const Guid& g) { u8* m = SequenceNetworks ? *SequenceNetworks : nullptr; return m ? SceneFind(m, &g) : nullptr; }
    static bool Busy(const u8* i) { return At<i32>(i, 0x70) || At<u64>(i, 0x100) || At<u64>(i, 0x108); }
    template <class F> static void EachNet(F f) {
        u8* m = SequenceNetworks ? *SequenceNetworks : nullptr;
        if (!m) return;
        std::vector<u8*> all;
        {
            const HoldSrw hold(m + 0xA0, HoldSrw::shared);
            const i32 n = At<i32>(m, 0);
            u8** v = At<u8**>(m, 8);
            if (v && n > 0 && n < 10000) all.assign(v, v + n);
        }
        for (u8* i : all) if (u8* res = i ? At<u8*>(i, 0x58) : nullptr) f(i, At<Guid>(res, 0x10));
    }
    // Rest in Shelter, from the terminal of a facility: one network leads through it and stands at its first node when nobody rests.
    static bool Resting() {
        static const auto guid = [](const char* s) { Guid g; ParseGuid(s, g); return g; };
        static const Guid net = guid("45325cd83be24a6ea5dc2b65a833f066"), first = guid("3ba9bdc8c46b4b1ca864b508c10fe10c");
        u8* i = Resident(net);
        const u8* n = i && Busy(i) ? SceneNode(i) : nullptr;
        return n && At<Guid>(n, 0x10) != first;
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
            if (loading) *loading = Waits(n);
        });
        return at;
    }
    static bool Waits(const u8* node) { return Is(node, "SequenceNetworkWaitLoadingNode"); }
    static bool Is(const u8* node, const char* name) {
        const char* type = At<const char*>(reinterpret_cast<u8* (*)(const u8*)>((*reinterpret_cast<void** const*>(node))[0])(node), 0x40);
        return type && !std::strcmp(type, name);
    }
    // Are the places it waits for on this map? They need not be loaded.
    static bool OnThisMap(const u8* node) {
        const i32 n = At<i32>(node, 0xA8);
        const Guid* v = At<const Guid*>(node, 0xB0);
        for (i32 i = 0; v && i < n && i < 64; ++i) if (!ScenePlace(nullptr, v + i)) return false;
        return true;
    }
    // A small scene of a building: somebody uses its terminal, or speaks to who appears there. It takes the camera and waits for what only he does, so
    // nobody else is put into it. The others see the hologram itself (world_holograms.cpp).
    static bool OfBuilding(const u8* instance) {
        const u8* res = instance ? At<u8*>(instance, 0x58) : nullptr;
        const i32 n = res ? At<i32>(res, 0x28) : 0;
        u8** v = n > 0 ? At<u8**>(res, 0x30) : nullptr;
        bool linked = false;
        for (i32 k = 0; v && k < n && k < 1000; ++k) {
            const u8* s = v[k] && Is(v[k], "SequenceNetworkSequenceNode") ? At<u8*>(v[k], 0x20) : nullptr;
            const i32 cast = s ? At<i32>(s, 0x1D0) : 0;
            u8** who = s ? At<u8**>(s, 0x1D8) : nullptr;
            for (i32 i = 0; who && i < cast && i < 200; ++i) {
                if (!who[i]) continue;
                if (Is(who[i], "DSConstructionSequenceEntityVariable")) return true;
                linked |= Is(who[i], "DSLinkedSequenceEntityVariable");
            }
        }
        // Most talks name only who speaks, and he is there already: the hologram of this place.
        const u8* carrier = linked ? At<const u8*>(instance, 0xF0) : nullptr;
        return carrier && holograms::PlaceOf(&At<double>(carrier, 0xE8));
    }
    static u8* NodeOf(const u8* instance, const Guid& node) {
        const u8* res = At<u8*>(instance, 0x58);
        const i32 n = res ? At<i32>(res, 0x28) : 0;
        u8** v = n > 0 ? At<u8**>(res, 0x30) : nullptr;
        for (i32 k = 0; v && k < n && k < 10000; ++k) if (v[k] && At<Guid>(v[k], 0x10) == node) return v[k];
        return nullptr;
    }
    static ObjKey EndKey(const Guid& net) { const u64 id = Mix(net.a, net.b) & (kMadeBit - 1); return MakeKey(kScene, id < kSlots ? id + kSlots : id); }
    // Where the story stands after a scene of this network that was not seen here.
    bool Ended(const Guid& net, Guid& node) const {
        const auto m = missed_.find(net);
        session::Update u;
        EndWire w;
        if (m == missed_.end() || !session::Get(EndKey(net), u) || !Unpack(u, 0, w) || w.net != net || w.serial < m->second) return false;
        node = w.node;
        return true;
    }
    bool Free() const { return !waking_.on && !g_world.bit(3) && !g_world.bit(10) && !g_world.bit(14) && !g_world.bit(15) && !g_world.bit(41) && !g_world.bit(42) && g_world.player; }
    // No player stays in the dark of a scene that he cannot see (struct Dark says why it would never end).
    void Lighten() {
        if (g_f.now < next_look_) return;
        next_look_ = g_f.now + 250;
        if (g_world.bit(24) || g_world.bit(31)) { for (auto& [net, d] : dark_) d.Over(); next_look_ = 0; return; }      // a load or a journey is under way: that is what it waits for
        const bool scene = g_world.bit(6);
        std::vector<std::pair<u8*, Guid>> waiting;
        EachNet([&](u8* i, const Guid& net) {
            u8* n = Busy(i) ? SceneNode(i) : nullptr;
            if (n && Waits(n)) waiting.push_back({i, net});
            else if (n && !scene) {
                stands_[net] = At<Guid>(n, 0x10);
                // It may go on by itself after the scene: who missed it follows to where it stands now.
                if (const auto e = ends_.find(net); e != ends_.end() && e->second.node != stands_[net] && !missed_.contains(net) && !parked_.contains(net))
                    TellEnd({net, stands_[net], e->second.serial});
                if (Guid end; Ended(net, end) && end == stands_[net]) missed_.erase(net);      // caught up: the next dark is that of the next scene
            }
        });
        std::erase_if(dark_, [&](auto& d) {
            if (std::any_of(waiting.begin(), waiting.end(), [&](const auto& w) { return w.second == d.first; })) return false;
            d.second.Over();
            return g_f.now - d.second.left() > 60000;
        });
        for (const auto& [i, net] : waiting) {
            Dark& d = dark_[net];
            const Guid at = At<Guid>(SceneNode(i), 0x10);
            const auto before = stands_.find(net);
            Guid after;
            Dark::Sight s;
            s.place = OnThisMap(SceneNode(i));
            s.free = Free();
            const u64 since = d.since() ? d.since() : g_f.now;
            const auto late = late_.find(net);
            const Slot& o = slots_[SlotOf(net) >= 0 ? SlotOf(net) : slot_];
            const Spot* there = late != late_.end() ? &late->second : o.w.on && o.w.by != g_f.self && SameEvent(net == o.w.at.net, o.since, since) ? &o.w.at : nullptr;
            s.others = there && there->area == g_world.area && Apart(g_world.area, g_world.pos, there->area, there->pos) >= 100;
            s.ended = Ended(net, after);
            s.known = before != stands_.end() && before->second != at && NodeOf(i, before->second);
            const Dark::Act act = d.Step(g_f.now, s);
            if (act == Dark::wait) continue;
            if (act == Dark::fetch) { Fetch(*there); continue; }
            Count("scenes_left")++;
            missed_.try_emplace(net, SerialOf(net));
            Log("campaign: network %s waits for a place%s: after %llu ms %s", Str(net).c_str(), s.place ? "" : " of the other map", static_cast<unsigned long long>(g_f.now - since),
                act == Dark::jump ? "on to where it stands for the others" : act == Dark::back ? "back to where it stood" : "stopped for now");
            if (act == Dark::jump) { missed_.erase(net); if (Goto(i, after)) continue; }
            if (act == Dark::back && Goto(i, before->second)) continue;
            SceneStop(i, 1, 3);
            Parked& p = parked_[net];
            p.at = at;
            if (s.known) p.before = before->second;
            p.again = g_f.now + (p.tries++ ? p.tries == 2 ? 60000 : 300000 : 10000);
        }
        for (auto k = parked_.begin(); k != parked_.end();) {
            u8* i = Resident(k->first);
            Guid after;
            if (!i || (Busy(i) && !scene && g_f.now > k->second.again + 60000)) { k = parked_.erase(k); continue; }     // gone with its map, or it goes on
            if (Busy(i)) { ++k; continue; }
            if (Ended(k->first, after)) { missed_.erase(k->first); Goto(i, after); k = parked_.erase(k); continue; }
            const u8* n = NodeOf(i, k->second.at);
            if (g_f.quiet && Free() && !AnyOn() && g_f.now >= k->second.again && n && (k->second.tries < 2 || OnThisMap(n))) Goto(i, k->second.before ? k->second.before : k->second.at);
            ++k;
        }
    }
    // A scene that the mod started here, not the game's own scripts, does not hold him for good (HeldScene). The others may be in the next one long since.
    void Unstick() {
        u8* i = joined_ && cut_ && here_ == joined_ ? Resident(here_) : nullptr;
        if (!i) { held_.Begin(g_f.now); return; }
        const u8* playing = At<u8*>(i, 0x128);
        const i32 frame = playing ? At<i32>(playing, 0x34C - 0x20) : -1;
        const u8* n = Busy(i) ? SceneNode(i) : nullptr;
        const bool others = Others(joined_serial_, 0, [](u8 s, bool) { return s == kWaiting || s == kWatching; });
        const Guid at = n ? At<Guid>(n, 0x10) : Guid{};
        const Menus m = MenusNow();
        const bool held = held_.Step(g_f.now, at.a ^ at.b, frame, g_world.bit(2) || g_world.bit(30) || m.OnScreen(), others, n && !Is(n, "SequenceNetworkSequenceNode"));
        if (!leave_.Step(g_f.now, held, m)) return;
        joined_ = {};
        missed_[here_] = joined_serial_;
        Count("scenes_stuck")++;
        Log("campaign: scene %u holds this player and nobody else: left (menus %s)", joined_serial_, Show(m).c_str());
        const auto before = stands_.find(here_);
        if (before == stands_.end() || !Goto(i, before->second)) SceneStop(i, 1, 3);
        left_.Left();
    }
    static u8* MenuPages() { return MenuRoot && *MenuRoot && **MenuRoot ? At<u8*>(**MenuRoot, 0x19B8) : nullptr; }
    static Menus MenusNow() {
        const u8* p = MenuPages();
        return p ? Menus{At<u16>(p, 0x64), At<i32>(p, 0x50), At<u8>(p, 0x124), At<u8>(p, 0x13A)} : Menus{};
    }
    static std::string Show(const Menus& m) { return Fmt("%x/%d/%u/%u", m.flags, m.pages, m.step, m.after); }
    // Without the two flags the game ends by itself what it had begun (0x1414a6074, 0x1414a633a).
    void FreeMenus() {
        const auto bit = [](unsigned n) { return g_world.bit(n); };
        const bool free = g_f.acting && g_world.phase == Phase::world && !cut_ && !bit(0) && !bit(1) && !bit(6) && !bit(9) && !bit(12) && !bit(19) && !bit(20) && !bit(83);
        if (left_.Step(g_f.now, bit(LeftLocked::kAfterBoss), free) && StateClear && game::GameState && *game::GameState) {
            StateClear(*game::GameState, LeftLocked::kAfterBoss);
            Count("states_freed")++;
            Log("campaign: the scene that was left still held this player: freed");
        }
        const Menus m = MenusNow();
        if (!locked_.Step(g_f.now, m, free)) return;
        At<u16>(MenuPages(), 0x64) &= static_cast<u16>(~Menus::kHeld);
        Count("menus_freed")++;
        Log("campaign: the menus waited for themselves (%s): freed", Show(m).c_str());
    }
    // He is alive and on the right map, but far away: he is taken to where the others' scene began.
    void Fetch(const Spot& at) {
        std::copy_n(at.pos, 3, spot_);
        spot_area_ = g_world.area;
        Count("scenes_fetched")++;
        Log("campaign: taken to the scene, which cannot load from here");
        fetched_at_ = g_f.now;
        PutAtSpot(2);
    }
    void PutAtSpot(int mode) {        // 2: onto the ground, which is under the floor in a house; 0: right there
        struct { double pos[3]; float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; u32 pad = 0; } t;
        std::copy_n(spot_, 3, t.pos);
        t.pos[2] += 0.3;
        TeleportSam(g_world.player, &t, mode, nullptr, 0);
        put_at_ = g_f.now;
    }
    // The ground there loads only after he has arrived, and he falls meanwhile: he is put on it once it is there (seen 300 m under it, and under the floor of a house).
    void Land() {
        if (!fetched_at_ || g_f.now - put_at_ < 1000 || g_world.bit(24) || !g_world.player) return;
        if (g_world.bit(6) && !InDark()) { fetched_at_ = landed_at_ = 0; return; }     // the scene has begun and moves him itself
        if (g_world.pos[2] < spot_[2] - 1) { PutAtSpot(0); landed_at_ = 0; }
        else if (!landed_at_) landed_at_ = g_f.now;
        if (g_f.now - fetched_at_ > 30000 || (landed_at_ && g_f.now - landed_at_ > 3000)) fetched_at_ = landed_at_ = 0;
    }
    bool InDark() const { return std::any_of(dark_.begin(), dark_.end(), [](const auto& d) { return d.second.since() != 0; }); }
    void TellEnd(const EndWire& w) {
        if (session::Create(EndKey(w.net)) && session::Put(EndKey(w.net), 0, w)) ends_[w.net] = w;
    }
    // This game is through with the scene of here_.
    void Through() {
        const Guid net = here_;
        here_ = {};
        u8* i = here_serial_ ? Resident(net) : nullptr;
        u8* n = i && Busy(i) ? SceneNode(i) : nullptr;
        if (!n || Waits(n)) return;
        const EndWire w{net, At<Guid>(n, 0x10), here_serial_};
        if (g_f.host) OnEnded(w);
        else campaign::Tell(kHost, kSceneEnded, w);
    }
    // Does the scene of the session play here? It is never the player's own, whenever it begins.
    bool SharedPlays() {
        bool small_one = false;
        const Guid k = AnyOn() ? Key(small_one) : Guid{};
        if (!k) return false;
        if (k != looked_) { looked_net_ = Playing(k).net; looked_ = looked_net_ ? k : Guid{}; }
        return SlotOf(looked_net_) >= 0;
    }
    // Most networks run all the time and wait at some node: the scene is a step to another node, as the network's own conditions make it.
    static bool Goto(u8* i, const Guid& node) {
        u8* n = NodeOf(i, node);
        if (!n) return false;
        if (!Busy(i)) SceneStart(i, n);
        else {
            alignas(16) u8 visited[0x210]{};
            SceneGoto(i, SceneNodeInstance(i, n), visited);
        }
        return true;
    }
    static bool Play(const Spot& at) {
        u8* i = Resident(at.net);
        const u8* n = i && At<u64>(i, 0xF0) ? NodeOf(i, at.node) : nullptr;
        return n && (!Waits(n) || OnThisMap(n)) && Goto(i, at.node);
    }
    void Tell() { session::Put(me_key_, 0, me_); }
    void Status(u8 s) {
        if (me_.status == s && me_.serial == scene_.serial) return;
        me_.serial = scene_.serial;
        me_.status = s;
        if (s != kWatching) me_.skip = 0;
        if (s == kCannot && scene_.on && !scene_.at.local) {
            if (Missed(cut_, g_f.now - LastPicture(), seen_.contains(scene_.at.node))) missed_[scene_.at.net] = scene_.serial;
            else late_[scene_.at.net] = scene_.at;
        }
        Tell();
    }
    u64 LastPicture() const { return std::max(cut_at_, dark_until_); }
    // Raised as long as somebody may wait for this player, and heard of everybody else.
    void Beat() {
        const u64 ms = g_f.now - std::exchange(heard_at_, g_f.now);
        for (const PlayerId p : session::Players()) {          // the one object of each that counts, not all that somebody may have made
            session::Update u;
            WatchWire w;
            if (!session::Get(MakeKey(kScene, MadeId(p, 0)), u) || !Unpack(u, 0, w)) continue;
            u64 word = 0;
            std::memcpy(&word, &w, sizeof w);
            pulses_[p].Step(ms, word);
        }
        if ((me_.status != kWaiting && me_.status != kWatching) || g_f.now < next_beat_ || !session::Up()) return;
        next_beat_ = g_f.now + 2000;
        ++me_.beat;
        Tell();
    }
    void Learn(const session::Update& u) {
        SceneWire w;
        if (session::HostRole() || !Unpack(u, 0, w) || !SanePlace(w.at.pos)) return;
        Slot& s = slots_[u.id()];
        if (w.serial != s.w.serial) s.since = g_f.now;
        s.w = w;
        if (static_cast<int>(u.id()) == slot_ && w.serial == scene_.serial) scene_ = w;
    }
    // Which scene is this player's? The one that follows on his own; else a new one, once he has none.
    void Pick() {
        for (u32 k = 0; k < kSlots; ++k) {
            const SceneWire& w = slots_[k].w;
            if (!w.on || slots_[k].met == w.serial) continue;
            const bool mine = static_cast<int>(k) == slot_ || w.at.net == here_;
            const bool near_by = me_.status == kWaiting && !cut_ && w.at.local && Apart(g_world.area, g_world.pos, w.at.area, w.at.pos) <= 100;
            if (mine || near_by || !Engaged()) Enter(static_cast<int>(k), session::Ms() - w.ms > 8000);      // a late joiner finds it half over
        }
    }
    bool Engaged() const { return scene_.on && me_.serial == scene_.serial && (me_.status == kWaiting || me_.status == kWatching); }
    void Enter(int k, bool late) {
        slot_ = k;
        slots_[k].met = slots_[k].w.serial;
        scene_ = slots_[k].w;
        Fresh(late);
    }
    void Off(u32 k) {
        slots_[k].w.on = 0;
        session::Put(MakeKey(kScene, k), 0, slots_[k].w);
        if (static_cast<int>(k) == slot_) scene_ = slots_[k].w;
    }
    int SlotOf(const Guid& net) const { for (u32 k = 0; net && k < kSlots; ++k) if (slots_[k].w.on && slots_[k].w.at.net == net) return static_cast<int>(k); return -1; }
    bool AnyOn() const { return std::any_of(slots_.begin(), slots_.end(), [](const Slot& s) { return s.w.on != 0; }); }
    u32 SerialOf(const Guid& net) const {      // of its scene; of none, then the last of all
        if (const int k = SlotOf(net); k >= 0) return slots_[k].w.serial;
        u32 n = 0;
        for (const Slot& s : slots_) n = std::max(n, s.w.serial);
        return n;
    }
    void Fresh(bool late) {
        since_ = g_f.now;
        tried_ = false;
        // Whoever is in the next scene already is through with this one: a wish to skip that waited for the others is granted.
        if (sh::wish && cut_ && here_ != scene_.at.net) skip_ = key_;
        sh::wish = false;
        if (joined_ == scene_.at.net && joined_serial_ != scene_.serial) joined_ = {};
        if (!late) missed_.erase(scene_.at.net);
        Status(late ? kCannot : kWaiting);
        Log("campaign: scene %u: network %s, begun by player %u%s", scene_.serial, Str(scene_.at.net).c_str(), scene_.by, late ? ", too late for this game" : "");
    }
    void Announce(const Spot& at, PlayerId by) {
        if (!at.net || SlotOf(at.net) >= 0) return;                                                   // begun by another game too
        if (const auto t = told_.find(at.node); t != told_.end() && g_f.now - t->second < 600000) return;   // a player who comes to it later sees it alone
        int k = -1;
        for (int n = 0; n < static_cast<int>(kSlots) && k < 0; ++n) if (slots_[n].w.on && Watched(by, slots_[n].w.serial)) k = n;      // this is how his goes on
        const bool beside = k < 0 && AnyOn();
        for (int n = 0; n < static_cast<int>(kSlots) && k < 0; ++n) if (!slots_[n].w.on || !StillOn(slots_[n])) k = n;
        if (k < 0) { Count("scenes_too_many")++; return; }              // this one stays a player's own
        if (beside) Count("scenes_beside")++;
        if (ends_.erase(at.net)) session::Remove(EndKey(at.net));       // it goes on from there
        SceneWire& w = slots_[k].w;
        w = {SerialOf({}) + 1, at, session::Ms(), by, 1};
        slots_[k].since = g_f.now;
        begun_[at.net] = w.serial;
        told_[at.node] = g_f.now;
        session::Put(MakeKey(kScene, static_cast<u64>(k)), 0, w);
        Count("scenes_announced")++;
        Pick();
    }
    // Every game's own scripts usually start it too: they get a moment; then it is started here, if it can be.
    void Join() {
        if (!scene_.on || me_.serial != scene_.serial || me_.status != kWaiting) return;
        const u64 t = g_f.now - since_, quiet = g_f.now - std::max({since_, dark_until_, cut_ ? 0 : cut_at_});
        Expected e;
        e.map = g_world.area != scene_.at.area;
        e.remote = !tried_ && Far();
        e.away = g_world.phase == Phase::room || g_world.phase == Phase::dead || g_world.phase == Phase::loading;
        e.cut = cut_;
        e.same = here_ == scene_.at.net;
        e.dark = InDark();
        if (NotExpected(t, quiet, e)) { Count("scenes_missed")++; Log("campaign: scene %u cannot be seen here", scene_.serial); Status(kCannot); return; }
        if (cut_ || t < 700 || tried_ || g_world.phase != Phase::world || !g_f.quiet || !SceneAllowed()) return;
        // The order that leads to it was done a moment ago, and its pages open or shut just now: a scene in between, and they never come to an end.
        if (const Menus m = MenusNow(); !m.Idle()) {
            if (std::exchange(waited_, scene_.serial) != scene_.serial) { Count("scenes_waited_for_menus")++; Log("campaign: scene %u waits for the menus (%s)", scene_.serial, Show(m).c_str()); }
            return;
        }
        tried_ = true;
        if (scene_.at.local && g_set.on("holograms.on", true) && OfBuilding(Resident(scene_.at.net))) { Count("scenes_looked_on")++; Log("campaign: scene %u is somebody's own at a terminal: looked on", scene_.serial); Status(kCannot); return; }
        if (seen_.contains(scene_.at.node) || !Play(scene_.at)) { Count("scenes_missed")++; Log("campaign: scene %u %s", scene_.serial, seen_.contains(scene_.at.node) ? "was seen here before" : "is not at hand here"); Status(kCannot); return; }
        joined_ = scene_.at.net;
        joined_serial_ = scene_.serial;
        held_.Begin(g_f.now);
        Count("scenes_joined")++;
    }
    struct Parked { Guid before, at; u64 again = 0; unsigned tries = 0; };

    bool Far() const { return scene_.at.local && Apart(stood_area_, stood_, scene_.at.area, scene_.at.pos) > 100; }
    // f(status, skip) of every other player for a scene; one who has not said anything yet counts as waiting for a while.
    // One whose line is down keeps the place for minutes and its last word with it, one who still joins has seen nothing, one whose game stands still says
    // nothing new: they hold nobody up.
    static bool LineUp(PlayerId p) {
        session::Update u;
        return session::Get(MakeKey(kPlayers, p), u) && u.data.size() > kPfState && !u.data[kPfState].empty() && u.data[kPfState][0] == static_cast<u8>(PlayerState::here);
    }
    template <class F> bool Others(u32 serial, u64 since, F f) const {
        for (const PlayerId p : session::Players()) {
            if (p == g_f.self || !LineUp(p)) continue;
            session::Update u;
            WatchWire w;
            const bool there = session::Get(MakeKey(kScene, MadeId(p, 0)), u) && Unpack(u, 0, w) && w.serial == serial;
            if (const auto h = pulses_.find(p); there && h != pulses_.end() && !h->second.alive()) continue;
            if (f(there ? w.status : g_f.now - since < 3000 ? u8{kWaiting} : u8{kIdle}, there && w.skip)) return true;
        }
        return false;
    }
    // Did this player see that scene? Then what begins next in his game is how it goes on.
    bool Watched(PlayerId p, u32 serial) const {
        session::Update u;
        WatchWire w = me_;
        if (p != g_f.self && !(session::Get(MakeKey(kScene, MadeId(p, 0)), u) && Unpack(u, 0, w))) return false;
        return w.serial == serial && (w.status == kWatching || w.status == kFinished);
    }
    bool Agreed() const { return !Others(scene_.serial, since_, [](u8 s, bool skip) { return s == kWaiting || (s == kWatching && !skip); }); }
    struct Slot { SceneWire w; u64 since = 0; u32 met = 0; };      // met: the last one of it that this player took part in, or was told he cannot
    bool StillOn(const Slot& s) const {
        const auto in_it = [](u8 v) { return v == kWaiting || v == kWatching; };
        return (me_.serial == s.w.serial && in_it(me_.status)) || Others(s.w.serial, s.since, [&](u8 v, bool) { return in_it(v); });
    }

    static constexpr u32 kSlots = 4;
    std::array<Slot, kSlots> slots_;  // the scenes that are on, as the table says
    int slot_ = 0;                    // this player's
    SceneWire scene_;                 // what is in it, or was when he took part
    WatchWire me_;
    ObjKey me_key_ = 0;
    Guid here_, key_;                 // the network of the last scene in this game; the sequence that plays now
    Guid skip_;                       // the sequence that everybody agreed to skip, though the next scene has begun
    std::set<Guid> seen_;             // the nodes played here since the last load
    double stood_[3]{};               // where Sam was before it
    u16 stood_area_ = 0;
    u64 since_ = 0, next_end_ = 0, cut_at_ = 0;
    u64 dark_until_ = 0;              // his world went dark inside a scene: until when
    u64 next_beat_ = 0, heard_at_ = 0;
    std::map<PlayerId, Pulse> pulses_;
    u64 next_look_ = 0;
    u32 spot_area_ = 0;
    double spot_[3]{};                // where he was taken to, and when; 0: he stands on his feet
    u64 fetched_at_ = 0, put_at_ = 0, landed_at_ = 0;
    u32 here_serial_ = 0;             // the number of the scene watched last; 0: it was not everybody's
    std::map<Guid, u32> begun_;       // host: the number of the last scene of each network
    std::map<Guid, EndWire> ends_;    // host: as told
    std::map<Guid, Dark> dark_;       // networks that show a black screen until a place is loaded
    std::map<Guid, Guid> stands_;     // the node each network stands at when no scene plays
    std::map<Guid, Parked> parked_;   // stopped ones: at leads into the dark, before is where they stood
    std::map<Guid, u32> missed_;      // scenes not seen here: the network, and the number of the scene
    std::map<Guid, Spot> late_;       // those he only comes to later than the others, and where they began
    std::map<Guid, u64> told_;        // host: the nodes announced in this world, and when
    Guid looked_, looked_net_;        // the sequence whose network was looked up last, while he wakes
    Waking waking_;
    bool cut_ = false, tried_ = false;
    Guid joined_;                     // the network of the scene of the session that the mod started here, and the scene's number
    u32 joined_serial_ = 0;
    HeldScene held_;
    LeaveScene leave_;
    LockedMenus locked_;
    LeftLocked left_;
    u32 waited_ = 0;                  // the scene that had to wait for the menus
    bool own_ = false;                // the scenes that play now belong to a death
    bool together_ = false;           // he saw the last one with others, and has not stood in the world since
};

} // namespace st2::campaign
