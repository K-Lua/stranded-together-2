// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Every piece of cargo exists once and is the same for everybody.
//
// The host owns one object per piece: field 0 is the whole present state (never split), field 1 the kind. A game is brought to the
// table's state in Before (Apply, idempotent) and compared with it in After (Walk + Diff). The host commits its own changes at once;
// a guest's change happens in his game first, is asked for by event and stands while the question is open: the first one the host
// hears wins, the loser's piece is put where the table says. A piece in somebody else's hands is parked: warehouse carrier, slot 60,
// where it has no entity and nobody can reach it.
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

#include "cargo.hpp"
#include "world_rules.hpp"

#include "../hook.hpp"
#include "../json.hpp"
#include "../session_file.hpp"
#include "../transfer.hpp"
#include "../world.hpp"
#include "cargo_flight_rules.hpp"
#include "cargo_owned.hpp"
#include "cargo_rules.hpp"
#include "players.hpp"
#include "rate.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using namespace cargo;

bind::Var<u8*> ManagerPtr{"cargo", "BaggageManagerPtr"};
bind::Fn<u8*(u8* mgr, const u64* id)> FindBaggageById{"cargo", "FindBaggageById"};
bind::Fn<u8*(u8* carrier, u8 slot_type)> CarrierFindSlot{"cargo", "CarrierFindSlot"};
bind::Fn<u64*(u8* mgr, u64* id, void* params)> RequestCreateBaggage{"cargo", "RequestCreateBaggage"};
bind::Fn<void(void* params)> CreateParamsCtor{"cargo", "CreateParamsCtor"};
bind::Fn<void(u8* mgr, u8* bag)> DeleteBaggage{"cargo", "DeleteBaggage"};
bind::Fn<void(u8* slot, u8* bag, u8 notify, u64 zero)> SlotRemoveBaggage{"cargo", "SlotRemoveBaggage"};
bind::Fn<u8(u8* slot, u8* bag, u8 flag)> SlotMoveBaggageHere{"cargo", "SlotMoveBaggageHere"};
bind::Fn<void(u8* bag, const void* transform, u8 notify, u8 immediate)> SetBaggageTransform{"cargo", "SetBaggageTransform"};
bind::Fn<void(u8* bag, i16 area)> SetBaggageArea{"cargo", "SetBaggageArea"};
bind::Fn<u8(u8* bag, u8* slot)> CanMoveOne{"cargo", "CanMoveOne"};
bind::Fn<u8(u8* mgr)> IsAreaChanging{"cargo", "IsAreaChanging"};
bind::Fn<u8()> IsBaggageUpdatePaused{"cargo", "IsBaggageUpdatePaused"};
bind::Fn<void(u64 id)> ExportDeleteBaggage{"cargo", "ExportDeleteBaggage"};
bind::Fn<void(u64 id, u8 a, u8 has_dir, const float* dir)> ExportBreakBaggage{"cargo", "ExportBreakBaggage"};
bind::Fn<void(u32 name, u8 slot_type)> ExportCreateAndAdd{"cargo", "ExportCreateAndAddBaggageToPlayer"};
bind::Fn<u64(u8* mgr, void* stream)> LoadBaggage{"cargo", "LoadBaggage"};
bind::Fn<u64(u8* out, u8* bag)> BuildSavedBaggage{"cargo", "BuildSavedBaggage"};
bind::Fn<u64(u8* context)> DeliverBaggage{"cargo", "DeliverBaggage"};
bind::Fn<u64(void* generator)> LostGeneratorUpdate{"cargo", "LostGeneratorUpdate"};
bind::Fn<void(u8* mgr, float dt)> MakePending{"cargo", "MakePendingBaggages"};
bind::Fn<u8*(void* unused, u32 name)> FindKind{"cargo", "FindBaggageListItem"};
bind::Fn<u8*(u8* mgr, u8* kind)> PickModel{"cargo", "BaggageManager_PickEntityResource"};
bind::Fn<u8*(void* unused, u8* bag)> PickVariation{"cargo", "BaggageManager_PickVariation"};
bind::Fn<void(void* list, const void* params)> PushPending{"cargo", "PushPendingBaggage"};
bind::Fn<int(void* list, u8* value)> PushPointer{"cargo", "PushPointer"};
bind::Fn<void(u8* mover, float dt)> CartMoverUpdate{"cargo", "CartMover_Update"};
bind::Fn<void()> DisconnectCart{"cargo", "DisconnectCart"};
bind::Fn<void(u8* bag, void* info)> ApplyDamage{"cargo", "ApplyBaggageDamage"};
bind::Fn<void(u8* mover, const float* v)> SetVelocity{"cargo", "PhysicsMover_SetVelocity"};
bind::Fn<void(u8* body, const void* transform, const float* velocity, const float* spin)> SetBody{"cargo", "PhysicsBody_SetTransform"};
bind::Fn<void(u8* entity, const void* transform)> SetEntity{"cargo", "EntitySetWorldTransform"};
bind::Fn<void(u8* entity)> PropagateEntity{"cargo", "EntityPropagateTransform"};

constexpr const char* kWhereNames[] = {"ground", "player", "carrier", "gone", "parked", "absent"};
constexpr u8 kTrashSlot = 56, kParkSlot = 60;

#pragma pack(push, 1)
struct Head { u32 count = 0; u8 ready = 0; };
struct Tally { u64 mission = 0; u32 delivered = 0; };   // the other objects of kCargoHead: one per order
#pragma pack(pop)

struct Transform { double pos[3]{}; float rot[9]{1, 0, 0, 0, 1, 0, 0, 0, 1}; u32 pad = 0; };
static_assert(sizeof(Transform) == 64);

struct Entry {
    State want, have;        // the table's, and this game's when it last agreed (or was asked for)
    Kind kind;
    u64 local = 0;
    float max[3]{};
    bool listed = false;     // in the shared table (a guest's new piece is not, until the host made it)
    bool applied = false;    // this game was brought to `want`
    bool fresh = false;      // host, after a load: what the game has now is the truth
    u32 seq = 0, ans_rev = 0;
    bool answered = false, accepted = false;
    State was;               // guest: what the table had when he asked
    bool unheard = false;    // guest: the line went down before the answer
    bool by_hand = false;    // guest: changed beside him while nobody could be told
    bool rekey = false;      // the table's order number may be another than the one in this game's record
    u32 place_rev = 0;       // host: the revision of the last change of place, whose it was, and where to
    PlayerId place_by = kHost;
    double place_pos[3]{};
    u32 pass = 0, fights = 0, tries = 0;
    u64 next_ms = 0, created_ms = 0, gone_ms = 0, removed_ms = 0, touch_ms = 0, soft_ms = 0, limbo_ms = 0, sent_ms = 0, fight_ms = 0;
    u32 failed = 0;          // how often the game made none when it was asked to
    u64 placed_ms = 0;       // host: when a guest last said where it lies
};
struct Stray { u32 name = 0, pass = 0; u64 mission = 0; double pos[3]{}; bool mine = false, limbo = false, npc = false; u8 slot = 0; u16 area = 0; State first; };   // first: where it was in this world at first
// A piece on its way, moved by this game's physics: told to the others until it lies.
struct Flight { ObjKey key = 0; Tale way; Rest rest; u64 began = 0, over_ms = 0; };
// The same from somebody else's game: led along here.
struct Led { ObjKey key = 0; PlayerId from = kHost; Way way; Glide glide; bool here = false, grounded = false; u64 heard_ms = 0, over_ms = 0, let_go_ms = 0; Behind behind; };
struct TrailPoint { double ms = 0; u8 where = kAbsent; bool body = false; double pos[3]{}; float rot[9]{}; };
struct CarrierRef { u8* at; u8 type; u64 id; double pos[3]; u16 area; };

constexpr bool kKeepBelongings = true;             // host: what a guest carries and wears is his again when he comes back
// Written, but not proven with two real games: off, and all is as in 0.4.0. `true` switches one on; what is missing for it is in docs/live-cargo.md.
constexpr bool kShareCarts = false;                // floating carriers, what lies on them, tied loads
constexpr bool kShareBoard = false;                // a coffin board on a player's line is his, though nobody drives it
constexpr bool kShareBodies = false;               // bodies as cargo
constexpr bool kShareLockers = false;              // what a player takes out of a public locker
constexpr bool kHostMines = false;                 // guests get only what the host's mines made
constexpr bool kOrderNumbers = false;              // a piece's order number is written into the records that exist already
constexpr bool kKnownAgain = false;                // who returns under another number finds the piece he had just made

// ---- shared with hooks, which run on whatever thread the game likes
std::atomic<u32> g_loads{0};
std::atomic<u64> g_saved_serial{0}, g_lost_skipped{0}, g_saved_as_loose{0}, g_not_saved{0}, g_model_waits{0}, g_model_never{0}, g_carrier_gone{0}, g_mined_skipped{0};
std::atomic<bool> g_quiet{false};
std::mutex g_mutex;
struct SavedPlace { Transform t; u16 area; };
std::unordered_map<u64, SavedPlace> g_parked;      // local id -> where a save shall say it lies
std::unordered_map<u64, SavedPlace> g_laid;        // the same pieces: where the last save says it
std::unordered_set<u64> g_copies;                  // host, local ids: guests' equipment lying about, and what they delivered a moment ago; no save shall hold it
std::vector<u64> g_delivered;                      // local ids, from the hook to After
std::unordered_set<u64> g_led;                     // local ids of pieces that somebody else's game moves

u64 (*o_load)(u8*, void*);
u64 (*o_build_saved)(u8*, u8*);
u64 (*o_deliver)(u8*);
u64 (*o_lost)(void*);
void (*o_make_pending)(u8*, float);
void (*o_damage)(u8*, void*);

u64 OnLoad(u8* unset, void* stream) {     // the game calls it without its first argument
    const u64 r = o_load(unset, stream);
    { std::lock_guard l(g_mutex); g_parked.clear(); g_laid.clear(); g_copies.clear(); }      // the same ids now name other pieces, session or not
    u8* mgr = ManagerPtr ? *ManagerPtr : nullptr;
    if (!mgr) return r;
    g_saved_serial = At<u64>(mgr, 0x242C0);        // ids below it are the save's, above it are made here
    ++g_loads;
    return r;
}
// A save must not swallow what others carry: a parked piece is written as lying where its carrier is.
u64 OnBuildSaved(u8* out, u8* bag) {
    const u64 r = o_build_saved(out, bag);
    std::lock_guard l(g_mutex);
    if (g_copies.contains(At<u64>(bag, 0x18))) {   // written as a free record: the owner's copies end with his visit, not with this session
        for (std::size_t off : {0xD0, 0xD8, 0xE0, 0xF0, 0x100, 0x110}) At<u64>(out, off) = ~0ull;
        At<u64>(out, 0xE8) = At<u64>(out, 0xF8) = 0;
        At<u32>(out, 0x118) = At<u32>(out, 0x11C) = ~0u;
        At<u64>(out, 0x120) = 0;
        At<u32>(out, 0x128) = 0;
        At<u32>(out, 0x140) = 0xFFFF;
        std::memset(out + 0x171, 0, 6);
        At<u8>(out, 0x172) = 0xFF;
        std::memset(out + 0x184, 0, 16);
        ++g_not_saved;
        return r;
    }
    const auto it = g_parked.find(At<u64>(bag, 0x18));
    if (it == g_parked.end()) return r;
    std::memcpy(out, &it->second.t, sizeof(Transform));
    At<u64>(out, 0xE0) = ~0ull;                    // carrier id
    At<u64>(out, 0x110) = ~0ull;                   // carrier identifier and type
    At<u32>(out, 0x118) = ~0u;                     // slot type
    At<u16>(out, 0x140) = it->second.area;
    At<u16>(out, 0x142) = 0;
    At<u8>(out, 0x171) = 1;                        // loose
    g_laid.insert_or_assign(it->first, it->second);
    ++g_saved_as_loose;
    return r;
}
u64 OnDeliver(u8* ctx) {
    const u64 r = o_deliver(ctx);
    const i32 n = At<i32>(ctx, 0x20);
    const u64* ids = At<u64*>(ctx, 0x28);
    if (n > 0 && n <= 1024 && ids) { std::lock_guard l(g_mutex); g_delivered.insert(g_delivered.end(), ids, ids + n); }
    return r;
}
// Whose game moves a piece says what the impact did to it: here it would break a second time.
void OnDamage(u8* bag, void* info) {
    { std::lock_guard l(g_mutex); if (!g_led.empty() && g_led.contains(At<u64>(bag, 0x18))) return; }
    o_damage(bag, info);
}
u64 OnLostGenerator(void* gen) {
    if (g_quiet) { ++g_lost_skipped; return 0; }   // a guest gets the host's lost cargo, not his own
    return o_lost(gen);
}

// Is that carrier still there? -1: the list is in use, ask again later.
int CarrierStands(u8* m, const u8* carrier, u64 id) {
    HoldSrw hold(m + 0x36748, HoldSrw::try_shared);
    if (!hold) return -1;
    int there = 0;
    for (const auto& [count, list] : {std::pair{0x24278, 0x24280}, std::pair{0x24268, 0x24270}}) {
        u8** p = At<u8**>(m, list);
        for (i32 i = 0, n = At<i32>(m, count); p && i < n && !there; ++i) there = p[i] == carrier && At<u64>(p[i], 0x18) == id;
    }
    return there;
}
// The game asks for a new piece's model and uses the answer unseen: with a model that is not loaded it ends. It happens to a mission that
// starts while its things are not there. The game's own loader asks the same question and waits, and so do we, before it makes the piece.
// Not for ever: the game puts off saves and terminals while a piece is still to be made. A request may name the carrier the piece goes to by its
// address, and in that time the carrier can go away: the request goes with it.
// The same for a save: its pieces wait in a list of their own, and the game's loader goes through it right after this. It asks for the model too, but has no end
// (seen in a real game with kind c2e27d5: neither that save nor the session's could be loaded again). What bears the mark it takes out by itself.
// The next save is without them, and may go over the one that had them: so nothing is taken out before there is a copy of that.
void GiveUpLoading(u8* m) {
    static LoadStuck stuck;
    static u64 last = 0;
    const u64 ms = NowMs(), passed = ms - std::exchange(last, ms);
    const i32 n = At<i32>(m, 0x121B0);
    u8** list = At<u8**>(m, 0x121B8);
    const bool load = n > 0 && n <= 0x2400 && list && !At<u8>(m, 0x121C1);       // not on the way to another area: those pieces live already
    std::vector<u8*> without;
    for (i32 i = 0; load && i < n; ++i) {
        u8* kind = list[i] ? At<u8*>(list[i], 0x38) : nullptr;
        if (kind && !PickModel(m, kind)) without.push_back(list[i]);
    }
    if (!stuck.Step(passed, load ? n : 0, static_cast<int>(without.size()), game::LoadBusy())) return;
    std::string copy;
    if (!session::GuestRole() && !transfer::KeepLoaded(copy)) {        // a guest's world is the host's
        LogError("cargo: the save waits for %zu pieces whose model does not come. They are not given up, because no copy of the save could be made", without.size());
        return;
    }
    for (u8* bag : without) {
        ++g_model_never;
        LogError("cargo: the model of kind %x did not come: the save is loaded without that piece (%llx, order %llx)", At<u32>(At<u8*>(bag, 0x38), 0x44),
                 static_cast<unsigned long long>(At<u64>(bag, 0x18)), static_cast<unsigned long long>(At<u64>(bag, 0x28)));
        InterlockedOr(reinterpret_cast<volatile long*>(bag + 0xEC), 0x80000);
    }
    // The last error is what the launcher shows.
    LogError("cargo: %zu pieces of cargo could not be loaded and are missing in this world%s%s", without.size(), copy.empty() ? "" : ". The save as it was is kept in saves\\", copy.c_str());
}
constexpr u8 kMined = 0x16;                        // why a piece is made, request +0x69: only a mine says this
void OnMakePending(u8* m, float dt) {
    constexpr std::size_t kSize = 0xF0;
    struct Held { u64 from, carrier; };            // when it was first held back, by `clock`; its carrier's id
    static std::unordered_map<u64, Held> since;
    static u64 clock = 0, last = 0;                // runs only while pieces are made: not through a load or an area change
    static u32 loads = 0;
    GiveUpLoading(m);
    i32& n = At<i32>(m, 0x12168);
    if (n <= 0 || loads != g_loads) since.clear(); // a load begins to count the ids anew
    loads = g_loads;
    if (n <= 0 || IsAreaChanging(m)) return o_make_pending(m, dt);
    std::unordered_map<u64, Held> still;
    std::vector<u8> held;
    const u64 ms = NowMs();
    clock += std::min<u64>(ms - last, 100);
    last = ms;
    for (i32 i = 0; i < n;) {
        u8* p = At<u8*>(m, 0x12170) + i * kSize;
        u8* kind = FindKind(nullptr, At<u32>(p, 0x10));
        const u64 id = At<u64>(p, 0xE8);
        if (kHostMines && g_quiet && At<u8>(p, 0x69) == kMined) { // every game runs its mines: what a guest gets is what the host's mine gave
            ++g_mined_skipped;
            At<u32>(p, 0x10) = ~0u;                // as below
            ++i;
            continue;
        }
        const u8* carrier = At<u8*>(p, 0x60);
        const auto known = since.find(id);
        const int stands = known == since.end() || !carrier ? 1 : CarrierStands(m, carrier, known->second.carrier);
        if (!stands) {
            ++g_carrier_gone;
            Log("cargo: %llx (kind %x) waited for its model, and its carrier is gone", static_cast<unsigned long long>(id), At<u32>(p, 0x10));
            At<u32>(p, 0x10) = ~0u;                // as below
            ++i;
            continue;
        }
        if (stands > 0 && (!kind || PickModel(m, kind))) { ++i; continue; }
        const Held h = known == since.end() ? Held{clock, carrier ? At<u64>(carrier, 0x18) : 0} : known->second;
        if (known == since.end()) { ++g_model_waits; Log("cargo: %llx (kind %x) waits for its model", static_cast<unsigned long long>(id), At<u32>(p, 0x10)); }
        // Its online owner (+0xE0, bit 31) is counted: such a piece is not copied about.
        if (clock - h.from > 30000 || At<u32>(p, 0xE0) >> 31) {
            ++g_model_never;
            LogError("cargo: the model of kind %x did not come: the game goes on without that piece", At<u32>(p, 0x10));
            At<u32>(p, 0x10) = ~0u;                // a kind that does not exist: the game takes its number back and makes nothing
            ++i;
            continue;
        }
        still[id] = h;
        held.insert(held.end(), p, p + kSize);
        std::memmove(p, p + kSize, (n - i - 1) * kSize);
        --n;
    }
    since.swap(still);
    o_make_pending(m, dt);
    for (std::size_t at = 0; at < held.size(); at += kSize) PushPending(&n, held.data() + at);
}

