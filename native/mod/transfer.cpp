// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "transfer.hpp"
#include "../core/delta.hpp"
#include "session_file.hpp"
#include "title.hpp"
#include "transfer_rules.hpp"

#include <bcrypt.h>
#include <compressapi.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>

#include "hook.hpp"
#include "json.hpp"
#include "world.hpp"

namespace st2::transfer {
namespace {

using i8 = signed char;
namespace fs = std::filesystem;
constexpr std::size_t kSgs = 0x298, kBuffer = 0x1000000, kHead = 0x200;
constexpr u8 kCheckpoint = 8, kRetry = 16, kContinue = 2, kBlank = 5, kForTitle = 4;     // types, reasons, a sub reason

#pragma pack(push, 1)
struct BlobHead { u32 magic = 0x32545357, serial = 0, raw = 0; u64 world = 0; u8 md5[16]{}; u8 difficulty = 0xFF; };
// To a guest who has a world like it, only what is new goes: `from` names that world by its sum (all 0: none), `size` is the delta's before it was packed.
struct WorldHead { BlobHead head; std::array<u8, 16> from{}; u32 size = 0; };
#pragma pack(pop)
using Sum16 = std::array<u8, 16>;

bind::Fn<void(u8* sgs, u8 type, i8 slot, u32 one, char zero, void* title, u64* id, void* request, char mode, void* more)> StartSave{"transfer", "StartSave"};
bind::Fn<void(u8* sgs, u32 four, u8 type, i8 slot, u8 reason, u8 sub, u8 one, u32 minus)> RequestLoad{"transfer", "RequestLoad"};
bind::Fn<bool(void* self, u8 mask, u8 type, i8 slot, u8 zero)> SaveGameExists{"transfer", "SaveGameExists"};
bind::Fn<void(void* ui, u8 type, u8 slot, u8 reason, u32 sub)> UIQueueLoad{"transfer", "UIQueueLoad"};
bind::Fn<void(float fade, u8 reason)> ReloadLastFade{"transfer", "ReloadLastFade"};   // the last save, which is the one in memory
bind::Fn<void(u8 fade)> SubspaceEnd{"transfer", "SubspaceEnd"};   // does nothing when none runs
bind::Fn<void(i32 point)> GameOver_LoadSave{"transfer", "GameOver_LoadSave"};   // the end of a mission's game over: only looks among the files
bind::Var<void**> UIManager{"transfer", "g_UIManager"};
bind::Var<u8*> Coordinator{"transfer", "g_DSSaveCoordinator"};
bind::Var<u8*> Profile{"transfer", "g_ProfileModule"};
bind::Fn<void(void* string)> SaveTitleText{"transfer", "SaveTitleText"};
bind::Fn<void(void* string)> StringRelease{"transfer", "StringRelease"};
bind::Var<char> EmptyString{"transfer", "EmptyStringText"};
struct SaveOptions { u64 passed[4]{}; u8 more[8]{}; };
bind::Fn<void(void* unused, u64* reasons, const SaveOptions* o)> SaveRefusal{"transfer", "SaveCoordinator_RefusalMask"};   // one bit per EDSUnsaveReason; only looks

bind::Var<u32> SaveCount{"transfer", "g_SlotListCount"};
bind::Var<u8*> SaveList{"transfer", "g_SlotListEntries"};

decltype(StartSave)::Ptr o_save;
decltype(RequestLoad)::Ptr o_load;
decltype(SaveGameExists)::Ptr o_exists;
decltype(GameOver_LoadSave)::Ptr o_over;
bool g_ours = false;                       // the save being started is the mod's snapshot. Only for the log: where a save goes never depends on it
bool g_hooks = false;
bool Together() { return session::Players().size() > 1; }
int g_spoil = 0;                           // for tests: so many copies that a guest gets are damaged, or that the host makes fail
bool Spoiled() { return g_spoil > 0 && g_spoil--; }

struct Blob { BlobHead head; Bytes packed, raw; };
std::shared_ptr<Blob> g_blob;              // host: the newest copy for guests; guest: the newest world received
std::shared_ptr<const Bytes> g_pour;       // what goes into the game's buffer as soon as the load that wants it is the next one
std::mutex g_work_mutex;
std::shared_ptr<Blob> g_worked;            // what a worker finished
std::string g_work_error;
std::atomic<bool> g_working{false};

// host
enum class Make { idle, wanted, running, packing } g_make = Make::idle;
u64 g_make_ms = 0, g_blob_ms = 0, g_wanted_ms = 0;
Pause g_make_again{2000};                  // after a snapshot that failed
bool g_make_own = false;                   // the snapshot wanted is to be the host's own save as well
kept::Id g_make_id{};                      // the number the game gave it
u8 g_last_type = 0, g_last_slot = 0;
u32 g_serial = 0;
std::vector<PlayerId> g_waiting;
std::map<PlayerId, u64> g_sent;            // the world of the copy each player was sent last
std::map<PlayerId, std::vector<Sum16>> g_knows;             // the worlds each one said he has
struct Diff { std::atomic<bool> done{false}; u32 serial = 0, size = 0; Bytes packed; };     // written by a worker until `done`
std::map<Sum16, std::shared_ptr<Diff>> g_diffs;             // from which world to the newest copy
u64 g_world_id = 0, g_make_world = 0;      // host: the world played now; the one the snapshot is of
struct Part { u8 type; unsigned field; std::size_t bytes; const char* name; };      // of a table, what nobody wants to lose
constexpr Part kParts[] = {{kStructure, 1, 32, "structures"}, {kMission, 0, 16, "orders"}, {kQpid, 0, 2, "network"}, {kHousehold, 0, 8, "facilities"},
    {kRoad, 0, 2, "roads"}, {kVehicle, 0, 39, "vehicles"}};     // of a structure the durability comes after the 32
static_assert(std::size(kParts) == std::tuple_size_v<Sums>);
struct : Disk {                            // host: what is on the disk
    std::atomic<bool> began{false};        // the game started to save to a file
    bool ours = false;                     // the save under way is the mod's own
    u64 world = 0;                         // the world played
    u64 look_ms = 0, held = 0;
} g_auto;
struct Stored { int n = -1; kept::Head head; };            // a state in a file of the mod's
struct Found { std::atomic<bool> done{false}; Stored in; std::shared_ptr<Blob> blob; };    // written by a worker until `done`
struct {                                   // host: which state is played, and the mod's own files
    Played now;
    kept::Journal game;                    // the saves the game made
    u64 owner = 0;                         // the account's mark, 0: Steam has not said yet
    std::shared_ptr<const Bytes> own;      // the mod's last save of what is played: "load the last save" leads there
    u8 difficulty = 0xFF;                  // with it
    bool look = false;                     // a load began: which save it is stands in the buffer soon
    bool hold = false;                     // and it is the last save, which nothing but the buffer holds
    bool title_save = false;               // there is a save of the game's behind the title menu
    std::shared_ptr<Stored> writing;       // the worker's answer for the save under way
    int file = -1;                         // where the last one went
    u64 file_ms = 0;
    bool over = false;                     // the load that comes is that of a game over, and the last save is to be taken
    u64 over_ms = 0;                       // the last time it was
    std::shared_ptr<Found> found;          // in the title: the state of the mod's that is worth more than the game's newest save
    std::shared_ptr<Blob> spot;            // `save from`: the next load takes this
    u64 spot_ms = 0;
} g_host;
std::atomic<u64> g_order{0};               // the highest number of a state so far
std::atomic<bool> g_searching{true};       // Searching(), for the menu's handlers: whether they run on this thread is the game's business
// guest
enum class Take { none, asked, unpacking, have, queued, loading, done } g_take = Take::none;
const char* const kTake[] = {"none", "asked", "unpacking", "have", "queued", "loading", "done"};
u64 g_take_ms = 0;
unsigned g_tries = 0;
bool g_waits = false;      // ReloadLastFade was asked, and nothing has loaded since
u32 g_epoch = 0;
u64 g_back_ms = 0;                         // back in the session since then, and what arrived before may be of another world: 0 = that is settled
Pause g_ask_again{10000};                  // after a world that could not be used
bool g_whole = false;                      // what was new did not fit to what is here: the next one all of it
u64 g_host_world = 0, g_loaded_world = 0;  // the one the host plays, the one loaded here
bool g_left = false;                       // back to the menu by this player's own choice
bool g_sent_back = false;                  // it is the mod that goes there just now

u8* Sgs() { return *game::GameModule + kSgs; }
u8* Buffer() { return At<u8*>(Sgs(), 0xD8); }
void Go(Take t) { if (t != g_take) Log("transfer: %s -> %s", kTake[static_cast<int>(g_take)], kTake[static_cast<int>(t)]); g_take = t; g_take_ms = NowMs(); }

u64 NewWorld() { u64 v = 0; BCryptGenRandom(nullptr, reinterpret_cast<u8*>(&v), sizeof v, BCRYPT_USE_SYSTEM_PREFERRED_RNG); return v | 1; }
void Md5(const u8* p, std::size_t n, u8 out[16]) { BCryptHash(BCRYPT_MD5_ALG_HANDLE, nullptr, 0, const_cast<u8*>(p), static_cast<ULONG>(n), out, 16); }

u64 NextOrder() {
    u64 last = g_order, next = 0;
    do next = std::max(last + 1, UnixMs()); while (!g_order.compare_exchange_weak(last, next));
    return next;
}
void SeenOrder(u64 v) { u64 last = g_order; while (last < v && !g_order.compare_exchange_weak(last, v)) {} }

fs::path SavesFolder() { return fs::path(Dir()) / kept::kFolder; }
// Whose files these are. Steam answers once the game has started it.
u64 Owner() {
    if (g_host.owner) return g_host.owner;
    const HMODULE steam = GetModuleHandleW(L"steam_api64.dll");
    const auto user = steam ? reinterpret_cast<void* (*)()>(GetProcAddress(steam, "SteamAPI_SteamUser_v023")) : nullptr;
    const auto id = steam ? reinterpret_cast<u64 (*)(void*)>(GetProcAddress(steam, "SteamAPI_ISteamUser_GetSteamID")) : nullptr;
    void* who = user && id ? user() : nullptr;
    if (!who || !(g_host.owner = kept::Owner(id(who)))) return 0;
    const kept::Journal old = kept::ReadJournal(SavesFolder(), g_host.owner);
    SeenOrder(old.Highest());
    g_host.game = old;
    return g_host.owner;
}
// On a thread of its own: only the newest text counts, whoever comes first.
void KeepJournal() {
    static std::mutex m;
    static kept::Journal newest;
    { std::lock_guard l(m); newest = g_host.game; }
    if (g_host.owner) std::thread([owner = g_host.owner] { std::lock_guard l(m); kept::WriteJournal(SavesFolder(), owner, newest); }).detach();
}

// ---- the game's list of saves and loads under way
template <class F> u8* Entry(F&& wanted) {
    const u8* sgs = Sgs();
    u8** all = At<u8**>(sgs, 0xB0);
    for (u32 i = 0, n = At<u32>(sgs, 0xA8); all && i < n && i < 64; ++i) if (all[i] && wanted(At<i32>(all[i], 0x10), At<i8>(all[i], 0x19))) return all[i];
    return nullptr;
}
u8* LoadEntry() { return Entry([](i32 state, i8) { return state >= 5 && state < 0x14; }); }
kept::Id IdIn(const u8* buffer, std::size_t at = 0x148) { kept::Id id; std::memcpy(id.data(), buffer + at, id.size()); return id; }
u32 PlaySeconds() { const double s = At<double>(*game::GameModule, 0x160); return s > 0 && s < 4e7 ? static_cast<u32>(s) : 0; }

// A load from the memory slot takes what is in the buffer when its turn comes. Before that a save may still be on its way to a file from
// the same buffer: written over then, the player's own file would be spoiled.
void Pour() {
    if (!g_pour) return;
    const u8* sgs = Sgs();
    const u8* load = LoadEntry();
    if (load && (*At<u8**>(sgs, 0xB0) != load || At<void*>(sgs, 0xD0) || At<u32>(sgs, 0xC0))) return;
    if (load && At<i32>(load, 0x10) == 5) {
        u8* to = Buffer();
        std::memcpy(to, g_pour->data(), g_pour->size());
        std::memset(to + g_pour->size(), 0, std::min<std::size_t>(kHead, kBuffer - g_pour->size()));
    } else LogError("transfer: the load went on without the session's world");
    g_pour.reset();
}

void OnSave(u8* sgs, u8 type, i8 slot, u32 a, char b, void* title, u64* id, void* c, char mode, void* req) {
    const bool guest = session::GuestRole();
    if (guest) {
        if (g_take == Take::queued || g_take == Take::loading) {
            static u64 s_told = 0;         // it asks again in every frame
            if (std::exchange(s_told, g_take_ms) != g_take_ms) Log("transfer: a save while the world arrives is skipped");
            return;
        }
        // The game is told that it saved; nothing reaches a file. The campaign lives in the host's save.
    }
    slot = SlotFor(guest, g_host.now.spot, slot);
    const u32 before = At<u32>(sgs, 0xA8);
    o_save(sgs, type, slot, a, b, title, id, c, mode, req);
    const bool began = At<u32>(sgs, 0xA8) > before;      // it may refuse without a word, and is asked again in every frame then
    if (began) At<u8>(sgs, 0x193) = 0;                   // the result of the save before
    if (g_ours) return;
    static bool s_refused = false;
    const u8* r = static_cast<const u8*>(req);
    if (began || !s_refused) Log("the game %s: type %u, slot %d, source %u, %08x", began ? "saves" : "refuses to save", type, slot, r ? At<u8>(r, 0) : 0, r ? At<u32>(r, 4) : 0);
    s_refused = !began;
    if (began && slot != kMemory) { g_auto.began = true; }
}
// The game's hardest level is its third with a flag, and it is 4 in its own menu. Files of 0.4.0 and before say 3 for both: there the flag stays.
void SetDifficulty(u8 d, bool sure) {
    u8* options = d <= 5 && Profile && *Profile ? At<u8*>(*Profile, 0xA0) : nullptr;
    if (!options) return;
    options[1] = d == 4 ? u8{3} : d;
    if (d != 3 || sure) options[0x48] = d == 4;
}
void OnLoad(u8* sgs, u32 four, u8 type, i8 slot, u8 reason, u8 sub, u8 one, u32 minus) {
    if (std::exchange(g_host.over, false)) {
        type = kCheckpoint;
        slot = kMemory;
        g_host.over_ms = NowMs();
        Log("transfer: game over: the session goes on from its last save");
    }
    const bool guest = session::GuestRole(), menu = reason == kBlank || sub == kForTitle;    // a new game, or what stands behind the title menu
    if (guest && !menu && session::Up() && g_take == Take::done) {
        // "Load the last save" after a death. A guest's last save is the host's world as it is now.
        Log("the game loads: type %u, slot %d, reason %u/%u: the host's world again", type, slot, reason, sub);
        g_tries = 0;
        Go(Take::none);
        return;
    }
    g_waits = false;
    const std::shared_ptr<Blob> spot = guest || menu ? nullptr : std::exchange(g_host.spot, nullptr);
    if (spot) { type = kCheckpoint; slot = kMemory; }
    const bool memory = !menu && slot == kMemory && type != kRetry;
    const std::shared_ptr<const Bytes> world = !memory ? nullptr : spot ? std::shared_ptr<const Bytes>(spot, &spot->raw) : !guest ? g_host.own : g_blob && g_take == Take::queued ? std::shared_ptr<const Bytes>(g_blob, &g_blob->raw) : nullptr;
    const bool busy = LoadEntry() != nullptr;
    o_load(sgs, four, type, slot, reason, sub, one, minus);
    const bool began = !busy && LoadEntry();               // it may refuse without a word: then nothing has changed
    Log("the game %s: type %u, slot %d, reason %u/%u%s", began ? "loads" : "refuses to load", type, slot, reason, sub, world ? " (the session's world)" : "");
    if (!began && spot) LogError("transfer: the game does not load the spot now");
    if (!began) return;
    if (spot) {
        g_host.own = world;
        g_host.difficulty = spot->head.difficulty;
        g_host.now.Spot(IdIn(spot->raw.data()));
    }
    g_pour = world;
    Pour();
    if (world) SetDifficulty(guest ? g_blob->head.difficulty : g_host.difficulty, guest);
    if (guest) {
        if (world) Go(Take::loading);
        else if (menu) {
            if (g_loaded_world) g_left = !g_sent_back;
            g_loaded_world = 0;
            g_tries = 0;
            Go(Take::none);
        }
        return;
    }
    g_world_id = NewWorld();               // whatever the host loads, it is no longer the world the guests stand in
    if (g_make == Make::running) {         // the game dropped the snapshot under way
        g_make = g_waiting.empty() ? Make::idle : Make::wanted;
        g_make_ms = g_wanted_ms = NowMs();
        g_auto.ours = false;
    }
    if (!world) g_host.own.reset();
    g_host.hold = memory && !world;
    g_host.found.reset();
    g_host.look = reason != kBlank;
    g_host.title_save = false;
    if (reason == kBlank) g_host.now.Fresh(NewWorld());
}
// The game goes back to a file, which may be hours old. The mod's last save is in memory only for it, so it would not even look there.
void OnOver(i32 point) {
    g_host.over = session::HostRole() && FromLastSave(Together() || g_host.now.spot, g_host.own != nullptr, NowMs(), g_host.over_ms);
    o_over(point);
    g_host.over = false;
}
bool OnExists(void* self, u8 mask, u8 type, i8 slot, u8 zero) {
    if (slot == kMemory && (session::GuestRole() ? g_blob != nullptr : g_host.own || g_host.spot)) return true;
    return o_exists(self, mask, type, slot, zero);
}

template <class F> void Work(F f) {
    g_working = true;
    std::thread([f = std::move(f)] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::string error;
        std::shared_ptr<Blob> b = f(error);
        { std::lock_guard l(g_work_mutex); g_worked = std::move(b); g_work_error = error; }
        g_working = false;
    }).detach();
}

bool Expand(const u8* packed, std::size_t size, Bytes& out) {      // to as many bytes as `out` has
    DECOMPRESSOR_HANDLE d = nullptr;
    SIZE_T got = 0;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &d)) return false;
    const bool ok = Decompress(d, packed, size, out.data(), out.size(), &got) && got == out.size();
    CloseDecompressor(d);
    return ok;
}
Bytes Press(const Bytes& raw) {            // empty: it failed
    COMPRESSOR_HANDLE h = nullptr;
    SIZE_T n = 0;
    Bytes out(raw.size() + raw.size() / 8 + 4096);
    if (!CreateCompressor(COMPRESS_ALGORITHM_XPRESS_HUFF, nullptr, &h)) return {};
    if (!Compress(h, raw.data(), raw.size(), out.data(), out.size(), &n)) n = 0;
    CloseCompressor(h);
    out.resize(n);
    out.shrink_to_fit();
    return out;
}

// The last worlds that went to guests or came from a host, in memory and in <ST2_DIR>\cache: two saves of the same campaign are alike in nine
// parts of ten, also a day later, and only the rest has to go over the line then. Any thread.
struct Known { BlobHead head; Bytes packed; };
struct {
    std::mutex m;
    std::array<std::shared_ptr<const Known>, 4> at;
    std::size_t next = 0;                  // the oldest
} g_known;
Sum16 SumOf(const BlobHead& h) { Sum16 s; std::memcpy(s.data(), h.md5, s.size()); return s; }
fs::path KnownFile(std::size_t i) { return fs::path(Dir()) / L"cache" / (L"world" + std::to_wstring(i) + L".st2"); }
std::shared_ptr<const Known> KnownBy(const Sum16& s) {
    std::lock_guard l(g_known.m);
    for (const auto& k : g_known.at) if (k && SumOf(k->head) == s) return k;
    return nullptr;
}
std::vector<Sum16> KnownSums() {           // the newest first
    std::lock_guard l(g_known.m);
    std::vector<Sum16> all;
    for (std::size_t i = g_known.at.size(); i--;) if (const auto& k = g_known.at[(g_known.next + i) % g_known.at.size()]) all.push_back(SumOf(k->head));
    return all;
}
void Remember(const BlobHead& head, const Bytes& packed) {          // on a worker: it writes a file
    const auto k = std::make_shared<const Known>(head, packed);
    std::lock_guard l(g_known.m);
    for (const auto& o : g_known.at) if (o && SumOf(o->head) == SumOf(head)) return;
    const std::size_t i = std::exchange(g_known.next, (g_known.next + 1) % g_known.at.size());
    g_known.at[i] = k;
    std::error_code ec;
    fs::create_directories(KnownFile(i).parent_path(), ec);
    kept::WriteWhole(KnownFile(i), {{reinterpret_cast<const char*>(&k->head), sizeof k->head}, {reinterpret_cast<const char*>(k->packed.data()), k->packed.size()}});
}