bool Order(u64 mission) { return (mission & 0x1FFFFFFF) && (mission >> 32 & 0x3F); }
bool Finite(const State& s) {
    for (double p : s.pos) if (!std::isfinite(p) || std::abs(p) > 1e6) return false;
    for (float c : s.cond) if (!std::isfinite(c) || c < -1e7f || c > 1e7f) return false;
    return true;
}
u64 Serial(u64 id) { return id & ((1ull << 41) - 1); }
std::string Hex(u64 v) { return Fmt("%llx", static_cast<unsigned long long>(v)); }
Transform ToTransform(const State& s) {
    Transform t;
    bool any = false;
    for (int i = 0; i < 3; ++i) t.pos[i] = s.pos[i];
    for (i16 r : s.rot) any |= r != 0;
    if (any) for (int i = 0; i < 9; ++i) t.rot[i] = static_cast<float>(s.rot[i]) / 32767.0f;
    return t;
}
i16 Unit(float v) { return static_cast<i16>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767)); }

class Cargo : public Feature {
public:
    Cargo() : Feature("cargo", 30) {}

    void Types() override {
        TypeInfo t;
        t.fields = 3;                              // state, kind, ammunition
        t.interval_ms = 100;
        session::Define(kCargo, "cargo", t);
        t.fields = 1;
        t.interval_ms = 250;
        session::Define(kCargoHead, "cargo head", t);
        t.interval_ms = 33;
        t.priority = 0.5f;                         // on a line that is full the players and the table come first
        t.players_create = t.dies_with_owner = true;
        session::Define(kCargoFlight, "cargo flight", t);
    }
    void Setup() override {
        // Without the load hook nothing here knows which ids are common, without the save hook a save loses cargo: no half feature.
        if (!hook::Install(LoadBaggage, &OnLoad, &o_load) || !hook::Install(BuildSavedBaggage, &OnBuildSaved, &o_build_saved)) {
            state = FeatureState::failed;
            Note("the hooks were refused");
            return;
        }
        if (!hook::Install(DeliverBaggage, &OnDeliver, &o_deliver)) Note("deliveries are not told apart from lost pieces");
        stow_ = g_set.on("cargo.stow", true);      // off: what a guest carried lies on the ground when he leaves
        if (g_set.on("cargo.stop_lost_generator", true)) hook::Install(LostGeneratorUpdate, &OnLostGenerator, &o_lost);
        if (!hook::Install(MakePending, &OnMakePending, &o_make_pending)) Note("a mission's piece without a loaded model can end the game");
        if (!hook::Install(ApplyDamage, &OnDamage, &o_damage)) Note("a friend's throw can damage a piece here once more");
        Random(reinterpret_cast<u8*>(&made_), sizeof made_);
        Random(reinterpret_cast<u8*>(&birth_salt_), sizeof birth_salt_);
        session::OnEvent(kEvCargo, false, [this](PlayerId from, Reader& r) { OnEvent(from, r); });
    }

    void SessionStart() override {
        now_ = NowMs();
        pending_.clear();
        Land();
        lags_.clear();
        complete_ = false;
        ready_ms_ = 0;
        if (session::Host()) {
            if (u8* m = stowed_.empty() ? nullptr : Usable()) LayOut(m);
            stowed_.clear();
            Clear();
            table_.clear();
            cart_nets_.clear();
            told_ = {};
            last_at_.clear();
            returning_.clear();
            settled_.clear();
            delivered_count_.clear();
            counted_.clear();
            ResetNames();                          // a new game is played without a load
            return;
        }
        for (auto it = table_.begin(); it != table_.end();) {
            Entry& e = it->second;
            const bool was_asked = !e.listed && !e.removed_ms;
            if (was_asked && IsMade(it->first) && MadeBy(it->first) != session::Self()) { Unbind(e); it = table_.erase(it); continue; }
            if (e.seq && !was_asked) { e.seq = 0; e.unheard = true; }
            ++it;
        }
        ready_ = false;
        for (const session::Update& u : session::All(kCargo)) OnUpdate(u);
        // A new piece whose answer was lost with the line: asked again by the same id, so it cannot come twice.
        for (auto& [net, e] : table_) if (e.seq) Propose(net, e, State(e.have), kOpNew);
    }

    void Before(float dt) override {
        now_ = NowMs();
        const bool guest = session::GuestRole();
        g_quiet = guest && transfer::InSession();
        if (!session::Up()) return;
        if (guest) for (const session::Update& u : session::Updates(kCargo)) OnUpdate(u);
        // A player's number can be given to somebody else in the same moment: then Players() never lacked it, but his presence was new.
        else for (const session::Update& u : session::Updates(kPresence)) if (u.removed || u.added) {
            const PlayerId who = MadeBy(u.key);
            Drop(who);
            if (u.added && !u.removed && who != kHost) returning_.insert(who);
        }
        if (loads_ != g_loads) { loads_ = g_loads; Loaded(); }
        if (serial_ != g_world.serial) { serial_ = g_world.serial; WorldChanged(); }
        for (const session::Update& u : session::Updates(kCargoFlight)) OnFlight(u);
        for (auto it = pending_.begin(); it != pending_.end();) {
            const u64 net = *it++;                                             // Settle erases it
            const auto e = table_.find(net);
            if (e == table_.end()) { pending_.erase(net); continue; }
            if (e->second.answered && e->second.want.rev >= e->second.ans_rev) Settle(net, e->second);
            else if (now_ - e->second.sent_ms > 10000) { ++counters["timeouts"]; Settle(net, e->second); }
        }
        u8* m = Usable();
        if (!m || !Calm() || (guest && !ready_)) return;
        NewFrame();
        int left = 24;
        creates_ = 4;
        work_.assign(todo_.begin(), todo_.end());
        for (std::size_t i = 0; i < work_.size() && left > 0; ++i) {
            const u64 net = work_[(i + rotate_) % work_.size()];
            const auto it = table_.find(net);
            if (it == table_.end()) { todo_.erase(net); continue; }
            Entry& e = it->second;
            if (e.seq) { todo_.erase(net); continue; }
            if (e.next_ms > now_) continue;
            if (Apply(m, net, e)) { e.applied = true; e.tries = 0; todo_.erase(net); ++applied_; }
            else if (e.next_ms <= now_) e.next_ms = now_ + 100;
            --left;
        }
        rotate_ += 24;
        LeadAll(m, dt);
    }

    void After(float) override {
        now_ = NowMs();
        if (!session::Up()) {
            if (u8* m = session::GuestRole() && ready_ ? Usable(true) : nullptr; m && !MenuOpen()) { NewFrame(); Walk(m); }
            return;
        }
        if (now_ >= sweep_ms_) { sweep_ms_ = now_ + 1000; Sweep(); }
        {
            std::lock_guard l(g_mutex);
            for (u64 id : g_delivered) delivered_[id] = now_;
            g_delivered.clear();
        }
        u8* m = Usable();
        if (!m || MenuOpen() || (session::Guest() && g_world.phase == Phase::cutscene)) { still_ = false; return; }
        Trail(m);
        NewFrame();                                // the game may have dropped some carriers since Before
        if (g_world.entity) {
            still_ = Dist(g_world.pos, last_pos_) < 0.01;
            std::copy_n(g_world.pos, 3, last_pos_);
        }
        Walk(m);
        Fly(m);
    }

    void Stopped() override {                      // nobody leads a piece any more, and lost cargo is this game's own again
        g_quiet = false;
        std::lock_guard l(g_mutex);
        g_led.clear();
    }
    std::string Command(const std::vector<std::string>& a) override;
    // Asked for every player in every frame: the table is looked through ten times a second, not once per question.
    std::vector<cargo::Held> CarriedBy(PlayerId who) {
        if (const u64 t = NowMs(); t - held_ms_ >= 100) {
            held_ms_ = t;
            held_.clear();
            for (auto& [net, e] : table_) {
                if (e.want.where != kPlayer) continue;
                if (const auto f = leds_.find(net); f != leds_.end() && f->second.here) continue;   // it left his hand, the table is a moment behind
                cargo::Held h;
                h.net = net; h.local = e.local; h.name = e.kind.name; h.slot = e.want.slot; h.order = e.want.order; h.rev = e.want.rev; h.look = {e.kind.look[0], e.kind.look[1]};
                const Transform t2 = ToTransform(e.want);
                for (int i = 0; i < 3; ++i) { h.offset[i] = static_cast<float>(e.want.pos[i]); h.cond[i] = e.want.cond[i]; }
                std::copy_n(t2.rot, 9, h.rot);
                held_[e.want.holder].push_back(h);
            }
            for (auto& [p, v] : held_) std::sort(v.begin(), v.end(), [](auto& x, auto& y) { return std::tie(x.slot, x.order, x.net) < std::tie(y.slot, y.order, y.net); });
        }
        const auto it = held_.find(who);
        return it == held_.end() ? std::vector<cargo::Held>{} : it->second;
    }
    u64 NetOf(u64 local) const { const auto it = net_of_.find(local); return it == net_of_.end() ? 0 : it->second; }
    cargo::Model ModelOf(const cargo::Held& h) {
        cargo::Model r;
        u8* m = Usable();
        u8* kind = m ? FindKind(nullptr, h.name) : nullptr;
        u8* model = kind ? PickModel(m, kind) : nullptr;
        if (!model) return r;
        r.resource = At<Guid>(model, 0x10);
        r.volume = At<u8>(kind, 0x4D);
        u8* b = h.local ? Named(m, h.local, h.name) : nullptr;
        r.colour = b ? ColourOf(b) : h.look;
        return r;
    }
    // A coffin board on the line hangs there by a carrier like a cart's, which names neither the vehicle nor a piece: it is known by where it is.
    bool BoardOnLine(double* pos) {
        u8* m = kShareBoard ? Usable() : nullptr;
        u8** list = m ? At<u8**>(m, 0x242A0) : nullptr;
        for (i32 i = 0, n = list ? std::min(At<i32>(m, 0x24298), 64) : 0; i < n; ++i) {
            if (!list[i] || At<u8>(list[i], 0x10) != kCart || std::ranges::any_of(Carts(m), [&](const auto& c) { return c.first == At<u8*>(list[i], 0x58); })) continue;
            CarrierPos(list[i], pos);
            return true;
        }
        return false;
    }
    u64 LocalOf(u64 net) const { const auto it = table_.find(net); return it == table_.end() ? 0 : it->second.local; }
    u32 DeliveredOf(u64 mission) const {
        session::Update u;
        Tally t;
        if (!session::Get(TallyKey(mission), u) || u.data.empty() || u.data[0].size() != sizeof t) return 0;
        std::memcpy(&t, u.data[0].data(), sizeof t);
        return t.mission == (mission & kOrderMask) ? t.delivered : 0;
    }

private:
    static constexpr u64 kOrderMask = 0xE00FFFFFFFFFFFFFull;   // the bits left out number the pieces of one order

    static ObjKey TallyKey(u64 mission) {
        const u64 m = mission & kOrderMask;
        return MakeKey(kCargoHead, (Hash(&m, sizeof m) & (kMadeBit - 1)) | 1);     // object 0 is the head
    }
    void Count(u64 mission, int by) {              // host
        Tally t{mission & kOrderMask, 0};
        u32& n = delivered_count_[t.mission];
        if (by > 0 || n) n += static_cast<u32>(by);
        t.delivered = n;
        session::Create(TallyKey(mission), kHost);
        session::Put(TallyKey(mission), 0, t);
    }
    // The host went back to an older save, and the piece with this number is there again: it was not delivered yet.
    void Uncount(u64 host_id) {
        const auto it = counted_.find(host_id);
        if (it == counted_.end()) return;
        Count(it->second, -1);
        counted_.erase(it);
    }