std::shared_ptr<Blob> Unpack(const BlobHead& h, const u8* packed, std::size_t size, std::string& error, const Sum16& from = {}, u32 delta_size = 0) {
    auto b = std::make_shared<Blob>();
    b->head = h;
    b->raw.resize(h.raw);
    bool ok = false;
    if (from == Sum16{}) ok = Expand(packed, size, b->raw);
    else if (const auto k = KnownBy(from); k && delta_size <= 2 * kBuffer) {
        Bytes old(k->head.raw), delta(delta_size);
        ok = Expand(k->packed.data(), k->packed.size(), old) && Expand(packed, size, delta) && ApplyDelta(old, delta, h.raw, b->raw);
    }
    u8 sum[16];
    if (ok) Md5(b->raw.data(), b->raw.size(), sum);
    if (!ok || std::memcmp(sum, h.md5, 16) != 0) { error = ok ? "checksum" : "decompression"; return nullptr; }
    if (b->raw[0x24] != 10) { error = Fmt("save version %u, this game knows 10", b->raw[0x24]); return nullptr; }
    return b;
}
bool Sane(const BlobHead& h) { return h.magic == BlobHead{}.magic && h.raw > kHead && h.raw <= kBuffer; }
// The world in a file of the mod's, or null: a whole file says nothing about whether this game can load it.
std::shared_ptr<Blob> LoadKept(u64 owner, int n, bool old, kept::Head& head, std::string& error) {
    Bytes data;
    const kept::File f = kept::Look(SavesFolder(), owner, n, old, &data);
    head = f.head;
    error = f.is == kept::Is::none ? "it is not there" : f.is == kept::Is::busy ? "another program holds it" : f.is == kept::Is::other ? "it is another version's or another account's" : "it is damaged";
    if (f.is != kept::Is::good || data.size() <= sizeof(BlobHead)) return nullptr;
    const BlobHead h = At<BlobHead>(data.data(), 0);
    const std::shared_ptr<Blob> b = Sane(h) ? Unpack(h, data.data() + sizeof h, data.size() - sizeof h, error) : nullptr;
    // 0.1.0 wrote neither. Going on from such a file never writes over it.
    if (b && old) { head.campaign = IdIn(b->raw.data(), 0x138); head.line = kept::Mix(1, b->raw.data() + 0x148, 16) | 1; head.order = 0; }
    return b;
}

// One world in a file by itself: of the cache, or a spot. False: there is none, or it is none.
bool ReadWorld(const fs::path& path, Known& k) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size <= sizeof k.head || size > kBuffer) return false;
    std::ifstream in(path, std::ios::binary);
    k.packed.resize(static_cast<std::size_t>(size) - sizeof k.head);
    return in.read(reinterpret_cast<char*>(&k.head), sizeof k.head) && in.read(reinterpret_cast<char*>(k.packed.data()), static_cast<std::streamsize>(k.packed.size())) && Sane(k.head);
}

// ---------------------------------------------------------------- host
bool StartSnapshot() {
    void* title = EmptyString.at;
    SaveTitleText(&title);
    static u64 id[2];
    if (Coordinator && *Coordinator) { g_last_type = At<u8>(*Coordinator, 0x220); g_last_slot = At<u8>(*Coordinator, 0x221); }
    const u32 before = At<u32>(Sgs(), 0xA8);
    {
        const Raised ours(g_ours);
        StartSave(Sgs(), kCheckpoint, kMemory, 1, 0, &title, id, nullptr, 3, nullptr);
    }
    StringRelease(&title);
    return At<u32>(Sgs(), 0xA8) > before;
}
// False: what is new for him is not worked out yet, which takes a tenth of a second.
bool SendTo(PlayerId p) {
    WorldHead h{g_blob->head};
    const Bytes* packed = &g_blob->packed;
    for (const Sum16& s : g_knows[p]) {
        const auto known = KnownBy(s);
        if (!known) continue;
        std::shared_ptr<Diff>& d = g_diffs[s];
        if (!d || d->serial != g_blob->head.serial) {
            d = std::make_shared<Diff>();
            d->serial = g_blob->head.serial;
            std::thread([d, known, blob = g_blob] {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                Bytes old(known->head.raw);
                if (Expand(known->packed.data(), known->packed.size(), old)) {
                    const Bytes delta = MakeDelta(old, blob->raw);
                    d->size = static_cast<u32>(delta.size());
                    d->packed = Press(delta);
                }
                d->done = true;
            }).detach();
        }
        if (!d->done) return false;
        if (!d->packed.empty() && d->packed.size() < packed->size()) { packed = &d->packed; h.from = s; h.size = d->size; }
        break;
    }
    Bytes b;
    Writer w(b);
    w.Raw(&h, sizeof h);
    w.Raw(packed->data(), packed->size());
    Log("transfer: world %u to player %u, %zu KB%s", g_blob->head.serial, p, b.size() / 1024, h.size ? ", what is new in it" : "");
    g_sent[p] = g_blob->head.world;
    session::Send(p, kEvSave, std::move(b), Chan::bulk);
    return true;
}
void SendToAll() {
    if (static u32 s_noted = 0; std::exchange(s_noted, g_blob->head.serial) != g_blob->head.serial) std::thread([b = g_blob] { Remember(b->head, b->packed); }).detach();
    std::erase_if(g_waiting, SendTo);
    if (g_waiting.empty()) g_diffs.clear();
}
// A save the game wants waits here for its turn. An entry begun meanwhile is taken for that save, and one of the two is lost.
bool SaveWaits() { return Coordinator && *Coordinator && At<i8>(*Coordinator, 0x130) != -1; }

// Buildings and what was paid for them, orders, the network, the facilities' points, roads, vehicles made by players. Not what changes by
// itself all the time: wear, facts, where things lie.
Sums Sum() {
    const auto mix = [](u64 key, const u8* p, std::size_t n) {
        u64 h = (0xcbf29ce484222325ull ^ key) * 0x100000001b3ull;
        while (n--) h = (h ^ *p++) * 0x100000001b3ull;
        return h ^ h >> 29;
    };
    Sums sums{};                           // each of any order
    for (std::size_t i = 0; i < sums.size(); ++i) {
        const Part& p = kParts[i];
        for (const session::Update& u : session::All(p.type)) {
            if (u.data.size() <= p.field || u.data[p.field].size() < p.bytes) continue;
            const u8* d = u.data[p.field].data();
            if (p.type == kStructure && d[5] && !d[0]) continue;       // it only wore since the load
            if (p.type != kVehicle) sums[i] += mix(u.key, d, p.bytes);
            else if (!(At<u64>(d, 8) | At<u64>(d, 16))) sums[i] += mix(u.key, d + 38, 1);      // number, locator (none: made in play), ..., gone
        }
    }
    return sums;
}
u64 Reasons() {                            // why the game would not save now
    u64 mask = 0;
    const SaveOptions none;
    SaveRefusal(nullptr, &mask, &none);
    return mask;
}
u64 SaveEvery() { return Together() ? kSaveTogether : kSaveEvery; }
u8 Difficulty() { const u8* options = Profile && *Profile ? At<u8*>(*Profile, 0xA0) : nullptr; return !options ? u8{0xFF} : options[1] == 3 && options[0x48] ? u8{4} : options[1]; }
void Began(u64 now, bool own) {            // a snapshot
    if (own) g_auto.Begin(now, Sum(), SaveEvery());
    g_auto.ours = own;
    g_make = Make::running;
    g_make_ms = now;
    g_make_world = World();
}
// The game saves by itself only at certain points of the story, at terminals and in the private room: between them lies easily an hour.
// Once something happened that matters, the mod keeps the world in a file of its own, at a moment where the game would not refuse a save.
void AutoSave(u64 now) {
    auto& a = g_auto;
    if (a.world != World()) { a.world = World(); a.NewWorld(); a.ours = false; }       // another area is still the same world
    if (!g_world.in || !session::Host()) { a.look_ms = now + 20000; return; }                    // the tables fill after a load
    if (a.ours) return;                    // Kept() ends it
    if (a.began.exchange(false)) a.Begin(now, Sum(), SaveEvery());
    if (a.running) {
        if (game::SaveEntryOpen()) return;
        const u8 result = At<u8>(Sgs(), 0x193);
        if (a.End(now, result)) return;
        if (result) LogError("transfer: the game could not save (result %u)", result);
        else Log("transfer: the game dropped its save");
        return;
    }
    if (now < a.look_ms) return;
    a.look_ms = now + 5000;
    a.now = Sum();
    // A new game has no last save at all until the game makes one: after a death it would go back to whatever stands in its memory.
    const bool none = !g_host.own && Coordinator && *Coordinator && At<i8>(*Coordinator, 0x221) == kMemory;
    if (!a.known) { a.Loaded(now, SaveEvery()); if (none) a.next_ms = now + kSaveAgain; }
    if (!a.due(now) && !(none && now >= a.next_ms)) return;
    a.look_ms = now + 1000;                // due: at the first good moment
    a.held = ~0ull;
    for (const unsigned b : {0u, 2u, 3u, 4u, 9u, 10u, 12u, 13u, 30u, 77u}) if (g_world.bit(b)) return;      // a menu, a terminal, a results screen, photo mode
    if (g_world.phase != Phase::world || g_make != Make::idle || !g_waiting.empty() || game::SaveEntryOpen() || SaveWaits()) return;
    a.held = Reasons();
    if (!GoodForOwn(a.held, Together())) return;
    a.held = 0;
    a.next_ms = now + kSaveAgain;                                  // until it really begins
    if (!StartSnapshot()) { Log("transfer: something happened since the last save, but the game refuses one now"); return; }
    Began(now, true);
}
// The mod's own save is over.
void Kept(u64 now, bool ok, const char* why) {
    auto& a = g_auto;
    if (!a.ours) return;                   // another world was loaded meanwhile
    a.ours = false;
    if (!a.End(now, ok ? 1 : 2)) { LogError("transfer: the session could not be saved: %s", why); return; }
    if (g_host.now.spot) return;           // in memory only
    g_host.file_ms = now;
    Log("transfer: the session is saved in session%d.st2", g_host.file);
}