    // ---- the game's side
    static u8* Manager() {
        u8* m = *ManagerPtr;
        return m && At<void*>(m, 0x10) && At<u8>(m, 0x3664B) ? m : nullptr;
    }
    u8* Usable(bool line_down = false) {
        if (!(line_down ? g_world.in && transfer::InSession() : Acting()) || (session::Guest() && !loads_) || loads_ != g_loads || game::LoadBusy()) return nullptr;   // not with the names of the last world
        u8* m = Manager();
        if (!m || IsAreaChanging(m) || IsBaggageUpdatePaused()) return nullptr;
        if (At<i32>(m, 0x30) > 0x4000) { Note("more records than ids have room for"); return nullptr; }   // bit 55 marks made ids
        return m;
    }
    // 4: the cargo menu, 9: any menu that fills the screen. Such a menu keeps pointers to the pieces it shows.
    static bool MenuOpen() { return g_world.bit(4) || g_world.bit(9) || g_world.bit(0) || g_world.bit(2) || g_world.bit(3) || g_world.bit(12) || g_world.bit(13); }
    static bool Calm() { return !MenuOpen() && (g_world.phase == Phase::world || g_world.phase == Phase::dead); }
    static bool MyCarrier(u8* m, u8* c) {
        for (int i = 0; m && c && i < 4; ++i, c = At<u8*>(c, 0x40)) if (c == At<u8*>(m, 0x24288) || c == At<u8*>(m, 0x24290)) return true;
        return false;
    }
    bool JustLoaded() const { return session::Guest() && now_ - ready_ms_ < 30000; }
    static u8* MySlot(u8* m, u8 type) {
        for (std::size_t off : {0x24288, 0x24290}) if (u8* c = At<u8*>(m, off)) if (u8* s = CarrierFindSlot(c, type)) return s;
        return nullptr;
    }
    static u32 NameOf(u8* b) { u8* k = At<u8*>(b, 0x38); return k ? At<u32>(k, 0x44) : 0; }
    // Vehicles are records of this array too, but the vehicle feature's. The coffin board is its player's own, 2a889790 carries for one that stands on the ground.
    bool Excluded(u8* b) const {
        u8* k = At<u8*>(b, 0x38);
        const u8 st = At<u8>(b, 0x83);
        if (!k || st == 0 || st == 3 || (At<u32>(b, 0xE8) & 0xA)) return true;
        // Strangers' cargo in the public lockers comes from the game's servers, for each player his own. What one of us takes out is in the world.
        const u32 user = At<u32>(b, 0x120);
        const u64 id = At<u64>(b, 0x18);
        const bool strange = (user >= 2 && user != ~0u) || (At<u32>(b, 0xEC) & 1);
        if (strange && !kShareLockers) return true;
        if (strange && !net_of_.contains(id) && !table_.contains(id)) {
            u8* slot = At<u8*>(b, 0x98);
            if (!slot || !MyCarrier(ManagerPtr ? *ManagerPtr : nullptr, At<u8*>(slot, 8))) return true;
        }
        const u8 ct = At<u8>(k, 0x49);
        const u32 n = At<u32>(k, 0x44);
        if ((!kShareCarts && ct == 8) || (!kShareBodies && (ct == 6 || n == 0x3B2EAD77))) return true;
        return ct == 11 || n == 0x5E576A19 || n == 0x2A889790 || n == 0x648BD970;
    }
    // ---- floating carriers: a piece like any other, that also carries. It unfolds where it stands with this flag, and follows whoever pulls it.
    static bool IsCart(u8* b) { const u8* k = At<u8*>(b, 0x38); return k && At<u8>(k, 0x49) == 8; }
    static constexpr u32 kOpenFlag = 1u << 26;     // of bag +0xE8, in the save as well
    static void Unfold(u8* b) {
        HoldSrw hold(b + 0x128, HoldSrw::exclusive);
        At<u32>(b, 0xE8) |= kOpenFlag;
    }
    // Where the load of an unfolded cart lies.
    u8* CartSlot(u8* m, u8* b) {
        const u8* w = IsCart(b) ? BodyOf(b) : nullptr;
        if (w) for (const CarrierRef& c : Carriers(m)) if (c.type == kCart && At<u8*>(c.at, 0x58) == w && At<i32>(c.at, 0x28) > 0) return At<u8*>(c.at, 0x30);
        return nullptr;
    }
    static constexpr std::size_t kTiedByte = 0x3A;  // of the slot: the game draws the strand and holds the load by this alone, and clears it when the slot is empty
    // False as long as there is nothing to tie: what lies on it may come later than the cart.
    bool Tie(u8* m, u8* b, bool on) {
        u8* s = CartSlot(m, b);
        if (!s) return !on;
        if (on && At<i32>(s, 0x10) <= 0) return false;
        At<u8>(s, kTiedByte) = on;
        return true;
    }
    static u8* CartMoverOf(u8* b) {
        u8* w = BodyOf(b);
        u8* mover = w ? At<u8*>(w, 0xC0) : nullptr;
        return mover && At<u8*>(At<u8*>(mover, 0), 0x148) == reinterpret_cast<u8*>(CartMoverUpdate.at) ? mover : nullptr;
    }
    // Pulled by this player: the game counts its load as his.
    static bool Towed(u8* m, u8* b) {
        const u8* w = IsCart(b) ? BodyOf(b) : nullptr;
        return w && Pulled(m, w);
    }
    static bool Pulled(const u8* m, const u8* entity) {
        u8** list = At<u8**>(m, 0x242A0);
        for (i32 i = 0, n = std::min(At<i32>(m, 0x24298), 64); list && i < n; ++i) if (list[i] && At<u8*>(list[i], 0x58) == entity) return true;
        return false;
    }
    // The carts of this world by their bodies. What lies on one is told by the cart's name in the table: its carrier has another number in every game.
    const std::vector<std::pair<const u8*, u64>>& Carts(u8* m) {
        if (carts_known_) return carts_;
        carts_known_ = true;
        carts_.clear();
        for (const u64 net : cart_nets_) {
            const auto t = table_.find(net);
            u8* b = t != table_.end() && t->second.local ? Named(m, t->second.local, t->second.kind.name) : nullptr;
            if (const u8* w = b && !At<u8*>(b, 0x98) ? BodyOf(b) : nullptr) carts_.push_back({w, net});
        }
        return carts_;
    }
    // Before it is folded up here: what lies on it here would go with it.
    void Unload(u8* m, u8* b) {
        const u8* w = IsCart(b) ? BodyOf(b) : nullptr;
        if (!w) return;
        std::vector<std::pair<u8*, u8*>> load;
        for (const CarrierRef& c : Carriers(m)) {
            if (c.type != kCart || At<u8*>(c.at, 0x58) != w) continue;
            u8* s = At<u8*>(c.at, 0x30);
            for (i32 i = 0, n = std::min(At<i32>(c.at, 0x28), 64); s && i < n; ++i, s += 0x1D0) {
                u8** stacks = At<u8**>(s, 0x18);
                for (i32 k = 0, q = std::min(At<i32>(s, 0x10), 256); stacks && k < q; ++k) {
                    u8** pieces = stacks[k] ? At<u8**>(stacks[k], 0x110) : nullptr;
                    for (i32 j = 0, z = pieces ? std::min(At<i32>(stacks[k], 0x108), 64) : 0; j < z; ++j) load.push_back({s, pieces[j]});
                }
            }
        }
        for (const auto& [slot, piece] : load) {
            SlotRemoveBaggage(slot, piece, 1, 0);
            if (const u64 net = NetOf(At<u64>(piece, 0x18))) if (const auto t = table_.find(net); t != table_.end() && !t->second.seq) Want(net, t->second);
        }
    }
    static Guid ColourOf(u8* b) { const u8* v = PickVariation(nullptr, b); return v ? At<Guid>(v, 0x10) : Guid{}; }
    // The game moves the pieces of a carrier to another area with it (0x141199d20). One that hangs on another goes where that goes.
    static u16 CarrierArea(const u8* c) {
        for (int up = 0; up < 4 && At<u8*>(c, 0x40); ++up) c = At<u8*>(c, 0x40);
        return At<u16>(c, 0x60);
    }
    static void CarrierPos(u8* c, double* out) {
        u8* e = At<u8*>(c, 0x58);
        for (int i = 0; i < 3; ++i) out[i] = e ? At<double>(e, 0xE8 + i * 8u) : At<double>(c, 0x68 + i * 8u);
    }
    // Where a piece is in this game. limbo: a menu's or a script's hands, perhaps only for a moment.
    State Look(u8* m, u8* b, bool& limbo) {
        State s;
        limbo = false;
        s.area = At<u16>(b, 0x80);
        for (int i = 0; i < 3; ++i) s.cond[i] = At<float>(b, 0x84 + i * 4u);
        if (const u8* ammo = At<u8*>(b, 0xD0)) std::copy_n(ammo, sizeof s.ammo, s.ammo);
        const Transform& t = At<Transform>(b, 0x40);
        u8* slot = At<u8*>(b, 0x98);
        u8* c = slot ? At<u8*>(slot, 8) : nullptr;
        const u8 st = At<u8>(b, 0x83);
        if (st == 4) { s.where = kGone; s.reason = kVanished; limbo = true; return s; }
        if (!c) {
            s.where = kGround;
            limbo = st == 2;                       // in a carrier that is not there (yet)
            for (int i = 0; i < 3; ++i) s.pos[i] = std::round(t.pos[i] * 1000) / 1000;
            for (int i = 0; i < 9; ++i) s.rot[i] = Unit(t.rot[i]);
            if (IsCart(b) && (At<u32>(b, 0xE8) & kOpenFlag)) {
                s.open = cargo::kUnfolded;
                if (const u8* load = CartSlot(m, b); load && At<u8>(load, kTiedByte)) s.open |= cargo::kTied;
            }
            return s;
        }
        s.slot = At<u8>(slot, 0);
        s.ctype = At<u8>(c, 0x10);
        if (MyCarrier(m, c)) {
            s.where = kPlayer;
            s.holder = session::Self();
            s.ctype = 1;
            u8** stacks = At<u8**>(slot, 0x18);    // pointers, one per stack
            u8* stack = At<u8*>(b, 0xA0);
            for (int k = 0, q = std::min(At<i32>(slot, 0x10), 255); stack && stacks && k < q; ++k) {
                if (stacks[k] != stack) continue;
                s.order = static_cast<u16>(k << 8);
                u8** pieces = At<u8**>(stack, 0x110);
                for (int i = 0, n = std::min(At<i32>(stack, 0x108), 64); pieces && i < n; ++i) if (pieces[i] == b) s.order |= static_cast<u16>(i);
            }
            if (u8* e = g_world.entity) {
                const float* er = &At<float>(e, 0x100);
                double d[3];
                for (int i = 0; i < 3; ++i) d[i] = t.pos[i] - At<double>(e, 0xE8 + i * 8u);
                for (int i = 0; i < 3; ++i) s.pos[i] = std::clamp(std::round((d[0] * er[i * 3] + d[1] * er[i * 3 + 1] + d[2] * er[i * 3 + 2]) * 100) / 100, -50.0, 50.0);
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) s.rot[i * 3 + j] = Unit(t.rot[i * 3] * er[j * 3] + t.rot[i * 3 + 1] * er[j * 3 + 1] + t.rot[i * 3 + 2] * er[j * 3 + 2]);
            }
            return s;
        }
        if (s.ctype == kWarehouse && s.slot == kParkSlot) { s.where = kParked; return s; }
        limbo = s.slot >= 56 || s.ctype == kGroundMenu || (s.ctype >= kShelf && s.ctype <= kBackup) || s.ctype == kOtherAreaBandit || s.ctype == kElevator || s.ctype == 1;
        s.where = s.slot == kTrashSlot ? kGone : kCarrier;
        if (s.where == kGone) s.reason = kVanished;
        if (s.ctype == kCart) for (const auto& [w, net] : Carts(m)) if (w == At<u8*>(c, 0x58)) s.carrier = net;
        if (!s.carrier) s.carrier = names_.NameOf(At<u64>(c, 0x18), s.ctype);
        if (!Global(s.ctype)) s.area = CarrierArea(c);
        CarrierPos(c, s.pos);
        if (Wheels(s.ctype)) for (const auto& [p, v] : Driven()) if (v == At<u8*>(c, 0x58)) s.driver = p;
        return s;
    }
    // Slots a piece only passes through, and carriers that are a menu.
    static bool Transient(const State& s) { return s.where == kCarrier && (s.slot >= 56 || s.ctype == kGroundMenu || s.ctype == kBackup || s.ctype == 1); }

    void NewFrame() { carriers_.clear(); driven_known_ = carts_known_ = false; }
    const std::vector<std::pair<PlayerId, u8*>>& Driven() {
        if (!driven_known_) {
            driven_known_ = true;
            driven_.clear();
            for (PlayerId p : session::Players()) if (u8* v = VehicleOf(p)) driven_.push_back({p, v});
        }
        return driven_;
    }
    std::vector<CarrierRef>& Carriers(u8* m) {
        if (!carriers_.empty()) return carriers_;
        HoldSrw hold(m + 0x36748, HoldSrw::try_shared);
        if (!hold) return carriers_;
        u8** p = At<u8**>(m, 0x24280);
        for (i32 i = 0, n = At<i32>(m, 0x24278); p && i < n && i < 8192; ++i) {
            CarrierRef r{p[i], At<u8>(p[i], 0x10), At<u64>(p[i], 0x18), {}, CarrierArea(p[i])};
            CarrierPos(p[i], r.pos);
            carriers_.push_back(r);
        }
        u8** g = At<u8**>(m, 0x24270);
        for (i32 i = 0, n = At<i32>(m, 0x24268); g && i < n && i < 64; ++i) carriers_.push_back({g[i], At<u8>(g[i], 0x10), At<u64>(g[i], 0x18), {}, 0});
        return carriers_;
    }
    u8* ParkingSlot(u8* m) {
        for (const CarrierRef& c : Carriers(m)) if (c.type == kWarehouse) return CarrierFindSlot(c.at, kParkSlot);
        return nullptr;
    }
    // The same carrier in this game: by its name, else the nearest of its kind where it stood (what was built or driven here has other
    // numbers). While somebody drives it, it is what he drives. Found once beyond doubt, it stays the one, wherever it goes.
    u8* SlotFor(u8* m, const State& s) {
        if (s.ctype == kCart && cart_nets_.contains(s.carrier)) {
            for (const auto& [w, net] : Carts(m)) {
                if (net != s.carrier) continue;
                for (const CarrierRef& c : Carriers(m)) if (c.type == kCart && At<u8*>(c.at, 0x58) == w) return CarrierFindSlot(c.at, s.slot);
            }
            return nullptr;                        // folded, far away, or not here yet
        }
        const u8* ride = nullptr;
        for (const auto& [p, v] : Driven()) if (p == s.driver) ride = v;
        std::vector<Seen> seen;
        std::vector<u8*> slots;
        for (const CarrierRef& c : Carriers(m)) {
            if (c.type != s.ctype) continue;
            u8* slot = CarrierFindSlot(c.at, s.slot);
            if (!slot) continue;
            if (Global(s.ctype)) return slot;
            seen.push_back({c.id, ride && At<u8*>(c.at, 0x58) == ride, Apart(c.area, c.pos, s.area, s.pos)});
            slots.push_back(slot);
        }
        bool sure;
        const int i = Which(seen, names_.HereOf(s.carrier, s.ctype), s, sure);
        if (i < 0) return nullptr;
        if (sure && s.carrier) names_.Learn(s.carrier, seen[i].id);
        return slots[i];
    }
    // Where the piece is by now. What stands in a state is old when its carrier has moved on.
    void PlaceNow(u8* m, const State& s, double* out) {
        std::copy_n(s.pos, 3, out);
        if (s.where == kCarrier) if (u8* slot = SlotFor(m, s)) CarrierPos(At<u8*>(slot, 8), out);
    }
    // It lies on what this player rides or pulls.
    static bool OnMyRide(u8* m, u8* b) {
        u8* slot = At<u8*>(b, 0x98);
        u8* c = slot ? At<u8*>(slot, 8) : nullptr;
        u8** list = At<u8**>(m, 0x242A0);
        const i32 n = std::min(At<i32>(m, 0x24298), 64);
        for (int up = 0; c && up < 4; ++up, c = At<u8*>(c, 0x40)) if (list && std::find(list, list + std::max(n, 0), c) != list + std::max(n, 0)) return true;
        return false;
    }
    // Guest: the carriers that came with the host's save. Those of later days have numbers that only this game knows.
    void LearnCommon(u8* m) {
        if (session::Host() || (common_ms_ && now_ - common_ms_ > 5000)) return;
        for (const CarrierRef& c : Carriers(m)) { names_.Common(c.id); if (!common_ms_) common_ms_ = now_; }
    }
    static void SetCondition(u8* b, const State& s, const float* max, bool in_use = false) {   // in_use: he may have fired since
        HoldSrw hold(b + 0x128, HoldSrw::exclusive);
        for (int i = 0; i < 3; ++i) {
            float& f = At<float>(b, 0x84 + i * 4u);
            if (std::abs(f - s.cond[i]) > max[i] * 0.002f + 1e-4f) f = s.cond[i];
        }
        if (u8* ammo = At<u8*>(b, 0xD0); ammo && !in_use && s.armed()) std::copy_n(s.ammo, sizeof s.ammo, ammo);
    }
    // Whose order it is, as the table says. The game gives a piece its numbers when it is made or loaded, and enters it in a list for each.
    bool SetOrder(u8* m, u8* b, const Kind& k) {
        if (!kOrderNumbers) return true;
        if (At<u64>(b, 0x28) == k.mission && At<u64>(b, 0x30) == k.second) return true;
        {
            HoldSrw hold(m + 0x36738, HoldSrw::try_exclusive);
            if (!hold) return false;
            for (const auto& [at, list, key] : {std::tuple{0x28, 0x80, k.mission}, std::tuple{0x30, 0x90, k.second}}) {
                const bool had = Order(At<u64>(b, at)), has = Order(key);
                At<u64>(b, at) = key;
                i32& n = At<i32>(m, list);
                u8** all = At<u8**>(m, list + 8);
                if (has && !had) PushPointer(&n, b);
                else if (had && !has) n = static_cast<i32>(std::remove(all, all + n, b) - all);
            }
        }
        HoldSrw own(b + 0x128, HoldSrw::exclusive);
        At<u32>(b, 0xE8) = (At<u32>(b, 0xE8) & ~0x20000u) | (Order(k.mission) ? 0x20000u : 0);
        ++counters["rekeyed"];
        return true;
    }
    bool ConditionDiffers(const Entry& e, const State& a, const State& b) const {
        for (int i = 0; i < 3; ++i) if (std::abs(a.cond[i] - b.cond[i]) > e.max[i] * 0.01f + 1e-3f) return true;
        return std::memcmp(a.ammo, b.ammo, sizeof a.ammo) != 0;
    }

    // `cargo tell 1`: every change of place in the log.
    void Say(const char* what, u64 net, const Entry& e, const State& to, PlayerId by) const {
        if (!tell_) return;
        const State& w = e.want;
        Log("cargo: %s %llx (kind %x, local %llx) by %u: %s %u/%u/%llx/%u -> %s %u/%u/%llx/%u at %.1f %.1f %.1f, here %s", what, static_cast<unsigned long long>(net), e.kind.name,
            static_cast<unsigned long long>(e.local), by, kWhereNames[w.where], w.holder, w.ctype, static_cast<unsigned long long>(w.carrier), w.slot, kWhereNames[to.where], to.holder, to.ctype,
            static_cast<unsigned long long>(to.carrier), to.slot, to.pos[0], to.pos[1], to.pos[2], kWhereNames[e.have.where]);
    }

    // `cargo trail <id> [s]`: where the piece's body is in this game, frame by frame, to compare the games with.
    void Trail(u8* m) {
        if (now_ > trail_until_) return;
        const auto it = table_.find(trail_net_);
        u8* b = it != table_.end() && it->second.local ? Named(m, it->second.local, it->second.kind.name) : nullptr;
        TrailPoint p;
        p.ms = session::Ms();
        if (b) {
            bool limbo;
            p.where = Look(m, b, limbo).where;
            if (const u8* w = At<u8*>(b, 0xF8)) { p.body = true; std::copy_n(&At<double>(w - 0x20, 0xE8), 3, p.pos); std::copy_n(&At<float>(w - 0x20, 0x100), 9, p.rot); }
            else std::copy_n(&At<double>(b, 0x40), 3, p.pos);
        }
        trail_.push_back(p);
    }

    // ---- names
    void NoteCart(u64 net, u32 kind) {
        const u8* k = FindKind(nullptr, kind);
        if (k && At<u8>(k, 0x49) == 8) { cart_nets_.insert(net); carts_known_ = false; }
    }
    void Bind(u64 net, Entry& e, u64 id, u8* b) {
        if (e.local && e.local != id) Unbind(e);
        e.local = id;
        net_of_[id] = net;
        strays_.erase(id);
        NoteCart(net, e.kind.name);
        if (b) Limits(e, b);
    }
    static void Limits(Entry& e, u8* b) {
        u8* k = At<u8*>(b, 0x38);
        e.max[0] = static_cast<float>(At<u32>(k, 0x68));
        e.max[1] = static_cast<float>(At<u32>(k, 0x64));
        e.max[2] = static_cast<float>(At<u32>(k, 0x58));
    }
    void Unbind(Entry& e) {
        if (e.local) if (const auto it = net_of_.find(e.local); it != net_of_.end()) net_of_.erase(it);
        e.local = 0;
        e.have = {};
        e.created_ms = 0;
    }
    // The game does not check the index in an id, and some ids here come from another machine.
    static u8* Find(u8* m, u64 id) { return !IsMade(id) && static_cast<i32>(id >> 41 & 0x7FFF) < At<i32>(m, 0x30) ? FindBaggageById(m, &id) : nullptr; }
    u8* Named(u8* m, u64 id, u32 kind) const { u8* b = Find(m, id); return b && NameOf(b) == kind && !Excluded(b) ? b : nullptr; }
    // This game's record of a piece, looked up every time: pointers and slots are reused.
    u8* Resolve(u8* m, u64 net, Entry& e) {
        if (e.local) {
            if (u8* b = Named(m, e.local, e.kind.name)) { if (e.created_ms) { e.created_ms = 0; e.failed = 0; Limits(e, b); } return b; }
            if (e.created_ms && now_ - e.created_ms < 3000) return nullptr;
            if (e.created_ms) { ++counters["create_failed"]; ++e.failed; }
            Unbind(e);
        }
        const u64 id = e.kind.host_id;             // not the net id: the host may have made the piece again
        if (!id || net_of_.contains(id)) return nullptr;
        if (session::Guest() && Serial(id) >= g_saved_serial) return nullptr;   // not in the common save: here it is something else
        u8* b = Named(m, id, e.kind.name);
        if (b) Bind(net, e, id, b);
        return b;
    }
    void Want(u64 net, Entry& e) { e.applied = false; e.next_ms = 0; e.tries = 0; todo_.insert(net); }

    // ---- table to game. True: this game agrees with the table.
    bool Later(Entry& e, u64 ms) { e.next_ms = now_ + ms; return false; }
    bool Park(u8* m, Entry& e, u8* b) {
        u8* slot = ParkingSlot(m);
        if (!slot) return false;
        if (At<u8*>(b, 0x98) != slot) { Unload(m, b); SlotMoveBaggageHere(slot, b, 1); ++parked_; }
        if (At<u8*>(b, 0x98) != slot) { ++counters["park_failed"]; return false; }
        e.have = {};
        e.have.where = kParked;
        if (session::Host() && e.local && e.want.where != kGone) {       // a save may come before the next sweep
            const SavedPlace p = Beside(e.want, static_cast<int>(parked_ % 24));
            std::lock_guard l(g_mutex);
            g_parked.insert_or_assign(e.local, p);
        } else if (session::Host() && e.local) { std::lock_guard l(g_mutex); g_copies.insert(e.local); }     // a guest delivered it: no save holds it any more
        return true;
    }
    void Destroy(u8* m, Entry& e, u8* b) {
        Say("destroy", net_of_.contains(At<u64>(b, 0x18)) ? net_of_[At<u64>(b, 0x18)] : 0, e, e.want, session::Self());
        Unload(m, b);
        if (u8* slot = At<u8*>(b, 0x98)) SlotRemoveBaggage(slot, b, 1, 0);
        DeleteBaggage(m, b);
        Unbind(e);
        ++counters["deleted"];
    }
    bool CreateAt(u8* m, u64 net, Entry& e, const State& s) {
        if (creates_ <= 0) return Later(e, 0);
        if (e.failed >= 10) return Later(e, 60000);      // the game has made something else each time, and keeps it: no more of that
        for (auto& [id, st] : strays_) {           // an order's piece that this game's own mission script has made as well
            if (st.name != e.kind.name || net_of_.contains(id)) continue;
            if (!(Order(st.mission) && st.mission == e.kind.mission) && !(!st.limbo && !st.mine && s.where == kGround && Apart(st.area, st.pos, s.area, s.pos) < 2)) continue;
            const u64 twin = id;
            if (u8* b = Named(m, twin, e.kind.name)) { ++counters["adopted"]; Bind(net, e, twin, b); return Later(e, 0); }
        }
        u8* kind = FindKind(nullptr, e.kind.name);
        if (!kind || !PickModel(m, kind)) { ++counters["no_model"]; return Later(e, kind ? 1000 : 30000); }   // the host has it already; here it comes with the model
        --creates_;
        alignas(16) u8 p[0x100]{};
        CreateParamsCtor(p);
        At<u64>(p, 0) = e.kind.mission;
        At<u64>(p, 8) = e.kind.second;
        At<u32>(p, 0x10) = e.kind.name;
        At<Transform>(p, 0x18) = ToTransform(s);
        At<i16>(p, 0x58) = static_cast<i16>(s.area);
        if (s.where == kPlayer && s.holder != session::Self()) {   // never seen here: made where it is parked
            u8* slot = ParkingSlot(m);
            if (!slot) return Later(e, 1000);
            const SavedPlace at = Beside(s, static_cast<int>(parked_ % 24));
            At<Transform>(p, 0x18) = at.t;
            At<i16>(p, 0x58) = static_cast<i16>(at.area);
            At<u8*>(p, 0x60) = At<u8*>(slot, 8);
            At<u8>(p, 0x68) = kParkSlot;
        }
        u64 id = ~0ull;
        RequestCreateBaggage(m, &id, p);
        if (id == ~0ull || !id) { ++counters["create_refused"]; return Later(e, 2000); }
        Say("create", net, e, s, session::Self());
        Bind(net, e, id, nullptr);
        e.created_ms = now_;
        ++counters["created"];
        if (session::Host()) {
            e.kind.host_id = id;
            session::Put(MakeKey(kCargo, net), 1, e.kind);
            if (e.want.flags & kGearCopy) { std::lock_guard l(g_mutex); g_copies.insert(id); }   // a save may come before the next sweep
        }
        return Later(e, 50);
    }
    bool Apply(u8* m, u64 net, Entry& e) {
        u8* b = Resolve(m, net, e);
        if (!b && e.created_ms) return Later(e, 50);
        bool limbo = false;
        State is;
        if (b) {
            is = Look(m, b, limbo);
            if (limbo && Transient(is)) return Later(e, 500);
        }
        const State& w = e.want;
        const bool mine = w.where == kPlayer && w.holder == session::Self();
        if (b && !limbo && cargo::JustTaken(w, e.have, is)) {
            is.flags = w.flags;
            Mine(net, e, is);
            return true;
        }
        if (b && e.rekey) {
            if (!SetOrder(m, b, e.kind)) return Later(e, 50);
            e.rekey = false;
        }
        // Before all else: somebody may pull it at the same time, and then its place is not the table's business.
        if (b && is.where == kGround && w.where == kGround && ((is.open ^ w.open) & cargo::kTied) && Tie(m, b, w.open & cargo::kTied)) {
            is.open ^= cargo::kTied;
            e.have.open = static_cast<u8>((e.have.open & ~cargo::kTied) | (w.open & cargo::kTied));
        }
        if (const auto f = leds_.find(net); f != leds_.end()) {
            f->second.grounded |= w.where == kGround;
            if (w.where == kGround || (w.where == kPlayer && w.holder == f->second.from && !f->second.grounded)) return Launch(m, net, e, b, f->second);
            if (!mine && f->second.here && !f->second.way.Over(Shown(f->second))) return Later(e, 30);   // first to the end of its way: into the truck, into his hands
            Unlead(f->first);
        }
        if (w.where == kGone) {
            if (!b) { e.have = w; return true; }
            // The mission's own code may still ask for what was just delivered.
            if (w.reason == kDelivered && now_ - e.gone_ms < 10000) { if (!limbo && !delivered_.contains(e.local)) Park(m, e, b); return Later(e, 1000); }
            Destroy(m, e, b);
            e.have = w;
            return true;
        }
        // The host needs a record of what a guest's game made, or no save holds it while he carries it.
        if (w.where == kPlayer && !mine) return b ? Park(m, e, b) || Later(e, 1000) : session::Host() && !(w.flags & kGearCopy) ? CreateAt(m, net, e, w) : true;
        if (w.where == kCarrier) {
            u8* slot = SlotFor(m, w);
            if (!slot) {
                if (b && (!OnMyRide(m, b) || e.tries > 30)) Park(m, e, b);
                if (!e.tries++) ++counters["no_carrier"];
                return Later(e, 1000);
            }
            if (!b) return CreateAt(m, net, e, w);
            if (At<u8*>(b, 0x98) != slot) SlotMoveBaggageHere(slot, b, 1);
            if (At<u8*>(b, 0x98) != slot) {        // refused, and by now it is in no slot at all: not to lie about where it is not
                ++counters["load_failed"];
                Park(m, e, b);
                return Later(e, 500ull << std::min(e.tries++, 7u));
            }
        } else if (mine) {
            State at = w;
            std::copy_n(g_world.pos, 3, at.pos);
            at.area = g_world.area;
            if (!b) return CreateAt(m, net, e, at);
            if (is.where != kPlayer) {
                u8* slot = MySlot(m, w.slot);
                if (!slot || CanMoveOne(b, slot)) {
                    if (e.tries < (JustLoaded() ? 16u : 6u)) { ++e.tries; return Later(e, 500); }        // after a load the host's things are still in it for a moment
                    slot = MySlot(m, 1);
                }
                if (slot) SlotMoveBaggageHere(slot, b, 1);
                if (!slot || At<u8*>(b, 0x98) != slot) {
                    if (++e.tries < (JustLoaded() ? 24u : 10u)) return Later(e, 500);
                    if (u8* s = At<u8*>(b, 0x98)) SlotRemoveBaggage(s, b, 1, 0);     // no room: it lies at his feet, for everybody
                    at.where = kGround;
                    const Transform t = ToTransform(at);
                    SetBaggageTransform(b, &t, 1, 0);
                    ++counters["no_room"];
                    State lies = Look(m, b, limbo);
                    lies.flags = w.flags;
                    Mine(net, e, lies);
                    return true;
                }
            }
        } else {
            if (!b) return CreateAt(m, net, e, w);
            if (u8* s = At<u8*>(b, 0x98)) SlotRemoveBaggage(s, b, 1, 0);
            if (IsCart(b) && (w.open & cargo::kUnfolded)) Unfold(b);           // never folded here: one that lies loose unfolds by itself in every game
            if (is.where != kGround || Dist(is.pos, w.pos) > 0.15) { const Transform t = ToTransform(w); SetBaggageTransform(b, &t, 1, 0); ++counters["moved"]; }
            if (At<u16>(b, 0x80) != w.area) SetBaggageArea(b, static_cast<i16>(w.area));
            if ((w.open & cargo::kTied) && !Tie(m, b, true) && e.tries++ < 20) return Later(e, 500);     // it unfolds first, and is loaded
        }
        SetCondition(b, w, e.max, mine && is.where == kPlayer);
        if (session::Host()) { std::lock_guard l(g_mutex); g_parked.erase(e.local); }
        e.have = Look(m, b, limbo);
        names_.Keep(w, e.have);
        const bool open = session::Host() && w.where == kGround && (e.have.open & ~w.open & cargo::kUnfolded);     // called folded, and it is open again already
        if (open || (mine && e.have.where == kPlayer && e.have.slot != w.slot)) {                // it went where there was room: the others are told
            State lies = e.have;
            lies.flags = w.flags;
            Mine(net, e, lies);
        }
        return true;
    }

    // ---- pieces on their way: the game that moves one tells the way, the others' own physics are led along it
    static u8* BodyOf(u8* b) { u8* w = At<u8*>(b, 0xF8); return w ? w - 0x20 : nullptr; }
    static u8* MoverOf(u8* b) {
        u8* w = BodyOf(b);
        u8* mover = w ? At<u8*>(w, 0xC0) : nullptr;
        return mover && At<u8*>(At<u8*>(mover, 0), 0xC8) == SetVelocity.at ? mover : nullptr;
    }
    // Its neighbours in the mover's table: too much alike to be found by their code.
    static void Read(u8* mover, float* velocity, float* spin) {
        using Get = float* (*)(u8*, float*);
        At<Get>(At<u8*>(mover, 0), 0xD0)(mover, velocity);
        At<Get>(At<u8*>(mover, 0), 0xE0)(mover, spin);
    }
    static bool Stand(u8* b, double ms, Moment& m) {          // without its speeds: in a hand the piece has another mover
        const u8* e = BodyOf(b);
        if (!e) return false;
        const Transform& t = At<Transform>(e, 0xE8);
        m.ms = ms;
        std::copy_n(t.pos, 3, m.pos);
        std::copy_n(t.rot, 9, m.rot);
        return true;
    }
    static bool Sense(u8* b, double ms, Moment& m) {
        u8* mover = MoverOf(b);
        if (!mover || !Stand(b, ms, m)) return false;
        alignas(16) float v[4]{}, s[4]{};
        Read(mover, v, s);
        std::copy_n(v, 3, m.vel);
        std::copy_n(s, 3, m.spin);
        return true;
    }
    static bool Moving(u8* b) {
        if (const u8* cart = CartMoverOf(b)) return std::hypot(At<float>(cart, 0x450), At<float>(cart, 0x454), At<float>(cart, 0x458)) > 0.15f;
        Moment m;
        return Sense(b, 0, m) && std::hypot(m.vel[0], m.vel[1], m.vel[2]) > 0.15f;
    }
    // How far behind its mover a piece is shown: at first as far as his body, or it would not leave the hand when the arm lets go.
    double Shown(Led& f) {
        const double ms = session::Ms(), news = lags_[f.from].ms();
        for (const players::Drawn& d : players::Bodies()) if (d.id == f.from) return ms - f.behind.Step(ms, d.late, news);
        return ms - f.behind.Step(ms, news, news);
    }
    void Begin(u64 net, u8* b, Tale way) {
        const auto old = flights_.find(net);
        if ((old != flights_.end() && !old->second.over_ms) || flights_.size() >= 40 || !BodyOf(b)) return;
        if (old != flights_.end()) { session::Remove(old->second.key); flights_.erase(old); }
        Unlead(net);
        Flight& f = flights_[net];
        f.key = MakeKey(kCargoFlight, MadeId(session::Self(), ++flown_));
        f.way = std::move(way);
        f.began = now_;
        session::Create(f.key);
        ++counters["flights_out"];
    }
    void Fly(u8* m) {
        const double ms = session::Ms();
        // What this player has, frame by frame: the last swing of the arm belongs to the throw, and the others have to know at once.
        for (auto it = hands_.begin(); it != hands_.end();) {
            const u64 net = it->first;
            const auto t = table_.find(net);
            u8* b = t != table_.end() && t->second.local ? Named(m, t->second.local, t->second.kind.name) : nullptr;
            if (!b) { it = hands_.erase(it); continue; }
            u8* slot = At<u8*>(b, 0x98);
            Tale& way = it->second;
            if (slot && MyCarrier(m, At<u8*>(slot, 8))) {
                Moment at;
                if ((way.empty() || ms - way.last().ms > 28) && Stand(b, ms, at)) {
                    for (int i = 0; i < 3; ++i) { at.vel[i] = way.empty() ? 0 : static_cast<float>((at.pos[i] - way.last().pos[i]) * 1000 / (ms - way.last().ms)); at.spin[i] = 0; }
                    way.Add(at);
                }
                ++it;
                continue;
            }
            bool limbo;
            const State now = Look(m, b, limbo);
            const bool thrown = now.where == kGround && !limbo && t->second.applied;
            if (thrown) Begin(net, b, std::move(way));
            it = hands_.erase(it);
            if (!thrown || !flights_.contains(net)) Diff(m, net, t->second, b, now, limbo);
        }
        std::vector<u64> landed;
        const double pause = flights_.empty() ? 0 : Pause(flights_.size() + leds_.size(), std::max<std::size_t>(session::Players().size(), 2) - 1);
        for (auto it = flights_.begin(); it != flights_.end();) {
            Flight& f = it->second;
            if (f.over_ms) {                       // the others still play its last moments
                if (now_ - f.over_ms > 1500) { session::Remove(f.key); it = flights_.erase(it); } else ++it;
                continue;
            }
            const auto t = table_.find(it->first);
            u8* b = t != table_.end() && t->second.local ? Named(m, t->second.local, t->second.kind.name) : nullptr;
            Moment at;
            bool flies = b && !At<u8*>(b, 0x98);
            if (flies && !Sense(b, ms, at) && (flies = Stand(b, ms, at)) && !f.way.empty())       // the first moments out of the hand: no mover of its own yet
                for (int i = 0; i < 3; ++i) at.vel[i] = static_cast<float>((at.pos[i] - f.way.last().pos[i]) * 1000 / std::max(1.0, ms - f.way.last().ms));
            const bool towed = flies && Towed(m, b), still = flies && f.rest.Step(ms, at);       // a cart in tow is on its way until he lets go
            const bool over = !flies || (!towed && (still || now_ - f.began > 90000));
            const float speed = std::hypot(at.vel[0], at.vel[1], at.vel[2]);
            const double every = now_ - f.began > 3000 && speed < 1.5f ? 100 : 28;     // a whole load that drifts down a river
            if (!over && !f.way.empty() && ms - f.way.last().ms < every) { ++it; continue; }
            if (flies) {
                if (over) for (int i = 0; i < 3; ++i) at.vel[i] = at.spin[i] = 0;
                f.way.Add(at);
            }
            if (!over && !f.way.Due(ms, still ? std::max(pause, 1000.0) : pause)) { ++it; continue; }
            const FlightWire w = f.way.Tell(it->first, b ? At<u16>(b, 0x80) : g_world.area, ms, over);
            if (w.count) session::Set(f.key, 0, &w, w.size());
            if (over) { f.over_ms = now_; landed.push_back(it->first); }
            ++it;
        }
        for (const u64 net : landed) {
            const auto t = table_.find(net);
            u8* b = t != table_.end() && t->second.local ? Named(m, t->second.local, t->second.kind.name) : nullptr;
            bool limbo;
            if (b) { const State now = Look(m, b, limbo); Diff(m, net, t->second, b, now, limbo); }
        }
        // Caught or picked up here while it was still on its way: that is this player's doing, and nothing else moves it from now on.
        for (auto it = leds_.begin(); it != leds_.end();) {
            const u64 net = it->first;
            const auto t = it->second.here ? table_.find(net) : table_.end();
            ++it;
            u8* b = t != table_.end() && t->second.local ? Named(m, t->second.local, t->second.kind.name) : nullptr;
            if (!b || !At<u8*>(b, 0x98)) continue;
            Unlead(net);
            bool limbo;
            const State now = Look(m, b, limbo);
            Diff(m, net, t->second, b, now, limbo);
        }
    }
    void OnFlight(const session::Update& u) {
        if (MadeBy(u.key) == session::Self()) return;
        if (u.removed) { for (auto& [net, f] : leds_) if (f.key == u.key) f.way.ended = true; return; }
        FlightWire w;
        if (u.data.empty() || !FromBytes(u.data[0], w)) return;
        const double late = session::Ms() - w.ms;
        if (w.ended && late > 1500) return;        // over before this player came
        const auto old = leds_.find(w.net);
        if (old != leds_.end() && old->second.key != u.key) Unlead(w.net);
        if (const auto own = flights_.find(w.net); own != flights_.end()) {
            if (!own->second.over_ms) {            // this game moves it itself; the table decides whose word counts in the end
                const auto t = table_.find(w.net);
                u8* m = u.owner < session::Self() && cart_nets_.contains(w.net) && t != table_.end() ? Usable() : nullptr;
                u8* b = m && t->second.local ? Named(m, t->second.local, t->second.kind.name) : nullptr;
                if (!b || !Towed(m, b)) return;
                DisconnectCart();                  // two took hold of it in the same moment: the lower number has it
                ++counters["carts_let_go"];
            }
            session::Remove(own->second.key);
            flights_.erase(own);
        }
        Led& f = leds_[w.net];
        const bool first = f.way.empty();
        lags_[u.owner].Heard(late, first ? 66 : w.ms - f.way.last().ms);
        f.key = u.key;
        f.from = u.owner;
        f.heard_ms = now_;
        f.way.Add(w);
        if (const auto t = table_.find(w.net); first && t != table_.end() && !t->second.seq) Want(w.net, t->second);
    }
    // Out of the place where it was parked and onto its way, at the hand of the one who threw it.
    bool Launch(u8* m, u64 net, Entry& e, u8* b, Led& f) {
        Moment at;
        f.way.At(Shown(f), at);
        State s = e.want;
        s.where = kGround;
        s.area = f.way.area;
        std::copy_n(at.pos, 3, s.pos);
        for (int i = 0; i < 9; ++i) s.rot[i] = Unit(at.rot[i]);
        if (!b) return CreateAt(m, net, e, s);
        if (!f.here) {
            u8* slot = At<u8*>(b, 0x98);
            if (slot) SlotRemoveBaggage(slot, b, 1, 0);
            if (slot || Dist(&At<double>(b, 0x40), at.pos) > 1.5) { const Transform t = ToTransform(s); SetBaggageTransform(b, &t, 1, 0); }
            if (At<u16>(b, 0x80) != s.area) SetBaggageArea(b, static_cast<i16>(s.area));
            SetCondition(b, e.want, e.max);
            f.here = true;
            held_ms_ = 0;
            std::lock_guard l(g_mutex);
            g_led.insert(e.local);
            if (session::Host()) g_parked.erase(e.local);
            ++counters["flights_in"];
        }
        bool limbo;
        e.have = Look(m, b, limbo);
        return true;
    }
    // To its place on the way, in every frame and with its speeds. Speeds alone did not do: it hung on the thrower's double, whose hands it
    // leaves, and the game takes the body's place over into the entity only some frames after it came out of the slot.
    static void Put(u8* e, const Moment& to, float dt) {
        Transform t;
        std::copy_n(to.pos, 3, t.pos);
        std::copy_n(to.rot, 9, t.rot);
        SetEntity(e, &t);
        PropagateEntity(e);
        if (u8* mover = At<u8*>(e, 0xC0); mover && At<u8*>(At<u8*>(mover, 0), 0x148) == reinterpret_cast<u8*>(CartMoverUpdate.at)) { At<u8>(mover, 0x5D4) = 1; return; }   // it takes this place as its own
        u8* parts = At<u8*>(e, 0xC8);
        u8* part = parts ? At<u8*>(parts, 0x60) : nullptr;
        for (i32 i = 0, n = parts ? At<i32>(parts, 0x58) : 0; part && i < n; ++i, part += 0x140) {
            u8* body = At<u8>(part, 0x138) & 4 ? At<u8*>(part, 0xC0) : nullptr;
            if (!body || (At<i32>(body, 0x8C) && At<u8>(body, 0x90) != 1)) continue;       // as the game's own mover chooses
            constexpr float same[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            BodyBefore(to, At<u8>(part, 0x138) & 0x10 ? same : &At<float>(part, 0), dt, t.pos, t.rot);
            alignas(16) float v[4]{}, s[4]{};
            std::copy_n(to.vel, 3, v);
            std::copy_n(to.spin, 3, s);
            SetBody(body, &t, v, s);
            return;
        }
    }
    void LeadAll(u8* m, float dt) {
        std::vector<u64> done;
        for (auto& [net, f] : leds_) {
            const auto t = table_.find(net);
            u8* b = f.here && t != table_.end() && t->second.local ? Named(m, t->second.local, t->second.kind.name) : nullptr;
            if (!b) { if (f.here || now_ - f.heard_ms > 5000) done.push_back(net); continue; }
            if (At<u8*>(b, 0x98)) continue;
            if (!f.over_ms && now_ - f.let_go_ms > 500 && Towed(m, b)) { f.let_go_ms = now_; DisconnectCart(); ++counters["carts_let_go"]; }      // somebody else pulls it
            const double ms = Shown(f);
            if (!f.over_ms && (f.way.Over(ms) || now_ - f.heard_ms > 3000)) f.over_ms = now_;
            Moment to;
            if (!f.way.At(ms, to)) f.glide.Alone();
            else if (u8* e = BodyOf(b)) {
                f.glide.Step(&At<double>(e, 0xE8), dt, to);
                Put(e, to, dt);
            }
            if (f.over_ms && (f.glide.done() || now_ - f.over_ms > 1000 || t->second.want.where != kGround)) done.push_back(net);
        }
        for (const u64 net : done) {
            const auto t = table_.find(net);
            const bool here = leds_[net].here;
            Unlead(net);
            if (!here || t == table_.end()) continue;
            t->second.placed_ms = now_ > 7000 ? now_ - 7000 : 0;    // the host's own physics have a say again in 3 s
            if (!t->second.seq) Want(net, t->second);
        }
    }
    void Unlead(u64 net) {
        if (!leds_.erase(net)) return;
        held_ms_ = 0;
        std::lock_guard l(g_mutex);
        if (const auto t = table_.find(net); t != table_.end()) g_led.erase(t->second.local);
    }
    void Land() {                                  // another world, another session
        for (auto& [net, f] : flights_) session::Remove(f.key);
        flights_.clear();
        leds_.clear();
        hands_.clear();
        std::lock_guard l(g_mutex);
        g_led.clear();
    }

    // ---- game to table
    void Walk(u8* m) {
        const bool host = session::Host();
        const bool starts = cursor_ == 0;
        i32 n, end;
        {
            HoldSrw hold(m + 0x36738, HoldSrw::try_shared);
            if (!hold) return;
            n = At<i32>(m, 0x60);
            u8** list = At<u8**>(m, 0x68);
            end = std::min(n, cursor_ + std::max(64, n / 8 + 1));
            slice_.assign(list + std::min(cursor_, n), list + std::max(end, std::min(cursor_, n)));
        }
        if (starts) ++pass_;
        if (starts) LearnCommon(m);                // before the first look at what lies on them
        for (u8* b : slice_) {
            if (!b || Excluded(b)) continue;
            const u64 id = At<u64>(b, 0x18);
            bool limbo;
            const State now = Look(m, b, limbo);
            auto known = net_of_.find(id);
            if (known == net_of_.end() && (host || ready_)) {
                if (const auto t = table_.find(id); t != table_.end() && !t->second.local && !t->second.want.reason && Resolve(m, id, t->second) == b) known = net_of_.find(id);
            }
            if (known != net_of_.end()) {
                const auto t = table_.find(known->second);
                if (t == table_.end()) { net_of_.erase(known); continue; }
                if (t->second.kind.name != NameOf(b)) { Unbind(t->second); continue; }   // the id was given to something else: next time
                t->second.pass = pass_;
                if (!session::Up()) { Watch(m, t->second, now); continue; }
                if (now.where == kPlayer) hands_.try_emplace(t->first);
                if (host || ready_) Diff(m, t->first, t->second, b, now, limbo);
                continue;
            }
            if (!session::Up()) continue;
            if (host && !limbo && now.where <= kCarrier) Add(id, b, now);
            else if (!host && ready_ && now.where == kPlayer && !limbo) { if (!not_wanted_.contains(id) || now_ - not_wanted_[id] > 1500) Ask(id, b, now, 0); }
            else {
                Stray& s = strays_[id];
                s = {NameOf(b), pass_, At<u64>(b, 0x28), {}, now.where == kPlayer, limbo || now.where == kParked, now.where == kCarrier && Npc(now.ctype), now.slot, now.area, s.name == NameOf(b) ? s.first : now};
                std::copy_n(&At<double>(b, 0x40), 3, s.pos);
            }
        }
        cursor_ = end;
        if (cursor_ < n) return;
        cursor_ = 0;
        live_ = n;
        if (session::Up()) PassDone(m);
    }
    // The line is down. What changes beside this player is his doing, and told when the line stands again (Diff). He may be far away by then.
    void Watch(u8* m, Entry& e, const State& now) {
        if (e.by_hand || !e.applied || !PlaceDiffers(e.have, now, 0.5)) return;
        double at[3];
        PlaceNow(m, now.where == kPlayer || e.have.where == kGround ? e.have : now, at);
        e.by_hand = cargo::ByHand(e.have, now, Dist(at, g_world.pos) < 20);
    }
    static void Paint(Entry& e, u8* b) { const Guid look = ColourOf(b); e.kind.look[0] = look.a; e.kind.look[1] = look.b; }
    void Describe(Entry& e, u8* b) {
        e.kind.name = NameOf(b);
        e.kind.mission = At<u64>(b, 0x28);
        e.kind.second = At<u64>(b, 0x30);
        Paint(e, b);
        Limits(e, b);
    }
    // Host: a piece nobody has heard of.
    void Add(u64 id, u8* b, const State& now) {
        if (const u64 mission = At<u64>(b, 0x28); Order(mission)) {          // a guest's game made this piece of the order first
            for (auto& [net, t] : table_) {
                if (t.local || t.kind.mission != mission || t.kind.name != NameOf(b) || t.want.where == kGone) continue;
                Bind(net, t, id, b);
                t.kind.host_id = id;
                t.pass = pass_;
                ++counters["adopted"];
                Want(net, t);
                return;
            }
        }
        // The host went back to an older save and counts the same ids again: what still goes by that id is another piece.
        u64 net = id;
        if (const auto old = table_.find(id); old != table_.end() && old->second.want.where != kGone) net = MadeId(kHost, ++made_);
        Entry& e = table_[net];
        if (e.local) Unbind(e);
        e.fresh = false;
        Describe(e, b);
        e.kind.host_id = id;
        e.pass = pass_;
        Bind(net, e, id, b);
        Commit(net, e, now, kHost, true);
    }
    // Guest: a piece only this game knows, now in his hands. One of the common save keeps its id, so that the host finds his own.
    void Ask(u64 id, u8* b, const State& now, u8 flags) {
        const u64 mission = At<u64>(b, 0x28);
        if (!flags && Order(mission)) {
            for (auto& [net, e] : table_) {
                if (e.local || !e.listed || e.kind.mission != mission || e.kind.name != NameOf(b) || e.want.where == kGone) continue;
                Bind(net, e, id, b);
                e.pass = pass_;
                ++counters["adopted"];
                if (e.want.where == kPlayer) { Want(net, e); return; }
                e.have = e.want;
                e.applied = true;
                Propose(net, e, now, kOpSet);
                return;
            }
        }
        const u64 net = !flags && Serial(id) < g_saved_serial && !table_.contains(id) ? id : MadeId(session::Self(), ++made_);
        Entry& e = table_[net];
        Describe(e, b);
        e.kind.birth = kKnownAgain && IsMade(net) ? BirthMark(birth_salt_, loads_, id) : 0;
        e.pass = pass_;
        e.applied = true;
        e.want = now;
        e.want.flags = flags;
        Bind(net, e, id, b);
        Propose(net, e, e.want, kOpNew);
    }
    void Mine(u64 net, Entry& e, const State& now) { if (session::Host()) Commit(net, e, now, kHost, true); else Propose(net, e, now, kOpSet); }

    void Diff(u8* m, u64 net, Entry& e, u8* b, State now, bool limbo) {
        now.flags = e.want.flags;
        names_.Keep(e.want, now);
        if (e.fresh) {
            if (limbo) return;
            e.fresh = false;
            if (now.where == kParked) { Want(net, e); return; }
            if (PlaceDiffers(e.want, now, 0.05) || ConditionDiffers(e, e.want, now)) Commit(net, e, now, kHost, true);
            else { e.have = now; e.applied = true; todo_.erase(net); }
            return;
        }
        if (!e.applied || (e.seq && e.have.where == kPlayer && e.have.holder != session::Self())) return;   // on its way to somebody
        if (kOrderNumbers && session::Host() && !e.rekey && e.listed && (At<u64>(b, 0x28) != e.kind.mission || At<u64>(b, 0x30) != e.kind.second)) {   // an order ended, or a load brought another state of it
            e.kind.mission = At<u64>(b, 0x28);
            e.kind.second = At<u64>(b, 0x30);
            session::Put(MakeKey(kCargo, net), 1, e.kind);
        }
        if (now.where == kGround && leds_.contains(net)) {                 // somebody else moves it; whether it is tied, all may change
            if (!e.seq && ((now.open ^ e.have.open) & cargo::kTied)) Mine(net, e, now);
            return;
        }
        if (const auto f = flights_.find(net); f != flights_.end() && !f->second.over_ms && now.where == kGround) {
            if (e.have.where == kGround) {         // told when it lies; of a cart in tow now and then, for a save and for who joins
                e.touch_ms = now_;
                if (e.seq || !Towed(m, b) || (now.open == e.have.open && (now_ - e.soft_ms < 5000 || Dist(now.pos, e.have.pos) < 3))) return;
                e.soft_ms = now_;
                Mine(net, e, now);
                return;
            }
            if (now_ - f->second.began < 150) return;                      // its way goes first: at the others it leaves the hand with the arm, not with the table
        }
        if (now.where == kParked && e.have.where != kParked) return;       // the game uses that slot too
        if (now.where != kPlayer && delivered_.contains(e.local)) { now.where = kGone; now.reason = kDelivered; }   // wherever the terminal puts it
        else if (limbo) {
            if (!e.limbo_ms) e.limbo_ms = now_;
            if (now_ - e.limbo_ms < 3000 || Transient(now)) return;
        } else e.limbo_ms = 0;
        if (now.where == kGround && e.have.where == kGround && (Towed(m, b) || (now.open != e.have.open && Apart(now.area, now.pos, g_world.area, g_world.pos) < 20))) { e.touch_ms = now_; e.placed_ms = 0; }
        const bool cond = ConditionDiffers(e, e.have, now);
        if (!PlaceDiffers(e.have, now, 0.1)) {
            e.by_hand = false;
            if (e.have.where == kParked) return;
            const bool told_here = now.where == kCarrier && names_.Mine(now.carrier, now.ctype);   // the others find his truck by its place
            const bool turned = now.where == kCarrier && now.driver != e.have.driver && (session::Host() || told_here);
            const bool shifted = turned || (now.where == kPlayer ? now.order != e.have.order || (still_ && Dist(now.pos, e.have.pos) > 0.15)
                                                      : now.where == kCarrier && now_ - e.soft_ms > 5000 && Apart(now.area, now.pos, e.have.area, e.have.pos) > (Npc(now.ctype) ? 100 : 3));   // porters walk all day
            if ((!cond && !shifted) || (!turned && now_ - e.soft_ms < 2000)) return;
            e.soft_ms = now_;
            if (session::Host() || now.where == kPlayer || told_here || now_ - e.touch_ms < 10000) { if (!still_ && now.where == kPlayer) std::copy_n(e.have.pos, 3, now.pos); Mine(net, e, now); }
            else if (cond) SetCondition(b, e.want, e.max);
            return;
        }
        if (e.have.where == kParked) {             // a script or the game's own upkeep took it out: it is still in somebody's hands
            if (now.where == kGone) { Unbind(e); return; }
            Repair(net, e);
            return;
        }
        if (session::Host()) {
            // It still rolls in the game of the guest who put it down, and he tells where: two games' physics would fight over it.
            if (now.where == kGround && e.have.where == kGround && now.area == e.have.area && now_ - e.placed_ms < 10000) return;
            if (now.where == kGround && e.have.where == kGround && Moving(b)) Begin(net, b, {});       // pushed, or it slides
            if (const auto f = flights_.find(net); f != flights_.end() && !f->second.over_ms && e.have.where == kGround) return;
            Commit(net, e, now, kHost, true);
            return;
        }
        double at[3];
        const State& stood = now.where == kPlayer || now.where == kGone || e.have.where == kGround ? e.have : now;
        PlaceNow(m, stood, at);
        const bool near_me = Apart(stood.area, at, g_world.area, g_world.pos) < 20;
        const bool enemy = NpcLoad(now) || (now.where == kGone && NpcLoad(e.have));
        bool mine = now.where == kPlayer || e.have.where == kPlayer || now.reason == kDelivered || e.by_hand;
        if (!mine && now.where == kGround && e.have.where == kGround) {
            if (now_ - e.touch_ms > 10000) { if (Dist(now.pos, e.want.pos) > 1 || now.area != e.want.area) Repair(net, e); return; }
            if (Moving(b)) Begin(net, b, {});
            if (const auto f = flights_.find(net); (f != flights_.end() && !f->second.over_ms) || now_ - e.sent_ms < 200) return;
            mine = true;
        }
        if (mine || (near_me && !enemy)) {
            if (now.where == kGround && e.have.where != kGround) e.touch_ms = now_;
            Propose(net, e, now, kOpSet);
        } else Repair(net, e);
    }
    // This game moved a piece on its own account. Something that keeps doing so is not fought every frame.
    void Repair(u64 net, Entry& e) {
        if (now_ - e.fight_ms > 60000) { e.fight_ms = now_; e.fights = 0; }
        Want(net, e);
        if (++e.fights > 5) e.next_ms = now_ + 10000;
        ++fights_;
    }

    void PassDone(u8* m) {
        for (auto it = strays_.begin(); it != strays_.end();) it = it->second.pass == pass_ ? std::next(it) : strays_.erase(it);
        if (session::Guest() && !ready_) { BecomeReady(m); return; }
        // Pieces that were here and are not any more.
        struct Lost { u64 net, id; State had; };
        std::vector<Lost> gone;
        for (auto& [net, e] : table_) {
            if (e.pass == pass_ || e.seq || e.want.where == kGone || (!e.applied && !e.fresh)) continue;
            const bool elsewhere = e.want.where == kPlayer && e.want.holder != session::Self();
            if (elsewhere && !e.local) continue;
            const Lost l{net, e.local, e.have};
            if (Resolve(m, net, e)) { e.pass = pass_; continue; }
            if (!e.created_ms && !elsewhere) gone.push_back(l);            // others' things need no record here
        }
        const bool mass = !fresh_pass_ && gone.size() > 40 && gone.size() * 3 > table_.size();
        if (mass) { counters["mass_vanish"] = static_cast<i64>(gone.size()); if (session::Host()) gone.clear(); }
        for (const Lost& l : gone) {
            Entry& e = table_[l.net];
            State now = e.want;
            now.where = kGone;
            now.reason = l.id && delivered_.contains(l.id) ? kDelivered : kVanished;
            e.fresh = false;
            if (session::Host()) Commit(l.net, e, now, kHost, true);
            else {
                double at[3];
                PlaceNow(m, l.had, at);
                const bool by_me = l.had.where == kPlayer || (l.had.where != kAbsent && l.had.where != kParked && !NpcLoad(l.had) && !NpcLoad(e.want) && Apart(l.had.area, at, g_world.area, g_world.pos) < 20);
                if (now.reason == kDelivered || (!mass && by_me)) Propose(l.net, e, now, kOpSet);
                else Repair(l.net, e);
            }
        }
        fresh_pass_ = false;
        for (auto it = delivered_.begin(); it != delivered_.end();) it = now_ - it->second > 60000 ? delivered_.erase(it) : std::next(it);
        if (session::Host()) { host_ready_ = true; return; }
        // The save's pieces that the host no longer has.
        if (now_ - ready_ms_ < 5000) return;
        std::vector<u64> old;
        for (auto& [id, s] : strays_) if (!s.limbo && Serial(id) < g_saved_serial) old.push_back(id);
        if (old.size() > 40 && static_cast<i64>(old.size()) * 4 > live_) {
            counters["not_the_hosts_world"] = static_cast<i64>(old.size());
            return;                                                          // too many to be true: rather too much cargo than none
        }
        // A porter that appears gets a load of his own in every game; it would fill the slots the host's pieces belong in.
        for (auto& [id, s] : strays_) if (s.npc && !s.limbo && Serial(id) >= g_saved_serial) old.push_back(id);
        if (old.size() > 8) old.resize(8);
        for (u64 id : old) {
            u8* b = Find(m, id);
            if (!b || Excluded(b)) continue;
            Entry e;
            Destroy(m, e, b);
            strays_.erase(id);
        }
    }
    // Guest: the table is complete and the own world was looked through once. From here on the table rules.
    void BecomeReady(u8* m) {
        if (!complete_) return;
        std::vector<u64> gear;
        bool stands = false;                       // his copies are in the table: still, or given back to him by the host
        for (auto& [net, e] : table_) stands |= CopyStands(e.want, e.listed, net, session::Self());
        // His place was given up while the line was down: the copies of the equipment ended in the table, but he still wears them.
        if (!stands) for (auto it = table_.begin(); it != table_.end();) {
            Entry& e = it->second;
            u8* b = e.local && CopyEnded(e.want, e.listed, e.removed_ms != 0) ? Named(m, e.local, e.kind.name) : nullptr;
            bool limbo;
            if (!b || Look(m, b, limbo).where != kPlayer) { ++it; continue; }
            gear.push_back(e.local);
            Unbind(e);
            if (e.listed) { ++it; continue; }
            todo_.erase(it->first);
            pending_.erase(it->first);
            it = table_.erase(it);
        }
        // What the host wears came with his world and is on this player as well. Where it is of the same kind as his own, it becomes that:
        // so it is there at once, and nothing has to be made.
        if (stands) for (auto& [net, e] : table_) {
            if (!CopyStands(e.want, e.listed, net, session::Self()) || e.want.where != kPlayer || e.want.holder != session::Self() || e.local) continue;
            const auto s = std::find_if(strays_.begin(), strays_.end(), [&](const auto& x) { return x.second.mine && x.second.slot == e.want.slot && x.second.name == e.kind.name && !net_of_.contains(x.first); });
            const u64 id = s == strays_.end() ? 0 : s->first;
            if (u8* b = id ? Named(m, id, e.kind.name) : nullptr) { Bind(net, e, id, b); ++counters["gear_known"]; }
        }
        stands |= !gear.empty();
        ready_ = true;
        ready_ms_ = now_;
        // The first time in this session: the loaded player is the host's; keep copies of his equipment.
        if (!stands) for (auto& [id, s] : strays_) if (s.mine && ((s.slot >= 10 && s.slot <= 20) || s.slot == 25 || s.slot == 26)) gear.push_back(id);
        for (u64 id : gear) {
            u8* b = Find(m, id);
            bool limbo;
            if (b && !Excluded(b)) { const State now = Look(m, b, limbo); Ask(id, b, now, kGearCopy); ++counters["gear_copies"]; }
        }
        // What he made just before the line broke is in the table under his old number, if he has another one now: it is that piece, not a new one.
        std::unordered_map<u32, u64> births;
        for (auto& [id, s] : strays_) if (Serial(id) >= g_saved_serial) births[BirthMark(birth_salt_, loads_, id)] = id;
        // What he did meanwhile is his, as long as the table has not moved the piece: then the next look finds the difference and tells it.
        for (auto& [net, e] : table_) {
            if (const auto own = e.kind.birth && e.listed && !e.local ? births.find(e.kind.birth) : births.end(); own != births.end()) {
                if (u8* b = Named(m, own->second, e.kind.name)) {
                    Bind(net, e, own->second, b);
                    if (e.want.where == kGround || e.want.where == kCarrier) { e.have = e.want; e.applied = e.by_hand = true; }
                    ++counters["known_again"];
                }
            }
            if (e.unheard && e.listed && e.local && cargo::StillStands(e.want, e.was)) { e.have = e.want; e.applied = e.by_hand = true; }
            e.unheard = false;
            const auto s = strays_.find(net);      // picked up before this game was ready to tell
            u8* b = !e.local && e.listed && s != strays_.end() && s->second.mine ? Named(m, net, e.kind.name) : nullptr;
            bool limbo;
            if (b && cargo::JustTaken(e.want, s->second.first, Look(m, b, limbo))) {
                Bind(net, e, net, b);
                e.have = e.want;
                e.applied = e.by_hand = true;
                ++counters["taken_early"];
            }
            if (!e.seq && !(e.applied && Agrees(e) && !(kOrderNumbers && e.rekey))) Want(net, e);
        }
        Note(Fmt("%zu pieces shared", table_.size()));
    }

    // ---- the host's decisions
    void Publish(u64 net, const Entry& e) {
        const ObjKey k = MakeKey(kCargo, net);
        session::Create(k, kHost);
        session::Put(k, 1, e.kind);
        if (e.want.armed()) session::Set(k, 2, e.want.ammo, sizeof e.want.ammo);
        session::Set(k, 0, &e.want, cargo::kPlainState);
    }
    void Commit(u64 net, Entry& e, State st, PlayerId by, bool local) {
        const bool first = !e.listed, place = first || PlaceDiffers(e.want, st, 0.1);
        const bool was_gone = !first && e.want.where == kGone;
        if (place) Say("commit", net, e, st, by);
        st.rev = e.want.rev + 1;
        if (first || (place && Moved(e.want, st, e.place_pos))) { e.place_rev = st.rev; e.place_by = by; std::copy_n(st.pos, 3, e.place_pos); }
        if (st.where == kGone && !was_gone) {
            e.gone_ms = now_;
            if (st.reason == kDelivered) {
                Count(e.kind.mission, 1);
                ++counters["delivered"];
                if (e.kind.host_id) counted_[e.kind.host_id] = e.kind.mission;
            }
        } else if (st.where != kGone && (first || was_gone)) Uncount(e.kind.host_id);
        if (!local) e.fresh = false;               // decided since the load: the loaded world no longer has a say
        if (place) e.placed_ms = st.where == kGround && by != kHost ? now_ : 0;
        e.want = st;
        e.listed = true;
        ++commits_;
        Publish(net, e);
        if (local && !(st.where == kGone && e.local)) { e.have = st; e.applied = true; todo_.erase(net); }
        else Want(net, e);
    }
    void OnEvent(PlayerId from, Reader& r) {
        now_ = NowMs();
        const Bytes b = [&] { const std::size_t n = r.left(); const u8* p = r.Take(n); return p ? Bytes(p, p + n) : Bytes{}; }();
        if (b.empty()) return;
        if (session::Guest()) {
            if (from != kHost || b.size() != sizeof(Answer) || b[0] != kOpAnswer) return;
            Answer a;
            std::memcpy(&a, b.data(), sizeof a);
            const auto it = table_.find(a.net);
            if (it == table_.end() || it->second.seq != a.seq) return;       // an answer to an older question
            it->second.answered = true;
            it->second.accepted = a.ok;
            it->second.ans_rev = a.rev;                                      // refused: wait as well for the state that was the reason
            if (!a.ok) { ++counters["refused"]; it->second.fights = 0; it->second.rekey = true; it->second.have.where = kAbsent; it->second.applied = false; }
            return;
        }
        if (b.size() != sizeof(Op) || from == session::Self()) return;
        Op op;
        std::memcpy(&op, b.data(), sizeof op);
        const bool ok = Decide(from, op);
        ++counters[ok ? "accepted" : "rejected"];
        Answer a;
        a.seq = op.seq;
        a.net = op.net;
        a.ok = ok;
        if (const auto it = table_.find(op.net); it != table_.end()) a.rev = it->second.want.rev;
        const u8* p = reinterpret_cast<const u8*>(&a);
        session::Send(from, kEvCargo, Bytes(p, p + sizeof a));
    }
    bool Decide(PlayerId from, const Op& op) {
        State st = op.st;
        if ((op.op != kOpNew && op.op != kOpSet) || !op.net || op.net >> 56 || st.where > kGone || !Finite(st)) return false;
        auto it = table_.find(op.net);
        if (st.where == kPlayer && st.holder != from) {                      // handing over: only what he has, only to somebody who is here
            const auto all = session::Players();
            if (it == table_.end() || it->second.want.where != kPlayer || it->second.want.holder != from || std::find(all.begin(), all.end(), st.holder) == all.end()) return false;
        }
        if (it == table_.end()) {
            if (op.op != kOpNew || !op.kind.name || st.where == kGone || (IsMade(op.net) && MadeBy(op.net) != from)) return false;
            // Whatever it is, it is made here and is in the save then. When he comes he tells of all he has, later of a piece now and then.
            if (!new_from_.try_emplace(from, 1500, 2).first->second.Take(static_cast<double>(now_))) { ++counters["too_many_new"]; return false; }
            // Two games made the same piece of one order: the first is it. The other finds it by its key (Ask) and lets go of his own.
            if (Order(op.kind.mission) && !(st.flags & kGearCopy))
                for (auto& [net, t] : table_) if (t.kind.mission == op.kind.mission && t.kind.name == op.kind.name && t.want.where != kGone) return false;
            Entry& e = table_[op.net];
            e.kind = op.kind;
            e.kind.host_id = IsMade(op.net) ? 0 : op.net;
            for (auto& [id, t] : strays_) {        // the same piece of the same order, still on this game's shelf
                if (!IsMade(op.net) || st.flags & kGearCopy || !Order(t.mission) || t.mission != op.kind.mission || t.name != op.kind.name || net_of_.contains(id)) continue;
                e.kind.host_id = id;
                ++counters["adopted"];
                break;
            }
            Commit(op.net, e, st, from, false);
            return true;
        }
        Entry& e = it->second;
        if (e.want.where == kGone) return st.where == kGone;
        if (e.want.where == kPlayer && e.want.holder != from) return false;  // somebody has it
        if (e.place_rev > op.base && e.place_by != from) return false;       // he took it from where it no longer was
        if (op.kind.name != e.kind.name) return false;
        if (st.where == kGone && st.reason != kDelivered && NpcLoad(e.want)) return false;   // his own porter threw it out
        st.flags = e.want.flags;
        if (Order(op.kind.mission)) {              // lost cargo gets its order when it is picked up
            e.rekey |= e.kind.mission != op.kind.mission || e.kind.second != op.kind.second;
            e.kind.mission = op.kind.mission;
            e.kind.second = op.kind.second;
            std::copy_n(op.kind.look, 2, e.kind.look);
        }
        Commit(op.net, e, st, from, false);
        return true;
    }

    // ---- the guest's questions
    void Propose(u64 net, Entry& e, const State& now, u8 kind) {
        const Kind had = e.kind;
        if (e.local) if (u8* m = Manager()) if (u8* b = Find(m, e.local); b && NameOf(b) == e.kind.name) { e.kind.mission = At<u64>(b, 0x28); e.kind.second = At<u64>(b, 0x30); Paint(e, b); }
        Say("ask", net, e, now, session::Self());
        Op op;
        op.op = kind;
        op.seq = ++seq_;
        op.net = net;
        op.base = e.want.rev;
        op.st = now;
        op.kind = e.kind;
        if (e.listed) e.kind = had;                // the table's until the host says so: a refusal brings no news that would put it right
        const u8* p = reinterpret_cast<const u8*>(&op);
        session::Send(kHost, kEvCargo, Bytes(p, p + sizeof op));
        e.seq = op.seq;
        e.answered = e.accepted = false;
        e.ans_rev = 0;
        e.sent_ms = now_;
        e.was = e.want;
        e.by_hand = false;
        e.have = now;
        pending_.insert(net);
        ++sent_;
    }
    void Settle(u64 net, Entry& e) {
        if (!e.listed && !e.removed_ms) {          // new to the host
            if (!e.answered) { Propose(net, e, State(e.have), kOpNew); return; }
            if (e.accepted && ++e.tries < 6) { e.sent_ms = now_; return; }   // the host has it: its object is still on the way
            pending_.erase(net);
            if (e.local) not_wanted_[e.local] = now_;
            Unbind(e);
            todo_.erase(net);
            table_.erase(net);
            return;
        }
        pending_.erase(net);
        e.seq = e.tries = 0;
        if (Agrees(e)) e.applied = true;
        else Want(net, e);
    }
    bool Agrees(const Entry& e) const {
        if (e.want.where == kGone) return !e.local;
        if (e.want.where == kPlayer && e.want.holder != session::Self()) return e.have.where == kParked || (!e.local && !session::Host());
        return e.local && !PlaceDiffers(e.want, e.have, 0.1) && (e.want.where == kPlayer || !ConditionDiffers(e, e.want, e.have));
    }
    void OnUpdate(const session::Update& u) {
        const u64 net = u.id();
        if (u.removed) {
            const auto it = table_.find(net);
            if (it != table_.end() && it->second.listed) { it->second.listed = false; it->second.removed_ms = now_ ? now_ : 1; }
            return;
        }
        // A new object can come in two parts; the half that is here means nothing yet.
        if (u.data.size() != 3 || u.data[0].size() != cargo::kPlainState || u.data[1].size() != sizeof(Kind)) return;
        State st;
        Kind k;
        std::memcpy(&st, u.data[0].data(), cargo::kPlainState);
        if (!cargo::Mend(st)) { ++counters["bad_state"]; return; }
        Entry& e = table_[net];
        if (u.data[2].size() == sizeof st.ammo) std::copy_n(u.data[2].data(), sizeof st.ammo, st.ammo);
        std::memcpy(&k, u.data[1].data(), sizeof k);
        if (e.kind.name && e.kind.name != k.name) Unbind(e);
        e.rekey |= e.kind.mission != k.mission || e.kind.second != k.second;
        if (st.where == kGone && e.want.where != kGone) e.gone_ms = now_;
        if (e.kind.name != k.name) NoteCart(net, k.name);        // before what lies on it is looked for
        e.want = st;
        e.kind = k;
        e.listed = true;
        e.removed_ms = 0;
        if (e.seq || !ready_) return;              // the answer is on its way, or BecomeReady looks at it
        if (e.applied && Agrees(e) && !(kOrderNumbers && e.rekey)) return;
        Want(net, e);
    }

    // ---- once a second, on the host also while its world loads
    void Sweep() {
        if (session::Host()) SweepHost(); else SweepGuest();
        counters["objects"] = static_cast<i64>(table_.size());
        counters["bound"] = static_cast<i64>(net_of_.size());
        counters["waiting"] = static_cast<i64>(todo_.size());
        counters["pending"] = static_cast<i64>(pending_.size());
        counters["strays"] = static_cast<i64>(strays_.size());
        counters["applied"] = applied_;
        counters["commits"] = commits_;
        counters["asked"] = sent_;
        counters["parked"] = parked_;
        counters["fights"] = fights_;
        counters["loads"] = loads_;
        counters["passes"] = pass_;
        counters["lost_updates_skipped"] = static_cast<i64>(g_lost_skipped.load());
        counters["mined_skipped"] = static_cast<i64>(g_mined_skipped.load());
        counters["saved_as_loose"] = static_cast<i64>(g_saved_as_loose.load());
        counters["copies_not_saved"] = static_cast<i64>(g_not_saved.load());
        counters["game_model_waits"] = static_cast<i64>(g_model_waits.load());
        counters["game_model_never"] = static_cast<i64>(g_model_never.load());
        counters["game_carrier_gone"] = static_cast<i64>(g_carrier_gone.load());
        if (session::Guest() && Acting() && !loads_) Note("no load was seen: waiting for one");
    }
    void SweepHost() {
        const std::vector<PlayerId> here = session::Players();
        for (PlayerId p : here) {
            session::Update u;
            if (!session::Get(MakeKey(kPresence, MadeId(p, 0)), u) || u.data.empty() || u.data[0].size() != sizeof(PresenceWire)) continue;
            PresenceWire w;
            std::memcpy(&w, u.data[0].data(), sizeof w);
            // What he had is laid down there when he leaves, and is in the save.
            if (w.flags & 1 && std::all_of(w.pos, w.pos + 3, [](double v) { return std::fabs(v) < 1e5; })) last_at_[p] = w;
        }
        for (auto it = last_at_.begin(); it != last_at_.end();) { const PlayerId p = (it++)->first; if (std::find(here.begin(), here.end(), p) == here.end()) Drop(p); }
        std::vector<PlayerId> lost;
        const auto absent = [&](PlayerId p) { if (std::find(here.begin(), here.end(), p) == here.end() && std::find(lost.begin(), lost.end(), p) == lost.end()) lost.push_back(p); };
        for (auto& [net, e] : table_) {
            if (e.want.where == kPlayer && !cargo::Stowed(e.want)) absent(e.want.holder);
            if (EndsWithPlayer(e.want, net, MadeBy(net))) absent(MadeBy(net));
        }
        for (PlayerId p : lost) Drop(p);
        Belongings(here);
        std::vector<u64> done;
        std::unordered_map<u64, SavedPlace> places;
        std::unordered_set<u64> copies;
        for (auto& [net, e] : table_) {
            if (e.local && ((e.want.flags & kGearCopy) || (e.want.where == kGone && e.have.where == kParked))) copies.insert(e.local);
            if (e.want.where == kGone) { if (now_ - e.gone_ms > 30000 && (!e.local || now_ - e.gone_ms > 120000)) done.push_back(net); continue; }
            const bool held = e.want.where == kPlayer && e.want.holder != session::Self();
            if ((held || e.have.where == kParked) && e.local) places[e.local] = Beside(e.want, static_cast<int>(places.size() % 24));
        }
        for (u64 net : done) {
            Unbind(table_[net]);
            session::Remove(MakeKey(kCargo, net));
            todo_.erase(net);
            table_.erase(net);
        }
        { std::lock_guard l(g_mutex); g_parked.swap(places); g_copies.swap(copies); }
        Head h;
        h.count = static_cast<u32>(table_.size());
        h.ready = host_ready_ && returning_.empty();      // a guest does not begin before his things are in the table
        if (h.count != told_.count || h.ready != told_.ready) {
            const ObjKey k = MakeKey(kCargoHead, 0);
            session::Create(k, kHost);
            if (session::Put(k, 0, h)) told_ = h;
        }
    }
    // Host: what a guest carries and wears is written down while he is here, and is his again when he comes back. Until then it lies where he was
    // last seen, in the save too, so nothing is there twice.
    static u64 OwnerOf(PlayerId who) { const std::string name = session::Name(who); return Hash(name.data(), name.size()); }
    struct Written { u64 mark = 0, ms = 0, owner = 0; std::unordered_set<u64> nets{}; cargo::OwnedHead head{}; std::vector<Owned> all{}; };
    static std::wstring OwnedName(u64 campaign) { return L"belongings-" + std::to_wstring(campaign) + L"-"; }       // the friend may be in more than one
    static std::filesystem::path OwnedFile(u64 campaign, u64 owner) { return std::filesystem::path(Dir()) / L"saves" / (OwnedName(campaign) + std::to_wstring(owner) + L".st2"); }
    static cargo::LeftAt AtOf(const SavedPlace& p) { cargo::LeftAt at{{p.t.pos[0], p.t.pos[1], p.t.pos[2]}, p.area, 1}; return at; }
    // His things are put away until he is back, instead of lying in everybody's way. Only what is in his file, or nobody would know whose it is, and nothing
    // of an order: the others may want to finish that. In a save they lie on the ground all the same, so that none is lost with the file.
    void PutAway(u64 net, Entry& e, u64 owner, const double (&pos)[3], u16 area) {
        Commit(net, e, cargo::Stow(e.want, pos, area), kHost, false);
        stowed_[net] = owner;
        ++counters["stowed"];
    }
    // He is back and has what was his. What is left is not in his file any more: it lies where it would have.
    void Release(u64 owner) {
        for (auto it = stowed_.begin(); it != stowed_.end();) {
            if (it->second != owner) { ++it; continue; }
            if (const auto t = table_.find(it->first); t != table_.end() && cargo::Stowed(t->second.want)) Commit(t->first, t->second, cargo::LaidOut(t->second.want), kHost, false);
            it = stowed_.erase(it);
        }
    }
    // The table ends here, and with it who knows of them.
    void LayOut(u8* m) {
        u8* slot = ParkingSlot(m);
        for (const auto& [net, owner] : stowed_) {
            const auto t = table_.find(net);
            u8* b = t != table_.end() && cargo::Stowed(t->second.want) && t->second.local ? Named(m, t->second.local, t->second.kind.name) : nullptr;
            if (!b || !slot || At<u8*>(b, 0x98) != slot) continue;
            SlotRemoveBaggage(slot, b, 1, 0);
            const Transform at = ToTransform(t->second.want);
            SetBaggageTransform(b, &at, 1, 0);
            SetBaggageArea(b, static_cast<i16>(t->second.want.area));
        }
    }
    // After a load: the heap of everybody who is not here is put away again.
    void Tidy() {
        const u64 campaign = stow_ ? transfer::HostCampaign() : 0;
        tidied_ = campaign || !stow_;                // not known yet: the next time
        if (!campaign) return;
        std::error_code err;
        for (const auto& f : std::filesystem::directory_iterator(std::filesystem::path(Dir()) / L"saves", err)) {
            const std::wstring file = f.path().filename().wstring(), head = OwnedName(campaign);
            if (!file.starts_with(head) || f.path().extension() != L".st2") continue;
            const u64 owner = std::wcstoull(file.c_str() + head.size(), nullptr, 10);
            if (!owner || std::any_of(settled_.begin(), settled_.end(), [&](const auto& x) { return x.second.owner == owner; })) continue;
            std::ifstream in(f.path(), std::ios::binary);
            const Bytes b((std::istreambuf_iterator<char>(in)), {});
            cargo::OwnedHead h;
            const auto all = cargo::UnpackOwned(b, h);
            if (!all || h.campaign != campaign) continue;
            std::vector<u64> nets;
            std::vector<State> lie;
            for (const Owned& o : *all) {
                const auto [net, e] = EntryOf(o);
                if (!e || !e->listed || e->want.where != kGround || e->want.open || (o.st.flags & kGearCopy) || cargo::OfAnOrder(o.kind) || cargo::OfAnOrder(e->kind)) continue;
                if (cargo::HowBack(o, &e->want, h.life == Life(), g_saved_serial) != cargo::Back::take || std::find(nets.begin(), nets.end(), net) != nets.end()) continue;
                nets.push_back(net);
                lie.push_back(e->want);
            }
            const auto heap = cargo::Heap(lie, h.at);
            int n = 0;
            for (std::size_t i = 0; i < nets.size(); ++i) if (heap[i]) { PutAway(nets[i], table_[nets[i]], owner, lie[i].pos, lie[i].area); ++n; }
            if (n) Log("cargo: %d things of a friend who is not here are put away", n);
        }
    }
    std::pair<u64, Entry*> EntryOf(const Owned& o) {
        for (const u64 id : {o.net, o.kind.host_id}) if (const auto it = id ? table_.find(id) : table_.end(); it != table_.end() && it->second.kind.name == o.kind.name) return {it->first, &it->second};
        return {0, nullptr};
    }
    u64 Life() const { return Hash(&loads_, sizeof loads_, birth_salt_); }
    void Belongings(const std::vector<PlayerId>& here) {
        if (!kKeepBelongings || !host_ready_ || !g_world.in || !Acting()) return;
        for (auto it = returning_.begin(); it != returning_.end();) {
            const PlayerId p = *it;
            if (std::find(here.begin(), here.end(), p) == here.end()) { it = returning_.erase(it); continue; }
            it = returning_.erase(it);
            // The file goes by the name. Of two with the same one the first has it, and nothing is kept of the second.
            if (std::any_of(settled_.begin(), settled_.end(), [&](const auto& x) { return session::Name(x.first) == session::Name(p); })) {
                Log("cargo: two players are called %s: what the second one carries is not kept", session::Name(p).c_str());
                continue;
            }
            Written& his = settled_[p] = {.owner = OwnerOf(p)};
            GiveBack(p, his);
            Release(OwnerOf(p));
        }
        if (!tidied_) Tidy();
        for (auto it = settled_.begin(); it != settled_.end();) it = std::find(here.begin(), here.end(), it->first) == here.end() ? settled_.erase(it) : std::next(it);
        const u64 campaign = transfer::HostCampaign();
        if (!campaign) return;                       // not known yet: the next time
        std::unordered_map<u64, SavedPlace> laid;
        { std::lock_guard l(g_mutex); laid.swap(g_laid); }
        for (auto& [p, last] : settled_) {
            std::vector<Owned> all;
            for (const auto& [net, e] : table_) {
                if (!e.listed || e.want.where != kPlayer || e.want.holder != p || all.size() >= cargo::kMostOwned) continue;
                all.push_back({net, e.want, e.kind});
                // There was a save: until the next one they lie there, wherever he goes.
                if (const auto at = e.local ? laid.find(e.local) : laid.end(); at != laid.end()) last.head.at[0] = AtOf(at->second), last.head.at[1] = {}, last.mark = 0;
            }
            std::sort(all.begin(), all.end(), [](const Owned& a, const Owned& b) { return std::tie(a.st.slot, a.st.order, a.net) < std::tie(b.st.slot, b.st.order, b.net); });
            const u64 mark = Hash(&loads_, sizeof loads_, cargo::OwnedMark(all));
            if (mark == last.mark && (all.empty() || now_ - last.ms < 30000)) continue;       // how worn it is, now and then
            last.mark = mark;
            last.ms = now_;
            last.nets.clear();
            for (const Owned& o : all) last.nets.insert(o.net);
            last.head.campaign = campaign;
            last.head.life = Life();
            last.all = std::move(all);
            WriteDown(last);
        }
    }
    void WriteDown(const Written& w) {
        std::thread([path = OwnedFile(w.head.campaign, w.owner), data = cargo::PackOwned(w.head, w.all), order = ++owned_order_] {
            static std::mutex m;
            static std::map<std::filesystem::path, u64> newest;
            std::lock_guard l(m);
            if (order < newest[path]) return;
            newest[path] = order;
            std::error_code e;
            std::filesystem::create_directories(path.parent_path(), e);
            if (!kept::WriteWhole(path, {{reinterpret_cast<const char*>(data.data()), data.size()}})) LogError("cargo: what a friend carries could not be written down");
        }).detach();
        ++counters["belongings_written"];
    }
    void GiveBack(PlayerId who, Written& his) {
        const u64 campaign = transfer::HostCampaign();
        const std::filesystem::path path = OwnedFile(campaign, OwnerOf(who));
        std::ifstream in(path, std::ios::binary);
        if (!in) return;
        const Bytes b((std::istreambuf_iterator<char>(in)), {});
        in.close();
        cargo::OwnedHead h;
        const auto all = cargo::UnpackOwned(b, h);
        if (!all) { LogError("cargo: the file of what %s carried is damaged", session::Name(who).c_str()); return; }
        if (h.campaign != campaign) { Log("cargo: what %s carried belongs to another game", session::Name(who).c_str()); return; }
        std::copy_n(h.at, 2, his.head.at);         // the saves there are have them there, until the next one
        std::error_code err;                       // the one before this visit stays beside it
        std::filesystem::copy_file(path, std::filesystem::path(path) += L".before", std::filesystem::copy_options::overwrite_existing, err);
        const bool same = h.life == Life();
        bool worn = false;
        for (const auto& [net, e] : table_) worn |= EndsWithPlayer(e.want, net, who);
        int taken = 0, made = 0, left = 0;
        for (const Owned& o : *all) {
            if (!o.kind.name || o.st.slot == 0 || !Finite(o.st) || (worn && (o.st.flags & kGearCopy))) { ++left; continue; }
            auto [net, e] = EntryOf(o);
            const State st = cargo::InHisHands(o.st, who, g_world.area);
            switch (cargo::HowBack(o, e ? &e->want : nullptr, same, g_saved_serial)) {
                case cargo::Back::take: Commit(net, *e, st, kHost, false); ++taken; break;
                case cargo::Back::make: {
                    do { u32 n = 0; Random(reinterpret_cast<u8*>(&n), sizeof n); net = MadeId(who, n); } while (table_.contains(net));
                    Entry& fresh = table_[net];
                    fresh.kind = o.kind;
                    fresh.kind.host_id = 0;
                    fresh.kind.birth = 0;
                    Commit(net, fresh, st, kHost, false);
                    ++made;
                    break;
                }
                case cargo::Back::leave: ++left; break;
            }
        }
        counters["given_back"] += taken + made;
        Log("cargo: %s has his things again: %d from the ground, %d made anew, %d not (somebody has them, or they are used up)", session::Name(who).c_str(), taken, made, left);
    }

    // Host: that player is gone for good. What he had lies where he was last seen; his copies of the equipment go, wherever he left them.
    void Drop(PlayerId who) {
        if (who == kHost) return;
        int n = 0, away = 0;
        const auto his = settled_.find(who);
        for (auto& [net, e] : table_) {
            const bool copy = EndsWithPlayer(e.want, net, who);
            if (!copy && (e.want.where != kPlayer || e.want.holder != who)) continue;
            State st = e.want;
            if (copy) {
                st.where = kGone;
                st.reason = kLeft;
                Commit(net, e, st, kHost, false);
                ++counters["copies_of_leavers"];
                continue;
            }
            const SavedPlace p = Beside(e.want, n++);
            if (stow_ && his != settled_.end() && his->second.nets.contains(net) && !cargo::OfAnOrder(e.kind)) {
                if (!away++) his->second.head.at[1] = AtOf(p);
                PutAway(net, e, his->second.owner, p.t.pos, p.area);
                continue;
            }
            st.where = kGround;
            st.slot = st.ctype = 0;
            st.holder = 0;
            st.order = 0;
            st.area = p.area;
            std::copy_n(p.t.pos, 3, st.pos);
            std::fill_n(st.rot, 9, i16{0});
            Commit(net, e, st, kHost, false);
            ++counters["dropped_by_leavers"];
        }
        if (n) Log("cargo: a friend left: %d of his things are put away until he is back, %d lie where he was", away, n - away);
        last_at_.erase(who);
        if (away) WriteDown(his->second);          // the file stays as it was, but for the place
        settled_.erase(who);
    }
    // Where the thing of a player who is not here lies: a ring around the place he was last seen at.
    SavedPlace Beside(const State& s, int n) const {
        SavedPlace p{ToTransform(s), s.area};
        if (s.where != kPlayer || cargo::Stowed(s)) return p;
        const auto it = last_at_.find(s.holder);
        const double* at = it == last_at_.end() ? g_world.pos : it->second.pos;
        const double a = n * 0.785, r = 0.8 + 0.5 * (n / 8);
        p.t = {};
        p.t.pos[0] = at[0] + r * std::cos(a);
        p.t.pos[1] = at[1] + r * std::sin(a);
        p.t.pos[2] = at[2] + 0.4;
        p.area = it == last_at_.end() ? g_world.area : it->second.area;
        return p;
    }
    void SweepGuest() {
        session::Update u;
        if (!complete_ && session::Get(MakeKey(kCargoHead, 0), u) && !u.data.empty() && u.data[0].size() == sizeof(Head)) {
            Head h;
            std::memcpy(&h, u.data[0].data(), sizeof h);
            std::size_t have = 0;
            for (auto& [net, e] : table_) have += e.listed;
            complete_ = session::Synced() && h.ready && have == h.count;     // before that the table is still the one of before the line was lost
        }
        u8* m = Usable();
        if (!m || !ready_ || !Calm()) return;
        for (auto it = table_.begin(); it != table_.end();) {
            Entry& e = it->second;
            if (e.listed || !e.removed_ms || now_ - e.removed_ms < 5000) { ++it; continue; }   // a new session tells everything again
            if (u8* b = e.local ? Resolve(m, it->first, e) : nullptr) Destroy(m, e, b);
            Unbind(e);
            todo_.erase(it->first);
            pending_.erase(it->first);
            it = table_.erase(it);
        }
    }

    // ---- worlds come and go
    void Clear() {
        net_of_.clear();
        strays_.clear();
        todo_.clear();
        delivered_.clear();
        not_wanted_.clear();
        cursor_ = 0;
        host_ready_ = tidied_ = false;
    }
    void ResetNames() {
        u64 salt = 0;
        Random(reinterpret_cast<u8*>(&salt), sizeof salt);
        names_.Reset(session::Host(), salt);
    }
    void Loaded() {
        const u64 serial = g_saved_serial;
        Land();
        Log("cargo: load %u, ids below %llu are common", loads_, static_cast<unsigned long long>(serial));
        Clear();
        ResetNames();
        common_ms_ = 0;
        // What was made after that save was delivered after it too. The rest is taken back when it is met again.
        for (auto it = counted_.begin(); it != counted_.end();) { const u64 id = (it++)->first; if (Serial(id) >= serial) Uncount(id); }
        ready_ = false;
        pending_.clear();
        for (auto it = table_.begin(); it != table_.end();) {
            Entry& e = it->second;
            if (session::Host() && cargo::Stowed(e.want)) { Commit(it->first, e, cargo::LaidOut(e.want), kHost, false); todo_.erase(it->first); }     // as in the save. Tidy looks whose heap it is
            const bool copy = e.want.flags & kGearCopy;                     // in no save: made again from the table
            if (session::Host() && e.kind.host_id && (copy || Serial(e.kind.host_id) >= serial)) {   // made after that save: the id will name another piece
                e.kind.host_id = 0;
                if (e.listed) session::Put(MakeKey(kCargo, it->first), 1, e.kind);
            }
            e.local = session::Host() ? e.kind.host_id : 0;                 // checked by name when it is used
            if (e.local) net_of_[e.local] = it->first;
            e.have = {};
            e.created_ms = 0;
            e.seq = 0;
            e.failed = 0;                                                   // another world: the game may make it there
            e.fresh = false;
            if (!e.listed && !e.removed_ms) { it = table_.erase(it); continue; }
            // The host's own part of the world is what it loaded; what others carry stays with them.
            // That includes what was delivered since: it is there again, and so is its order.
            if (session::Host() && !copy && !(e.want.where == kPlayer && e.want.holder != session::Self())) { e.fresh = true; e.applied = false; }
            else Want(it->first, e);
            ++it;
        }
        stowed_.clear();
        fresh_pass_ = true;
    }
    void WorldChanged() {
        cursor_ = 0;
        for (auto& [net, e] : table_) {
            if (e.seq || e.fresh || (e.want.where == kPlayer && e.want.holder == session::Self())) continue;
            if (session::Guest() || e.have.where == kParked) Want(net, e);
        }
    }

    // ---- commands
    std::string Line(u64 net, const Entry& e) const {
        Json j;
        j.Str("id", Hex(net)).Str("name", Hex(e.kind.name)).Str("where", kWhereNames[e.want.where]).Int("rev", e.want.rev);
        if (e.want.where == kPlayer) j.Int("holder", e.want.holder).Int("slot", e.want.slot).Int("order", e.want.order);
        if (e.want.where == kCarrier) j.Int("ctype", e.want.ctype).Int("slot", e.want.slot).Str("carrier", Hex(e.want.carrier));
        j.Int("area", e.want.area).Raw("pos", Fmt("[%.2f,%.2f,%.2f]", e.want.pos[0], e.want.pos[1], e.want.pos[2]));
        j.Raw("cond", Fmt("[%.1f,%.1f,%.1f]", e.want.cond[0], e.want.cond[1], e.want.cond[2])).Str("mission", Hex(e.kind.mission));
        if (e.want.armed()) { std::string s; for (const u8 a : e.want.ammo) s += Fmt("%02x", a); j.Str("ammo", s); }
        j.Str("local", Hex(e.local)).Str("here", kWhereNames[e.have.where]).Bool("applied", e.applied).Bool("pending", e.seq != 0);
        return j.Object();
    }
    std::string State_();
    std::string HashJson();
    std::string CarriersJson(u8* m, double range);
    std::string Limits_(u8* m);

    std::unordered_map<u64, Entry> table_;         // by net id; the host's is the original, a guest's follows the replica
    std::unordered_map<u64, u64> net_of_;          // local id -> net id
    std::unordered_map<u64, Stray> strays_;        // local pieces that are not shared: a guest's own, the host's on shelves and in menus
    std::unordered_map<u64, u64> not_wanted_;      // guest: local id -> when the host refused to know it
    std::unordered_map<u64, u64> delivered_;       // local id -> when
    std::unordered_map<u64, u32> delivered_count_; // by order
    std::unordered_map<u64, u64> counted_;         // host: a delivered piece's number in this world -> its mission key
    CarrierNames names_;
    std::unordered_set<u64> todo_, pending_;
    std::unordered_map<u64, Tale> hands_;    // what this player has, with its last moments
    std::unordered_map<u64, Flight> flights_;
    std::unordered_map<u64, Led> leds_;
    std::map<PlayerId, Lag> lags_;
    u32 flown_ = 0;
    std::map<PlayerId, Allowance> new_from_;       // host: how many new pieces each guest may still tell of
    std::map<PlayerId, PresenceWire> last_at_;
    std::set<PlayerId> returning_;                 // host: guests who came and have not got their things yet
    std::map<PlayerId, Written> settled_;          // and those who have: what they carry is written down
    u64 owned_order_ = 0;
    std::unordered_map<u64, u64> stowed_;          // host: what is put away, and the name of whose it is as a number
    bool stow_ = true, tidied_ = false;
    std::map<PlayerId, std::vector<cargo::Held>> held_;
    u64 held_ms_ = 0;
    std::vector<u64> work_;
    std::vector<u8*> slice_;
    std::vector<CarrierRef> carriers_;
    std::vector<std::pair<PlayerId, u8*>> driven_;  // who drives what, in this frame
    std::vector<std::pair<const u8*, u64>> carts_;  // body and net id of the carts that stand in this world, in this frame
    std::unordered_set<u64> cart_nets_;
    bool driven_known_ = false, carts_known_ = false;
    Head told_;
    u64 now_ = 0, sweep_ms_ = 0, ready_ms_ = 0, common_ms_ = 0;
    u32 loads_ = 0, serial_ = 0, pass_ = 0, seq_ = 0, made_ = 0;
    i32 cursor_ = 0, live_ = 0;
    int creates_ = 0;
    std::size_t rotate_ = 0;
    bool complete_ = false, ready_ = false, host_ready_ = false, fresh_pass_ = false, still_ = false, tell_ = false;
    double last_pos_[3]{};
    std::vector<TrailPoint> trail_;
    u64 trail_net_ = 0, trail_until_ = 0, birth_salt_ = 0;
    i64 applied_ = 0, commits_ = 0, sent_ = 0, parked_ = 0, fights_ = 0;
} g_cargo;