bool HoldBuffer(u8 difficulty) {           // what stands in it is the last save
    const u32 size = At<u32>(Buffer(), 0x1FC);
    if (size > kBuffer - kHead) return false;
    g_host.own = std::make_shared<Bytes>(Buffer(), Buffer() + kHead + size);
    g_host.difficulty = difficulty;
    return true;
}
// Which save was loaded, and which ones the game makes: that is how a state is known to go on from another.
void Follow() {
    if (!Owner()) return;
    const u8* sgs = Sgs();
    if (g_host.look) {
        const u8* load = LoadEntry();
        if (g_pour || (load && At<i32>(load, 0x10) <= 8)) return;
        g_host.look = false;
        const kept::Id id = IdIn(Buffer());
        g_host.title_save = id != kept::Id{};
        // The game puts its newest file into the buffer when it starts, and from then on "the last save" is what the buffer holds. The next
        // copy for a guest goes over it, so it is kept here.
        if (std::exchange(g_host.hold, false) && g_host.title_save) HoldBuffer(0xFF);
        const bool unknown = g_host.now.Loaded(id, g_host.game, NewWorld());
        Log("transfer: the save loaded %s", unknown ? "begins a line of its own" : g_host.now.spot ? "is a spot" : g_host.now.base ? "goes on from a session" : "is known");
        if (unknown) {                     // from now on it is: a second try from the same save belongs to the first
            g_host.game.Add({id, g_host.now.line, 0, 0, PlaySeconds(), 0});
            KeepJournal();
        }
        return;
    }
    // A save the game writes to a file: complete in the buffer, on its way to the disk.
    static kept::Id s_noted{};
    const u8* first = At<u32>(sgs, 0xA8) ? *At<u8**>(sgs, 0xB0) : nullptr;
    if (!first || g_make == Make::running || At<i32>(first, 0x10) != 4) return;
    const kept::Id id = IdIn(Buffer());
    if (id == s_noted) return;
    s_noted = id;
    const bool retry = At<u8>(first, 0x18) == kRetry;         // a retry point is never "the last save"
    if (At<i8>(first, 0x19) == kMemory) {  // the game's own save in memory: a copy for a guest goes over it
        if (retry || !HoldBuffer(Difficulty())) return;
        g_host.now.Made(id);
        return;
    }
    if (!retry) g_host.own.reset();        // the last save is the game's again
    g_host.now.id = id;
    g_host.game.Add({id, g_host.now.line, g_host.now.base, NextOrder(), PlaySeconds(), static_cast<i64>(UnixMs())});
    KeepJournal();
}

// The game's list of its files. 0: empty.
i64 NewestFileMs() {
    u64 best = 0;
    const u8* all = SaveList ? *SaveList : nullptr;
    for (u32 i = 0; all && SaveCount && i < *SaveCount && i < 256; ++i) if (const char* name = At<const char*>(all + 0x40 * i, 0); name && std::strstr(name, "save")) best = std::max(best, At<u64>(all + 0x40 * i, 8));
    return best > 116444736000000000ull ? static_cast<i64>((best - 116444736000000000ull) / 10000) : 0;
}
// In the title: is there a state in the mod's files that is ahead of what the game's Continue leads to?
void Search() {
    if (g_host.found || !session::HostRole() || !Owner() || g_host.look || LoadEntry() || !title::Ready()) return;
    const auto found = g_host.found = std::make_shared<Found>();
    kept::GameNewest game;
    kept::Id campaign{};
    game.there = g_host.title_save;
    if (game.there) {
        const kept::GameSave* known = g_host.game.Find(IdIn(Buffer()));
        campaign = IdIn(Buffer(), 0x138);
        game.order = known ? known->order : 0;
        game.play_s = PlaySeconds();
        game.unix_ms = NewestFileMs();
    }
    std::thread([found, game, campaign, owner = g_host.owner]() mutable {
        std::vector<kept::File> files = kept::List(SavesFolder(), owner);
        for (const kept::File& f : files) if (kept::Fine(f)) SeenOrder(f.head.order);
        for (int at; (at = kept::Newest(files)) >= 0; files.erase(files.begin() + at)) {
            const kept::File& f = files[static_cast<std::size_t>(at)];
            game.same_campaign = f.head.campaign == campaign;
            if (!kept::Ahead(f.head, game)) break;
            std::string error;
            found->in = {f.n, f.head};
            found->blob = LoadKept(owner, f.n, false, found->in.head, error);
            if (found->blob) break;
            LogError("transfer: session%d.st2 cannot be loaded: %s", f.n, error.c_str());
        }
        // The files of 0.1.0 do not say whose they are: one counts only when the game's save is of the same campaign, and nothing newer is there.
        if (!found->blob && game.there && kept::Newest(files) < 0) for (const kept::File& f : files) {
            if (!f.old || f.is != kept::Is::good || f.head.unix_ms <= game.unix_ms || game.order) continue;
            kept::Head head;
            std::string error;
            const auto b = LoadKept(owner, f.n, true, head, error);
            if (b && head.campaign == campaign && (!found->blob || head.unix_ms > found->in.head.unix_ms)) { found->in = {-1, head}; found->blob = b; }
        }
        found->done = true;
    }).detach();
}
// Plays on from a file of the mod's.
bool PlayOn(const Stored& from, const std::shared_ptr<Blob>& b) {
    if (!title::Ready()) return false;
    g_host.own = std::shared_ptr<const Bytes>(b, &b->raw);
    g_host.difficulty = b->head.difficulty;
    g_host.now.own[IdIn(b->raw.data())] = {from.head.line, from.head.order};
    if (!QueueLoad(kCheckpoint, static_cast<u8>(kMemory), kContinue)) return false;
    g_host.file = from.n;
    return true;
}

void HostFrame() {
    if (!*game::GameModule) return;        // the first frames
    const u64 now = NowMs();
    Pour();
    Follow();
    AutoSave(now);
    if (g_host.spot && now - g_host.spot_ms > 20000) { LogError("transfer: the game did not start to load the spot"); g_host.spot.reset(); }
    static u64 s_waits = 0;
    if (!SaveWaits()) s_waits = 0;
    else if (!s_waits) s_waits = now;
    // A new game, or "continue", begins from the title without asking for a load: what is played after the title is another world.
    static bool s_title = false;
    const bool title = g_world.phase == Phase::title;
    if (title && !s_title) { g_world_id = NewWorld(); g_host.found.reset(); }
    s_title = title;
    if (title) Search();
    if (g_make == Make::idle && !g_waiting.empty()) {
        if (g_blob && g_blob->head.world == World() && now - g_blob_ms < 15000) SendToAll();
        else { g_make = Make::wanted; g_make_ms = g_wanted_ms = now; }
    }
    if (g_make == Make::wanted && !(g_world.in && (g_world.phase == Phase::world || g_world.phase == Phase::room))) g_wanted_ms = now;
    else if (g_make == Make::wanted && !g_make_again.on(now) && !game::SaveEntryOpen() && (!s_waits || now - s_waits > 10000) && GoodForGuests(g_auto.held = Reasons(), now - g_wanted_ms)) {
        const Pause before = g_make_again;
        g_make_again.Failed(now);          // should it end in a fault, the next frame does not run into it again
        const bool began = StartSnapshot();
        g_make_again = before;
        if (began) {
            if (now - g_wanted_ms > 1000) Log("transfer: the copy waited %llu ms for a good moment%s", now - g_wanted_ms, g_auto.held & kBadMoment ? ", and none came" : "");
            Began(now, std::exchange(g_make_own, false));
        } else if (now - g_make_ms > 5000) { g_make_ms = now; LogError("transfer: the game refuses a snapshot; trying again"); }
    } else if (g_make == Make::running && !game::SaveEntryOpen()) {
        // A copy for a guest is not the host's last save. The mod's own is: "load the last save" after a death leads there.
        if (!g_auto.ours && Coordinator && *Coordinator) { At<u8>(*Coordinator, 0x220) = g_last_type; At<u8>(*Coordinator, 0x221) = g_last_slot; }
        const u8* b = Buffer();
        const u32 size = At<u32>(b, 0x1FC);
        if (g_make_world != World() || Spoiled() || At<u8>(Sgs(), 0x193) != 1 || size < 0x1000 || size > kBuffer - kHead) {
            LogError("transfer: snapshot failed (result %u, size %u%s)", At<u8>(Sgs(), 0x193), size, g_make_world != World() ? ", another world" : "");
            if (g_make_world == World()) g_make_again.Failed(now);
            g_make = g_waiting.empty() ? Make::idle : Make::wanted;
            Kept(now, false, "the game failed");
            return;
        }
        auto blob = std::make_shared<Blob>();
        blob->raw.assign(b, b + kHead + size);
        blob->head.serial = ++g_serial;
        blob->head.world = g_make_world;
        blob->head.difficulty = Difficulty();
        Log("transfer: snapshot %u, %u KB, %llu ms", g_serial, size / 1024, now - g_make_ms);
        g_make = Make::packing;
        g_make_ms = now;
        std::shared_ptr<Stored> to;
        const kept::Id id = IdIn(b);
        kept::Now from;
        if (g_auto.ours) {
            // At once the last save: he may die while the worker still packs. A copy, because the worker writes into its own.
            g_host.own = std::make_shared<Bytes>(blob->raw);
            g_host.difficulty = blob->head.difficulty;
            g_host.now.Made(id);
            if (!g_host.now.spot && Owner()) {
                to = std::make_shared<Stored>();
                to->head.order = NextOrder();
                to->head.unix_ms = static_cast<i64>(UnixMs());
                to->head.campaign = IdIn(b, 0x138);
                to->head.play_s = PlaySeconds();
                to->head.area = g_world.area;
                from = g_host.now;
            } else if (!g_host.now.spot) LogError("transfer: Steam does not say whose save this is: it stays in memory");
        }
        g_host.writing = to;
        Work([blob, to, from, owner = g_host.owner](std::string& error) -> std::shared_ptr<Blob> {
            u8 sum[16];
            Md5(blob->raw.data() + kHead, blob->raw.size() - kHead, sum);
            sum[0] ^= 6;
            std::memcpy(blob->raw.data() + 0x1EC, sum, 16);
            blob->head.raw = static_cast<u32>(blob->raw.size());
            Md5(blob->raw.data(), blob->raw.size(), blob->head.md5);
            blob->packed = Press(blob->raw);
            const std::size_t n = blob->packed.size();
            if (!n) { error = "compression failed"; return nullptr; }
            if (to) {
                std::string body(reinterpret_cast<const char*>(&blob->head), sizeof blob->head);
                body.append(reinterpret_cast<const char*>(blob->packed.data()), n);
                to->n = kept::Store(SavesFolder(), owner, from, to->head, body);
                if (to->n < 0) error = "the file cannot be written";
                else SeenOrder(to->head.order);
            }
            return blob;
        });
        g_make_id = id;
    } else if (g_make == Make::packing && !g_working) {
        std::shared_ptr<Blob> b;
        std::string error;
        { std::lock_guard l(g_work_mutex); b.swap(g_worked); error.swap(g_work_error); }
        g_make = Make::idle;
        const std::shared_ptr<Stored> to = std::exchange(g_host.writing, nullptr);
        if (to && to->n >= 0) {            // what is played may be something else by now: Stored knows
            g_host.now.Stored(g_make_id, {to->head.line, to->head.order});
            g_host.file = to->n;
        }
        Kept(now, b && error.empty() && (to || g_host.now.spot), error.empty() ? "whose save it is, is not known" : error.c_str());
        if (!b) { LogError("transfer: %s", error.c_str()); g_make_again.Failed(now); return; }
        g_make_again.Well();
        if (g_host.own && IdIn(g_host.own->data()) == g_make_id) g_host.own = std::shared_ptr<const Bytes>(b, &b->raw);       // one in memory is enough
        g_blob = b;
        g_blob_ms = now;
        Log("transfer: packed to %zu KB in %llu ms", b->packed.size() / 1024, now - g_make_ms);
        if (b->head.world != World()) return;                      // for the guests a copy of what is played now is made
        SendToAll();
    }
}

// ---------------------------------------------------------------- guest
// The host sits in his menu, does not take this player any more, or is gone: then this game goes back to its menu too, and waits there.
void ToTheMenu(u64 now) {
    static u64 s_well = 0;                 // when there was no reason to
    const bool refused = session::Refused() != RejectReason::none;
    const u64 patience = session::Up() ? HostPhase() == Phase::title ? 1000 : 0 : refused ? 5000 : session::HostClosed() ? 10000 : 60000;
    if (!g_world.in || !patience) s_well = now;
    if (now - s_well <= patience) return;
    if (g_take == Take::unpacking || g_take == Take::queued || g_take == Take::loading) return;
    if (game::LoadBusy() || game::SaveEntryOpen()) return;
    s_well = now;
    const bool ok = [] { const Raised back(g_sent_back); return title::Return(); }();
    if (ok) Log("transfer: back to the menu: %s", session::Up() ? "the host is in his" : refused ? "the host refuses this player" : "the host is gone");
}
// Whether what arrived is what the host plays now, as far as that is known. After a lost line only the whole table says so.
bool StillPlayed(u64 now) {
    if (g_back_ms && !(session::Synced() && g_host_world) && now < g_back_ms + 30000) return false;
    g_back_ms = 0;
    if (!g_host_world || g_host_world == g_blob->head.world) return true;
    Log("transfer: the host plays another world by now");
    Go(Take::none);
    return false;
}
const u8* Pages() { return UIManager && *UIManager && **UIManager ? At<u8*>(**UIManager, 0x19B8) : nullptr; }
// The map and all of the ring terminal lie on page 2, photo mode is page 0x2A. A guest's load may shut these. A page that a script opened, as the
// delivery terminal, it may not: the script goes on from it without a choice and the game crashes, or its lock stays in the next world.
bool RingOpen() {
    const u8* pages = Pages();
    return session::GuestRole() && pages && At<u8>(pages, 0x18) && At<i32>(pages, 0x50) > 0 && (At<u8>(pages, 0x30) == 0x02 || At<u8>(pages, 0x30) == 0x2A);
}
// Orders and some other pages end the view behind them only when the player leaves them himself. Shut by the load it goes on, and the load waits for it.
void EndView() {
    static u64 s_next = 0;
    const u8* pages = Pages();
    if (!pages || !(At<u16>(pages, 0x64) & 0x1000) || At<u8>(pages, 0x13A) != 1 || NowMs() < s_next) return;
    s_next = NowMs() + 500;
    SubspaceEnd(4);
}
void GuestFrame() {
    const u64 now = NowMs(), since = now - g_take_ms;
    ToTheMenu(now);
    if (session::Up() && g_epoch != session::Epoch()) {
        // Back after a lost line: what was missed comes with the objects, the world stays. Only an unfinished arrival starts over.
        g_epoch = session::Epoch();
        g_back_ms = now;
        g_ask_again.Now();
        if (g_take == Take::asked) Go(Take::none);
    }
    // A load that began ends without a line as well: only then the way back to the menu is open.
    switch (g_take) {
        case Take::none:
        case Take::asked:
            if (!session::Up() || g_left || g_ask_again.on(now)) break;
            if (g_take == Take::asked && since < 60000) break;
            if (game::StateId() < 4 || game::LoadBusy()) break;
            {
                Bytes have;                // the worlds that are here
                if (!g_whole) for (const Sum16& s : KnownSums()) have.insert(have.end(), s.begin(), s.end());
                session::Send(kHost, kEvSaveAsk, std::move(have));
            }
            g_back_ms = 0;
            Go(Take::asked);
            break;
        case Take::unpacking: {
            if (g_working) break;
            std::string error;
            std::shared_ptr<Blob> b;
            { std::lock_guard l(g_work_mutex); b.swap(g_worked); error.swap(g_work_error); }
            if (!b && !std::exchange(g_whole, true)) {
                Log("transfer: what is new in the host's world does not fit to what is here (%s): all of it, please", error.c_str());
                Go(Take::none);
                break;
            }
            if (!b) {                      // the next one is most likely the same, and costs everybody's line as much
                LogError("transfer: the host's world is damaged: %s. The next one in %llu s", error.c_str(), g_ask_again.Failed(now) / 1000);
                Go(Take::none);
                break;
            }
            g_blob = b;
            g_whole = false;
            Go(Take::have);
            break;
        }
        case Take::have:
            if (!session::Up() || !StillPlayed(now)) break;
            if (game::StateId() < 4 || game::LoadBusy() || game::SaveEntryOpen()) break;
            if (g_world.phase != Phase::title && !g_world.in && since < 20000) break;
            if (QueueLoad(kCheckpoint, static_cast<u8>(kMemory), kContinue)) { ++g_tries; Go(Take::queued); }
            break;
        case Take::queued:
            EndView();
            if (since > 20000) {
                LogError("transfer: the game did not start to load (try %u)", g_tries);
                if (g_tries < 4) Go(Take::have);
                else { g_tries = 0; g_ask_again.Failed(now); Go(Take::none); }
            }
            break;
        case Take::loading:
            if (g_world.in && since > 2000) { g_tries = 0; g_loaded_world = g_blob ? g_blob->head.world : 0; g_ask_again.Well(); Go(Take::done); }
            else if (since > 180000) { LogError("transfer: the world does not finish loading"); g_ask_again.Failed(now); Go(Take::none); }
            break;
        case Take::done:
            if (session::Up() && g_host_world && g_host_world != g_loaded_world) { Log("transfer: the host plays another world now"); g_tries = 0; Go(Take::none); }
            break;
    }
}
}  // namespace