std::string Cargo::State_() {
    int by[6]{}, wrong = 0;
    std::map<int, int> held;
    for (auto& [net, e] : table_) {
        ++by[e.want.where];
        if (e.want.where == kPlayer) ++held[e.want.holder];
        wrong += !e.applied;
    }
    std::string h;
    for (auto& [p, n] : held) h += (h.empty() ? "" : ",") + Quote(std::to_string(p)) + ':' + std::to_string(n);
    u8* m = Manager();
    Json j;
    j.Int("objects", static_cast<i64>(table_.size())).Int("ground", by[kGround]).Int("player", by[kPlayer]).Int("carrier", by[kCarrier]).Int("gone", by[kGone]);
    j.Raw("held", '{' + h + '}').Int("not_applied", wrong).Int("pending", static_cast<i64>(pending_.size())).Int("strays", static_cast<i64>(strays_.size()));
    j.Bool("complete", session::Host() ? host_ready_ : complete_).Bool("ready", session::Host() ? host_ready_ : ready_).Bool("usable", Usable() != nullptr).Bool("calm", Calm());
    j.Int("loads", loads_).Str("saved_serial", std::to_string(g_saved_serial.load())).Int("live", m ? At<i32>(m, 0x60) : -1).Str("serial", std::to_string(m ? At<u64>(m, 0x242C0) : 0));
    return Ok(j.Fields());
}

// Two games are equal when `table` is, and each is true to it when `wrong` and `open` are 0. Strays are what only this game has.
std::string Cargo::HashJson() {
    u64 table = 0;
    int n = 0, wrong = 0, open = 0;
    u8* m = Usable();
    std::vector<u64> bad, waiting;
    for (auto& [net, e] : table_) {
        const State& w = e.want;
        if (w.where == kGone || !e.listed) continue;
        ++n;
        table += RowHash(net, e.kind, w);          // a sum: the order of the walk does not matter
        if (!e.applied || e.seq) { ++open; if (waiting.size() < 12) waiting.push_back(net); continue; }
        if (!m) continue;
        u8* b = e.local ? Named(m, e.local, e.kind.name) : nullptr;
        bool limbo = false, ok;
        State is = b ? Look(m, b, limbo) : State{};
        names_.Keep(w, is);
        if (w.where == kPlayer && w.holder != session::Self()) ok = !b || is.where == kParked;
        else if (w.where == kGround) ok = is.where == kGround && Apart(is.area, is.pos, w.area, w.pos) < 1.5;
        else ok = b && !PlaceDiffers(is, w, 0);    // the very slot, and on a carrier the very carrier
        if (!ok && !limbo) { ++wrong; if (bad.size() < 12) bad.push_back(net); }
    }
    return Ok(Json().Str("table", Hex(table)).Int("pieces", n).Int("open", open).Int("wrong", wrong).Bool("checked", m != nullptr).Raw("wrong_ids", JsonList(bad, [](u64 v) { return Quote(Hex(v)); }))
                  .Raw("open_ids", JsonList(waiting, [](u64 v) { return Quote(Hex(v)); })).Int("strays", static_cast<i64>(strays_.size())).Fields());
}