bool QueueLoad(u8 type, u8 slot, u8 reason) {
    if (!UIManager || !*UIManager || !**UIManager) return false;
    if (g_world.phase == Phase::title && !title::Leave()) return false;
    Log("load asked for: type %u slot %u reason %u", type, slot, reason);
    // The menus' way shuts the pages first, and does nothing without one. The other one waits for the world's clock, which stands while the map is open.
    // Once that one waits it is left at it: it would load a second time later.
    if (g_world.in && static_cast<i8>(slot) == kMemory && (g_waits || !RingOpen())) { g_waits = true; ReloadLastFade(0.4f, reason); return true; }
    UIQueueLoad(**UIManager, type, slot, reason, 0);
    return true;
}
bool Setup() {
    if (const auto m = bind::Missing("transfer"); !m.empty()) { LogError("transfer: %zu functions not found (%s ...)", m.size(), m[0].c_str()); return false; }
    g_hooks = hook::Install(StartSave, &OnSave, &o_save) && hook::Install(RequestLoad, &OnLoad, &o_load) && hook::Install(SaveGameExists, &OnExists, &o_exists) && hook::Install(GameOver_LoadSave, &OnOver, &o_over);
    session::OnEvent(kEvSaveAsk, false, [](PlayerId from, Reader& r) {
        if (!session::HostRole()) return;
        std::vector<Sum16>& knows = g_knows[from];
        knows.clear();
        while (knows.size() < 8 && r.left() >= sizeof(Sum16)) knows.push_back(r.Pod<Sum16>());
        // He asks once a minute until he has it. Over a slow line the copy may still be on its way: a second one would only hold it up.
        if (const std::size_t left = session::BulkLeft(from); left && g_sent[from] == World()) {
            Log("transfer: player %u asks for the world, %zu KB of it are still on their way", from, left / 1024);
            return;
        }
        Log("transfer: player %u asks for the world", from);
        if (std::find(g_waiting.begin(), g_waiting.end(), from) == g_waiting.end()) g_waiting.push_back(from);
    });
    session::OnEvent(kEvSave, true, [](PlayerId, Reader& r) {
        const WorldHead w = r.Pod<WorldHead>();
        const BlobHead h = w.head;
        if (!r.ok() || !Sane(h)) { LogError("transfer: not a world"); return; }
        if (g_take != Take::asked || g_working) { Log("transfer: world %u was not asked for", h.serial); return; }
        const std::size_t n = r.left();
        const u8* p = r.Take(n);
        auto packed = std::make_shared<Bytes>(p, p + n);
        if (n && Spoiled()) (*packed)[n / 2] ^= 0x55;
        Log("transfer: world %u arrived, %zu KB after %llu ms", h.serial, n / 1024, NowMs() - g_take_ms);
        Go(Take::unpacking);
        g_whole |= w.from == Sum16{};      // asked for all of it and got a part again: damaged as well, with the pause
        Work([w, packed](std::string& error) {
            auto b = Unpack(w.head, packed->data(), packed->size(), error, w.from, w.size);
            if (b) Remember(w.head, w.from == Sum16{} ? *packed : Press(b->raw));
            return b;
        });
    });
    std::thread([] {
        fs::file_time_type newest{};
        for (std::size_t i = 0; i < g_known.at.size(); ++i) {
            std::error_code ec;
            Known k;
            if (!ReadWorld(KnownFile(i), k)) continue;
            const auto time = fs::last_write_time(KnownFile(i), ec);
            std::lock_guard l(g_known.m);
            if (g_known.at[i]) continue;
            g_known.at[i] = std::make_shared<const Known>(std::move(k));
            if (time > newest) { newest = time; g_known.next = (i + 1) % g_known.at.size(); }
        }
    }).detach();
    return g_hooks;
}
void Frame() {
    if (!g_hooks) return;
    if (session::GuestRole()) GuestFrame();
    else {
        HostFrame();
        g_searching = session::HostRole() && !(g_host.found && g_host.found->done);
    }
}
bool InSession() {
    if (!session::GuestRole()) return session::HostRole();
    if (g_take != Take::done) return false;
    // Back after a lost line: which world the host plays by now is known only once the whole table is here.
    return !session::Up() || (session::Synced() && (!g_host_world || g_host_world == g_loaded_world));
}
bool Snapshot() {
    if (g_make != Make::idle || !g_hooks) return false;
    g_make = Make::wanted;
    g_make_ms = g_wanted_ms = NowMs();
    g_make_own = !session::GuestRole();
    return true;
}
bool Load(std::string& why) {
    if (session::GuestRole() ? !g_blob : !g_host.own) { why = "no world held"; return false; }
    if (session::GuestRole()) { Go(Take::have); return true; }
    if (!QueueLoad(kCheckpoint, static_cast<u8>(kMemory), kContinue)) { why = "the menu system is not up"; return false; }
    return true;
}
bool Keep(const std::string& path, std::string& why) {
    if (const char* no = NotKept({session::HostRole(), g_make != Make::idle, g_blob != nullptr, g_blob && g_blob->head.world == World()})) { why = no; return false; }
    const fs::path to = Wide(path);
    if (!to.is_absolute()) { why = "the path must be absolute"; return false; }
    std::error_code ec;
    if (fs::exists(to, ec)) {              // over a spot, but not over a session or a save of the game's
        BlobHead h{0};
        std::ifstream(to, std::ios::binary).read(reinterpret_cast<char*>(&h), sizeof h);
        if (!Sane(h)) { why = "there is another file, which is no spot"; return false; }
    }
    if (!kept::WriteWhole(to, {{reinterpret_cast<const char*>(&g_blob->head), sizeof g_blob->head}, {reinterpret_cast<const char*>(g_blob->packed.data()), g_blob->packed.size()}})) { why = "the file cannot be written"; return false; }
    Log("transfer: snapshot %u is kept as a spot", g_blob->head.serial);
    return true;
}
bool From(const std::string& path, std::string& why) {
    const bool making = g_make == Make::running || g_make == Make::packing || (g_make == Make::wanted && g_make_own);
    if (const char* no = NotFrom({session::HostRole(), g_world.in || title::Ready(), making, game::LoadBusy() || game::SaveEntryOpen(), SaveWaits(), g_host.now.spot, g_host.spot != nullptr})) { why = no; return false; }
    const fs::path from = Wide(path);
    if (!from.is_absolute()) { why = "the path must be absolute"; return false; }
    Known k;
    if (!ReadWorld(from, k)) { why = "there is no spot in this file"; return false; }
    const std::shared_ptr<Blob> b = Unpack(k.head, k.packed.data(), k.packed.size(), why);
    if (!b) { why = "the spot cannot be used: " + why; return false; }
    g_host.spot = b;                       // before the load is asked for: the game looks whether there is a save
    g_host.spot_ms = NowMs();
    if (!QueueLoad(kCheckpoint, static_cast<u8>(kMemory), kContinue)) { g_host.spot.reset(); why = "the menu system is not up"; return false; }
    Log("transfer: back to a spot");
    return true;
}
// The game has ten autosaves and writes over the oldest, the mod goes over its own file, and the launcher copies only what is there before a start.
bool KeepLoaded(std::string& file) {
    const u8* b = *game::GameModule ? Buffer() : nullptr;      // no save is made while a load is under way
    const u32 size = b ? At<u32>(b, 0x1FC) : 0;
    const kept::Id id = b ? IdIn(b) : kept::Id{};
    if (size < 0x1000 || size > kBuffer - kHead || id == kept::Id{}) return false;
    file = "before-";
    for (const u8 x : id) file += Fmt("%02x", x);
    file += ".st2";
    const fs::path to = SavesFolder() / file;
    Known k;
    if (ReadWorld(to, k)) return true;
    const Bytes raw(b, b + kHead + size);
    k.head = {};
    k.head.raw = static_cast<u32>(raw.size());
    Md5(raw.data(), raw.size(), k.head.md5);
    k.packed = Press(raw);
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    if (k.packed.empty() || !kept::WriteWhole(to, {{reinterpret_cast<const char*>(&k.head), sizeof k.head}, {reinterpret_cast<const char*>(k.packed.data()), k.packed.size()}})) return false;
    Log("transfer: the save being loaded is kept in %s", file.c_str());
    return true;
}
void Spoil(int copies) { g_spoil = copies; }
bool StartKept(const std::string& ref) {
    int n = 0;
    bool old = false;
    if (session::GuestRole() || !kept::ParseRef(ref, n, old)) return true;
    const u64 owner = Owner();
    if (!owner) return false;
    Stored from;
    std::string error;
    const std::shared_ptr<Blob> b = LoadKept(owner, n, old, from.head, error);
    if (!b) { LogError("transfer: the save of the session cannot be loaded: %s", error.c_str()); return true; }    // the game's menu is there to choose another
    from.n = old ? -1 : n;
    SeenOrder(from.head.order);
    return PlayOn(from, b);
}
bool Searching() { return g_searching; }
bool SessionAhead() { return g_host.found && g_host.found->done && g_host.found->blob && g_world.phase == Phase::title; }
bool HasGameSave() { return g_host.title_save; }
bool PlaySession() { return SessionAhead() && PlayOn(g_host.found->in, g_host.found->blob); }
u64 Player() { return Owner(); }
u64 World() {
    if (session::GuestRole()) return g_take == Take::done ? g_loaded_world : 0;
    if (!g_world_id) g_world_id = NewWorld();
    return g_world_id;
}
u64 HostCampaign() {                               // the buffer holds the save that was loaded or written last, a copy for a guest too
    const u8* b = session::HostRole() && g_world.in ? Buffer() : nullptr;
    const kept::Id id = b ? IdIn(b, 0x138) : kept::Id{};
    return id == kept::Id{} ? 0 : kept::Mix(1, id.data(), id.size()) | 1;
}
u64 Campaign() {
    if (!session::GuestRole() || !World() || !g_blob || g_blob->raw.size() < 0x148) return 0;
    return kept::Mix(1, g_blob->raw.data() + 0x138, 16) | 1;
}
void HostPlays(u64 world) { if (std::exchange(g_host_world, world) != world) g_ask_again.Now(); }      // another world may do
static PresenceWire HostNow() {
    session::Update u;
    if (!session::Get(MakeKey(kPresence, MadeId(kHost, 0)), u) || u.data.empty() || u.data[0].size() != sizeof(PresenceWire)) return {};
    return At<PresenceWire>(u.data[0].data(), 0);
}
Phase HostPhase() { return static_cast<Phase>(HostNow().phase); }
bool HostBegins() { return HostNow().flags & kNewGame; }
title::Coming Arrival() {
    using title::Coming;
    switch (g_take) {
        case Take::none: return g_ask_again.on(NowMs()) ? Coming::useless : Coming::none;
        case Take::asked: return Coming::asked;
        case Take::unpacking: case Take::have: return Coming::unpacking;
        case Take::queued: case Take::loading: return Coming::loading;
        default: return Coming::there;
    }
}
bool Left() { return g_left; }
void Rejoin() { g_left = false; }
void AskAgain() { if (g_take == Take::done) Go(Take::none); }
std::string Describe() {
    static const char* const make[] = {"idle", "wanted", "running", "packing"};
    Json j;
    j.Str("make", make[static_cast<int>(g_make)]).Str("take", kTake[static_cast<int>(g_take)]).Int("serial", g_blob ? g_blob->head.serial : 0);
    if (session::HostRole()) {
        std::string what;
        for (std::size_t i = 0; i < g_auto.now.size() && g_auto.unsaved(); ++i) if (g_auto.now[i] != g_auto.disk[i]) what += (what.empty() ? "" : " ") + std::string(kParts[i].name);
        j.Bool("unsaved", g_auto.unsaved()).Str("unsaved_in", what).Int("saved_s", g_auto.saved_ms ? static_cast<long long>((NowMs() - g_auto.saved_ms) / 1000) : -1).Str("save_held_by", Fmt("%llx", g_auto.held));
        j.Str("spot", g_host.spot ? "coming" : g_host.now.spot ? "played" : "");
        j.Str("kept", g_host.file >= 0 && !g_host.now.spot ? Fmt("session%d.st2", g_host.file) : "").Int("kept_s", g_host.file_ms ? static_cast<long long>((NowMs() - g_host.file_ms) / 1000) : -1).Bool("session_ahead", SessionAhead());
    }
    j.Int("raw", g_blob ? static_cast<long long>(g_blob->raw.size()) : 0).Int("packed", g_blob ? static_cast<long long>(g_blob->packed.size()) : 0);
    return j.Fields();
}

} // namespace st2::transfer