std::string Cargo::CarriersJson(u8* m, double range) {
    carriers_.clear();
    std::vector<CarrierRef> v;
    for (const CarrierRef& c : Carriers(m)) if ((c.type >= kShelf && c.type <= kBackup) || Apart(c.area, c.pos, g_world.area, g_world.pos) < range) v.push_back(c);
    if (v.size() > 60) v.resize(60);
    return JsonList(v, [&](const CarrierRef& c) {
        Json j;
        j.Int("type", c.type).Str("id", Hex(c.id)).Str("identifier", Hex(At<u32>(c.at, 0x20))).Num("dist", Dist(c.pos, g_world.pos), 1).Bool("mine", MyCarrier(m, c.at));
        std::string slots;
        u8* s = At<u8*>(c.at, 0x30);
        for (i32 i = 0, n = std::min(At<i32>(c.at, 0x28), 64); s && i < n; ++i, s += 0x1D0) {
            int pieces = 0;
            u8** st = At<u8**>(s, 0x18);
            for (i32 k = 0, q = std::min(At<i32>(s, 0x10), 256); st && k < q; ++k) if (st[k]) pieces += At<i32>(st[k], 0x108);
            slots += Fmt("%s\"%u\":%d", slots.empty() ? "" : ",", At<u8>(s, 0), pieces);
        }
        return j.Raw("slots", '{' + slots + '}').Object();
    });
}
std::string Cargo::Limits_(u8* m) {
    std::string s;
    for (int i = 0; i < 24; ++i) {
        const u16* p = &At<u16>(m, 0x2434A + i * 10u);
        s += Fmt("%s[%u,%u,%u]", i ? "," : "", p[0], p[1], p[2]);
    }
    return '[' + s + ']';
}

std::string Cargo::Command(const std::vector<std::string>& a) {
    static const char* const help = "state | hash | tell <0|1> | trail [<id> [s]] | near [m] | held [player] | order <mission id> | show <id> | local [m [where]] | carriers [m] | limits | take <id> [slot] | drop <id> [m] | load <id> <carrier id> <slot> | give <id> <player> | "
                                    "damage <id> <0..1> | break <id> | delete <id> | deliver <id> | make <name> [slot] | place <name>";
    const std::string c = a.empty() ? "state" : a[0];
    now_ = NowMs();
    const auto num = [&](std::size_t i, double def) { return a.size() > i ? std::atof(a[i].c_str()) : def; };
    const auto hex = [&](std::size_t i) { return a.size() > i ? std::strtoull(a[i].c_str(), nullptr, 16) : 0ull; };
    if (c == "state") return State_();
    if (c == "hash") return HashJson();
    if (c == "tell") { tell_ = num(1, 1) != 0; return Ok(); }
    if (c == "trail") {
        if (a.size() > 1) { trail_.clear(); trail_net_ = hex(1); trail_until_ = now_ + static_cast<u64>(std::clamp(num(2, 5), 0.0, 60.0) * 1000); return Ok(); }
        return Ok("\"trail\":" + JsonList(trail_, [](const TrailPoint& p) {
            return Fmt("[%.1f,\"%s\",%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f]", p.ms, kWhereNames[p.where], p.body, p.pos[0], p.pos[1], p.pos[2], p.rot[0], p.rot[1], p.rot[2]);
        }));
    }
    if (c == "held") {
        std::vector<const std::pair<const u64, Entry>*> v;
        for (auto& p : table_) if (p.second.want.where == kPlayer && (a.size() < 2 || p.second.want.holder == static_cast<PlayerId>(num(1, 0)))) v.push_back(&p);
        if (v.size() > 80) v.resize(80);
        return Ok("\"pieces\":" + JsonList(v, [&](auto* p) { return Line(p->first, p->second); }));
    }
    if (c == "near") {
        const double range = num(1, 15);
        std::vector<std::pair<double, u64>> v;
        for (auto& [net, e] : table_) if ((e.want.where == kGround || e.want.where == kCarrier) && e.want.area == g_world.area) if (const double d = Dist(e.want.pos, g_world.pos); d < range) v.emplace_back(d, net);
        std::sort(v.begin(), v.end());
        if (v.size() > 60) v.resize(60);
        return Ok("\"pieces\":" + JsonList(v, [&](auto& p) { return Line(p.second, table_[p.second]); }));
    }
    if (c == "order") {                            // the pieces of one order, wherever they are, and how many were delivered
        std::vector<std::pair<u64, u64>> v;
        for (auto& [net, e] : table_) if (hex(1) && (e.kind.mission & kOrderMask) == hex(1)) v.emplace_back(e.kind.mission, net);
        std::sort(v.begin(), v.end());
        return Ok(Json().Int("delivered", DeliveredOf(hex(1))).Raw("pieces", JsonList(v, [&](auto& p) { return Line(p.second, table_[p.second]); })).Fields());
    }
    if (c == "show") { const auto it = table_.find(hex(1)); return it == table_.end() ? Fail("no such piece") : Ok("\"piece\":" + Line(it->first, it->second)); }

    u8* m = Usable();
    if (!m) return Fail("no world to act in now");
    if (c == "carriers") return Ok("\"carriers\":" + CarriersJson(m, num(1, 30)));
    if (c == "limits") return Ok("\"used_limit_deleting\":" + Limits_(m));
    if (c == "local") {                            // the game's own list, shared or not
        std::string s;
        int n = 0;
        u8** list = At<u8**>(m, 0x68);
        for (i32 i = 0, q = At<i32>(m, 0x60); i < q && n < 60; ++i) {
            u8* b = list[i];
            if (!b || !At<u8*>(b, 0x38) || Apart(At<u16>(b, 0x80), &At<double>(b, 0x40), g_world.area, g_world.pos) > num(1, 15)) continue;
            bool limbo;
            const State is = Look(m, b, limbo);
            if (a.size() > 2 && a[2] != kWhereNames[is.where]) continue;
            const u64 id = At<u64>(b, 0x18);
            s += (n++ ? "," : "") + Json().Str("local", Hex(id)).Str("at", Hex(reinterpret_cast<u64>(b))).Str("id", Hex(NetOf(id))).Str("name", Hex(NameOf(b))).Str("where", kWhereNames[is.where]).Int("ctype", is.ctype).Int("slot", is.slot)
                                        .Bool("limbo", limbo).Bool("excluded", Excluded(b)).Bool("entity", At<void*>(b, 0xF8) != nullptr).Int("case_type", At<u8>(At<u8*>(b, 0x38), 0x49))
                                        .Str("e8", Hex(At<u32>(b, 0xE8))).Str("ec", Hex(At<u32>(b, 0xEC))).Object();
        }
        return Ok("\"pieces\":[" + s + "]");
    }
    if (c == "make") { if (!hex(1)) return Fail(help); ExportCreateAndAdd(static_cast<u32>(hex(1)), static_cast<u8>(num(2, 1))); return Ok(); }
    if (c == "place") {
        alignas(16) u8 p[0x100]{};
        CreateParamsCtor(p);
        Transform t;
        std::copy_n(g_world.pos, 3, t.pos);
        t.pos[0] += 1.5;
        t.pos[2] += 0.5;
        At<u32>(p, 0x10) = static_cast<u32>(hex(1));
        At<Transform>(p, 0x18) = t;
        u64 id = ~0ull;
        if (!hex(1)) return Fail(help);
        if (u8* kind = FindKind(nullptr, static_cast<u32>(hex(1))); !kind || !PickModel(m, kind)) return Fail(kind ? "its model is not loaded" : "no such kind");
        RequestCreateBaggage(m, &id, p);
        return id == ~0ull ? Fail("the game refused") : Ok("\"local\":" + Quote(Hex(id)));
    }

    const auto it = table_.find(hex(1));
    if (it == table_.end()) return Fail(a.size() > 1 ? "no such piece" : help);
    Entry& e = it->second;
    u8* b = Resolve(m, it->first, e);
    if (!b) return Fail("no record of it here");
    if (e.have.where == kParked) return Fail("it is in somebody else's hands");
    if (c == "take") {
        u8* slot = MySlot(m, static_cast<u8>(num(2, 1)));
        if (!slot) return Fail("no such slot on this player");
        if (const u8 why = CanMoveOne(b, slot)) return Fail(Fmt("the game says no: %u", why));
        SlotMoveBaggageHere(slot, b, 1);
        return At<u8*>(b, 0x98) == slot ? Ok() : Fail("it did not move");
    }
    if (c == "drop") {
        if (u8* s = At<u8*>(b, 0x98)) SlotRemoveBaggage(s, b, 1, 0);
        Transform t;
        std::copy_n(g_world.pos, 3, t.pos);
        t.pos[0] += num(2, 0.8);
        t.pos[2] += 1;                             // above a slope too: inside the ground it would fall out of the world
        SetBaggageTransform(b, &t, 1, 0);
        return Ok();
    }
    if (c == "load") {
        const u64 id = hex(2);
        carriers_.clear();
        for (const CarrierRef& r : Carriers(m)) {
            if (r.id != id) continue;
            u8* slot = CarrierFindSlot(r.at, static_cast<u8>(num(3, 0)));
            if (!slot) continue;
            if (const u8 why = CanMoveOne(b, slot)) return Fail(Fmt("the game says no: %u", why));
            SlotMoveBaggageHere(slot, b, 1);
            return At<u8*>(b, 0x98) == slot ? Ok() : Fail("it did not move");
        }
        return Fail("no such carrier or slot");
    }
    if (c == "give") {
        const PlayerId to = static_cast<PlayerId>(num(2, 255));
        const auto all = session::Players();
        if (e.want.where != kPlayer || e.want.holder != session::Self()) return Fail("not in this player's hands");
        if (e.seq || to == session::Self() || std::find(all.begin(), all.end(), to) == all.end()) return Fail("not now, or no such player");
        State st = e.want;
        st.holder = to;
        st.slot = 1;
        if (session::Host()) Commit(it->first, e, st, kHost, false); else Propose(it->first, e, st, kOpSet);
        return Ok();
    }
    if (c == "damage") {
        State s = e.want;
        for (int i = 0; i < 2; ++i) s.cond[i] = e.max[i] * static_cast<float>(std::clamp(num(2, 0.5), 0.0, 1.0));
        SetCondition(b, s, e.max);
        return Ok();
    }
    if (c == "break") { const float zero[4]{}; ExportBreakBaggage(e.local, 1, 0, zero); return Ok(); }
    if (c == "delete") { ExportDeleteBaggage(e.local); return Ok(); }
    if (c == "deliver") {                          // what a delivery leaves behind; the order itself is the mission's business
        delivered_[e.local] = now_;
        if (u8* s = At<u8*>(b, 0x98)) SlotRemoveBaggage(s, b, 1, 0);
        DeleteBaggage(m, b);
        return Ok();
    }
    return Fail(help);
}

}  // namespace

std::vector<cargo::Held> cargo::CarriedBy(PlayerId who) { return g_cargo.CarriedBy(who); }
cargo::Model cargo::ModelOf(const Held& h) { return g_cargo.ModelOf(h); }
bool cargo::BoardOnLine(double* pos) { return g_cargo.BoardOnLine(pos); }
void cargo::LetGo() { DisconnectCart(); }
u64 cargo::NetOf(u64 local) { return g_cargo.NetOf(local); }
u64 cargo::LocalOf(u64 net) { return g_cargo.LocalOf(net); }
u32 cargo::Delivered(u64 mission) { return g_cargo.DeliveredOf(mission); }

} // namespace st2
