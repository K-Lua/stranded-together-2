// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The other players on the map, and their own markers and routes on the map and in the HUD. Research: docs/re/nametag.md 9 and 14.
//
// Nothing of it is ever a marker of the game: those are written into the save, and only five of them fit. Every time the game collects its
// icons ours are added, without a marker behind them. The two places that ask for the marker, the picture and the title, are answered here.
#include <memory>
#include <mutex>

#include "../../core/node.hpp"
#include "../hook.hpp"
#include "../json.hpp"
#include "../name_text.hpp"
#include "../world.hpp"
#include "map_rules.hpp"
#include "players.hpp"
#include "players_status.hpp"

namespace st2 {
namespace {
using namespace map;

bind::Fn<void(u8* widget)> CollectIcons{"map", "MarkerIcons_Rebuild"};
bind::Fn<bool(u8* widget, u16 icon, const float* pos, u8* marker, u64 zero, u64 id, u8 kind, u8 priority, u16 as)> AddIcon{"map", "MarkerIcons_Add"};
bind::Fn<void(u8* info, char** title, char** second, void** a, void** b, u8 c)> BuildTitle{"map", "Marker_BuildTitle"};
bind::Fn<char**(char** to, char* const* from)> CopyString{"map", "String_Copy"};
bind::Fn<void(char** to, const char* text, i32 length)> SetString{"map", "String_AssignBuffer"};
// Names of their own: a part that is not found after an update of the game leaves the others alone.
bind::Var<u8*> Markers{"map_pins", "MarkerManagerPtr"};
bind::Fn<u8*(u8* manager, u8 type, u64 id)> FindMarker{"map_pins", "MarkerManager_Find"};
bind::Fn<bool(u8 bit)> UiMode{"map_pins", "UiMode_Has"};
bind::Fn<float(u8* widget, i32 slot)> IconSize{"map_scan", "MarkerIcon_Size"};
bind::Fn<void(u8* hud, u8* tick)> HandFocus{"map_scan", "MarkerHud_Focus"};
bind::Fn<void(u8* compass, float dt)> Compass{"map_compass", "Compass_Tick"};
bind::Fn<char**(u8* marker, char** out)> MarkerName{"map_compass", "Marker_Name"};
struct alignas(16) Piece { float from[4], to[4], look[4]; };
struct Pieces { i32 count, capacity; const Piece* data; };
bind::Fn<u8*()> MapData{"map_lines", "MapData_Get"};
bind::Fn<void(u8* lines, float dt)> UpdateLines{"map_lines", "MapLines_Update"};
bind::Fn<void(u8* lines, i32 slot, const Pieces* pieces)> DrawLine{"map_lines", "MapLines_Draw"};
bind::Fn<void(u8* manager)> RebuildGround{"map_ground", "MarkerLines_Rebuild"};
decltype(RebuildGround)::Ptr o_ground;
decltype(CollectIcons)::Ptr o_icons;
decltype(BuildTitle)::Ptr o_title;
decltype(FindMarker)::Ptr o_find;
decltype(IconSize)::Ptr o_size;
decltype(HandFocus)::Ptr o_focus;
decltype(Compass)::Ptr o_compass;
decltype(MarkerName)::Ptr o_name;
decltype(UpdateLines)::Ptr o_lines;
decltype(DrawLine)::Ptr o_line;

constexpr u16 kPorterIcon = 0xF9;
constexpr u16 kSelfIcon = 1;                    // taken as this one, an icon keeps its size when the map is zoomed out
constexpr u8 kAlways = 9;                       // from 9 on neither the map's filter nor its zoom hides an icon
constexpr u64 kMarkersHidden = 0x100020;        // of the second word of the game's state bits: it hides the player's own ones then
constexpr i32 kLineSlots = 96;
constexpr u32 kFar = 0x200, kFake = 0x300;      // test players; below them: player numbers

// ---- what is wanted: made by the game's thread, read by the HUD's jobs
struct Blip { u32 who; u16 area; float pos[4]; char* title; };
struct Titled { Pin pin; char* title; };
struct Shown { std::vector<Titled> map, hud; std::vector<std::vector<PinWire>> lines; };
using ByArea = std::map<u16, Shown>;
struct Picture { u16 now = kNowhere; bool hidden = false; std::vector<Blip> blips; std::shared_ptr<const ByArea> pins; };
std::mutex g_mutex;
std::shared_ptr<const Picture> g_picture = std::make_shared<Picture>();
std::atomic<u64> g_beat{0};                     // of Before: if the feature was stopped, its last picture must not stay
std::shared_ptr<const Picture> Now() {
    static const auto nothing = std::make_shared<const Picture>();
    if (NowMs() - g_beat >= 3000) return nothing;
    std::lock_guard l(g_mutex);
    return g_picture;
}

struct Part { const char* name; std::atomic<bool> ready{false}, on{false}; };
Part g_players{"players"}, g_pins{"pins"}, g_hud{"pins_hud"}, g_compass{"compass"}, g_lines{"lines"}, g_ground{"ground"};
template <class F> void Run(std::initializer_list<Part*> parts, const char* what, F&& f) {
    if (!Guarded(what, f)) for (Part* p : parts) p->ready = p->on = false;
}

struct Stats {                                  // for "map state"
    std::atomic<u32> blips{0}, pins{0}, hud{0}, refused{0}, titles{0}, pictures{0}, lines{0}, after{0}, middle{0}, compass{0};
    std::atomic<u32> icon_thread{0}, title_thread{0}, find_thread{0}, line_thread{0}, compass_thread{0};
    std::atomic<u32> mode{0}, shown{0}, flags{0}, bits{0}, items{0}, line_area{0}, slot{0}, points{0};
} g_stats;

// The engine's strings are counted, and the map may hold one for long: each text is made once and stays. Game thread.
char* TitleOf(const std::string& text) {
    static std::map<std::string, char*> made;
    char*& s = made[text];
    if (!s) SetString(&s, text.data(), static_cast<i32>(text.size()));
    return s;
}

// ---- the hooks
const Shown* In(const Picture& p, u16 area) {
    if (!p.pins) return nullptr;
    const auto s = p.pins->find(area);
    return s == p.pins->end() ? nullptr : &s->second;
}
// When the game leaves out the player's own markers, the others' go as well.
bool Hidden(const Picture& p) { return p.hidden || UiMode(0x16) || At<u8>(*Markers, 0x763C + kOwnMarker) & 1; }
void AddPins(u8* widget, const std::vector<Titled>& pins, u8 flag, u8 priority, std::atomic<u32>& count) {
    for (const auto& [pin, title] : pins) {
        if (!(pin.point.flags & flag)) continue;
        alignas(16) const float at[4] = {pin.point.pos[0], pin.point.pos[1], pin.point.pos[2], pin.point.pos[2]};
        ++(AddIcon(widget, kMarkerIcon, at, nullptr, 0, pin.id(), 0, priority, 0) ? count : g_stats.refused);
    }
}
// After a scan the player's own markers stay in the HUD until a timer has run out. The game asks the marker behind an icon whether that timer is its own.
bool AfterScan(const u8* data) { return data && At<u32>(data, 0x108) == 1 && At<float>(data, 0x114) > 0; }
// All icons are collected anew every time, for the HUD and for the map.
void OnIcons(u8* widget) {
    o_icons(widget);
    const auto p = Now();
    const u32 bits = At<u32>(widget, 0x10);
    const u8 chosen = bits >> 9 & 1 ? 10 : 0;   // what the game gives the player's own in some views, or the cursor would pass them by
    if (!(bits >> 7 & 1)) {
        if (g_hud.on) Run({&g_hud}, "map pins in the HUD", [&] {
            const Shown* s = In(*p, p->now);
            if (!s || Hidden(*p) || UiMode(0x2C)) return;
            // Without a marker no icon is let in then, but with this bit every distance is; only a scan sets it otherwise.
            const u32 always = bits & 0x10 || !o_size || !AfterScan(At<u8*>(widget, 0)) ? 0 : 0x10;
            At<u32>(widget, 0x10) |= always;
            AddPins(widget, s->hud, kInHud, chosen, g_stats.hud);
            At<u32>(widget, 0x10) &= ~always;
            if (always) ++g_stats.after;
        });
        return;
    }
    u8* data = At<u8*>(widget, 8);
    u8* region = At<u8*>(data, 0x448);
    const u8 mode = At<u8>(data, 0x20);
    const u16 area = region ? At<u16>(region, 0x20) : p->now;
    g_stats.icon_thread = GetCurrentThreadId();
    g_stats.mode = mode;
    g_stats.shown = area;
    g_stats.flags = At<u32>(data, 0x24);
    g_stats.bits = bits;
    if (area == kNowhere || !ModeHasIcons(mode, At<u32>(data, 0x30))) return;
    if (g_players.on && !(bits >> 10 & 1)) Run({&g_players}, "map players", [&] {     // that bit: a view without the player himself
        for (const Blip& b : p->blips) {
            if (b.area != area) continue;
            alignas(16) float at[4];
            std::copy_n(b.pos, 4, at);
            ++(AddIcon(widget, kPorterIcon, at, nullptr, 0, PlayerIcon(b.who), 0, std::max(chosen, kAlways), kSelfIcon) ? g_stats.blips : g_stats.refused);
        }
    });
    if (g_pins.on) Run({&g_pins}, "map pins", [&] {
        const Shown* s = In(*p, area);
        if (s && !Hidden(*p)) AddPins(widget, s->map, kOnMap, chosen, g_stats.pins);
    });
    g_stats.items = At<u32>(widget, 0xA0);
}
// The icons of one widget, by their places in it.
u8* Icon(u8* widget, std::size_t slot) { return At<u8*>(widget, 0xB8 + slot * 8); }
bool Ours(const u8* icon) { return icon && At<u16>(icon, 4) == kMarkerIcon && IsPin(At<u64>(icon, 8)); }
float OnSize(u8* widget, i32 slot) {
    static u8 marker[kMarkerSize];                          // one of the player's own, as far as its size goes
    marker[0x28] = kOwnMarker;
    u8* icon = At<u32>(widget, 0x10) >> 7 & 1 ? nullptr : Icon(widget, static_cast<std::size_t>(slot));
    if (!Ours(icon) || At<u8*>(icon, 0x10)) return o_size(widget, slot);
    At<u8*>(icon, 0x10) = marker;
    const float size = o_size(widget, slot);
    At<u8*>(icon, 0x10) = nullptr;
    return size;
}
// What is in the middle of the screen, for the scanner: "Remove Marker" and the routes are for the player's own only.
void OnFocus(u8* hud, u8* tick) {
    if (At<u16>(hud, 0x3AD28) == kMarkerIcon && !At<u8*>(hud, 0x3AD20)) Run({&g_hud}, "map pin in the middle", [&] {
        const u8* own = OwnInMiddle(hud + 0x1B0);
        u8* marker = own ? o_find(*Markers, kOwnMarker, At<u64>(own, 0)) : nullptr;
        At<u16>(hud, 0x3AD28) = marker ? kMarkerIcon : u16{0};
        At<u8*>(hud, 0x3AD20) = marker;
        if (marker) std::memcpy(hud + 0x3AD30, own + 0x50, 16);
        ++g_stats.middle;
    });
    o_focus(hud, tick);
}
// The compass and "Jump to Marker" take icons that have a marker, and look it up once more in the manager's list. While the compass works ours have one,
// and stand in the list on places of the player's own that are free: never in his table, which is what a save holds and what an arrival clears.
struct Lent {
    std::vector<std::pair<u8**, u8*>> places;
    u8* widget = nullptr;
    void Back() {
        for (const auto& [place, was] : places) *place = was;
        const std::size_t n = widget ? At<u16>(widget, 0x8B8) : 0;
        for (std::size_t i = 0; i < n; ++i) if (u8* icon = Icon(widget, i); Ours(icon)) At<u8*>(icon, 0x10) = nullptr;
    }
};
void OnCompass(u8* compass, float dt) {
    Lent lent;
    if (g_compass.on && At<u8>(compass, 0x2360) && At<u8*>(compass, 0x2450)) Run({&g_compass}, "map pins on the compass", [&] {
        // By id, and for good: the compass keeps what it was shown.
        struct alignas(16) Marker { u8 at[kMarkerSize]; };
        static std::map<u64, std::unique_ptr<Marker>> markers;
        u8* m = *Markers;
        const i32 first = At<i32>(m, 0x75A8), count = At<i32>(m, 0x7530);
        if (first < 0 || count <= 0 || count > 100) return;
        u8** list = &At<u8*>(m, 0x20 + static_cast<std::size_t>(first) * 8);
        i32 place = count;                                  // from the end: the game takes the first free one of a group
        lent.widget = At<u8*>(compass, 0x2450);
        for (std::size_t i = 0, n = At<u16>(lent.widget, 0x8B8); i < n; ++i) {
            u8* icon = Icon(lent.widget, i);
            if (!Ours(icon)) continue;
            do --place; while (place >= 0 && At<u8>(list[place], 0x30) & 1);
            if (place < 0) break;
            auto& marker = markers[At<u64>(icon, 8)];
            if (!marker) marker = std::make_unique<Marker>();
            StandIn(marker->at, list[place], At<u64>(icon, 8), &At<float>(icon, 0x30));
            lent.places.emplace_back(&list[place], list[place]);
            list[place] = marker->at;
            At<u8*>(icon, 0x10) = marker->at;
            ++g_stats.compass;
        }
        g_stats.compass_thread = GetCurrentThreadId();
    });
    o_compass(compass, dt);
    if (lent.widget) Run({&g_compass}, "map pins off the compass", [&] { lent.Back(); });
}
char* PinTitle(const Picture& p, u64 id) {
    if (p.pins) for (const auto& [area, s] : *p.pins)
        for (const auto* list : {&s.map, &s.hud}) for (const Titled& t : *list) if (t.pin.id() == id) return t.title;
    return nullptr;
}
// The compass asks the marker for its name.
char** OnName(u8* marker, char** out) {
    const u64 id = At<u64>(marker, 0x20);
    bool named = false;
    if (IsPin(id)) Run({&g_compass}, "map name of a pin", [&] {
        const auto p = Now();
        char* text = PinTitle(*p, id);
        if (!text) return;
        *out = nullptr;                         // it holds no string yet
        SetString(out, text, static_cast<i32>(std::strlen(text)));
        named = true;
        ++g_stats.titles;
    });
    return named ? out : o_name(marker, out);
}
void OnTitle(u8* info, char** title, char** second, void** a, void** b, u8 c) {
    const u16 icon = At<u16>(info, 4);
    const u64 id = At<u64>(info, 8);
    o_title(info, title, second, a, b, c);
    if (!(icon == kPorterIcon && IsPlayer(id)) && !(icon == kMarkerIcon && IsPin(id))) return;
    Run({&g_players, &g_pins, &g_hud}, "map title", [&] {
        const auto p = Now();
        char* text = PinTitle(*p, id);
        for (const Blip& x : p->blips) if (PlayerIcon(x.who) == id) text = x.title;
        if (!text) return;
        CopyString(title, &text);
        ++g_stats.titles;
        g_stats.title_thread = GetCurrentThreadId();
    });
}
// The game asks for a marker's group, index and number to choose the picture of its icon. Only for ids of ours: see Gate.
const u8* Answer(u8*, u8, u64 id) {
    static const auto stand_ins = [] {
        struct Pictures { alignas(16) u8 marker[kGroups * (kLastNumber + 1)][kMarkerSize]{}; } p;
        for (unsigned i = 0; i < std::size(p.marker); ++i) {
            p.marker[i][0x60] = static_cast<u8>(i / 11);
            p.marker[i][0x61] = 1;              // with 0 the number of points in the player's own group would count
            p.marker[i][0x62] = static_cast<u8>(i % 11);
        }
        return p;
    }();
    ++g_stats.pictures;
    g_stats.find_thread = GetCurrentThreadId();
    return stand_ins.marker[PictureOf(id)];
}
bool HookLookup() {
    const Bytes code = Gate(&o_find, reinterpret_cast<const void*>(&Answer));
    void* at = VirtualAlloc(nullptr, code.size(), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!at) return false;
    std::memcpy(at, code.data(), code.size());
    DWORD before;
    return VirtualProtect(at, code.size(), PAGE_EXECUTE_READ, &before) && hook::Install(FindMarker, at, reinterpret_cast<void**>(&o_find));
}

// One slot takes a whole route of ours. The game hides all slots behind its own last one, and a line that is drawn shows its slot again.
thread_local i32 t_free = -1;                   // the first slot the update that is running has not used; -1: none is
void OnLine(u8* lines, i32 slot, const Pieces* pieces) {
    if (t_free >= 0) t_free = std::max(t_free, slot + 1);
    o_line(lines, slot, pieces);
}
void OnLines(u8* lines, float dt) {
    t_free = 0;
    o_lines(lines, dt);
    i32 slot = std::exchange(t_free, -1);
    if (!g_lines.on) return;
    Run({&g_lines}, "map lines", [&] {
        u8* data = MapData();
        const u8 mode = data ? At<u8>(data, 0x20) : u8{0};
        if (!data || !(At<u32>(data, 0x24) & 8) || !ModeHasIcons(mode, At<u32>(data, 0x30))) return;
        const u16 area = At<u16>(data, mode == 4 && At<u32>(data, 0x24) & 0x10 ? 0x4B2 : 0x462);
        g_stats.line_thread = GetCurrentThreadId();
        g_stats.line_area = area;
        g_stats.slot = static_cast<u32>(slot);
        const auto p = Now();
        const Shown* s = In(*p, area);
        if (!s || Hidden(*p)) return;
        for (const auto& points : s->lines) {
            if (slot >= kLineSlots) return;
            g_stats.points = At<u32>(At<u8*>(lines, 0x48 + static_cast<std::size_t>(slot) * 0x18), 0x278);
            Piece piece[kPoints];
            const i32 n = static_cast<i32>(points.size()) - 1;
            for (i32 i = 0; i < n; ++i) {
                const float *a = points[static_cast<std::size_t>(i)].pos, *b = points[static_cast<std::size_t>(i) + 1].pos;
                piece[i] = {{a[0], a[1], a[2], a[2]}, {b[0], b[1], b[2], b[2]}, {1, 1, 1, 1}};
            }
            const Pieces all{n, n, piece};
            o_line(lines, slot++, &all);
            ++g_stats.lines;
        }
    });
}

// The lines on the ground. The manager is lent for this one call: a copy whose table has the others' routes in the groups this player does not
// use. So his own table, which the save and other threads read, never has a foreign point in it. What the call makes is given to the real one.
std::atomic<u32> g_grounded{0};
void OnGround(u8* manager) {
    constexpr std::size_t kSize = 0x7B20, kTable = 0x7620, kMade = 0x7A50, kMadeEnd = 0x7AC8;
    const auto p = Now();
    const Shown* s = g_ground.on ? In(*p, p->now) : nullptr;
    u8* own = At<u8*>(manager, kTable);
    if (!s || s->lines.empty() || !own) { g_grounded = 0; o_ground(manager); return; }
    alignas(16) static u8 table[kMarkers * kMarkerSize], stand_in[kSize];
    std::memcpy(table, own, sizeof table);
    g_grounded = static_cast<u32>(Lend(table, s->lines));
    std::memcpy(stand_in, manager, kSize);
    At<u8*>(stand_in, kTable) = table;
    Run({&g_ground}, "map lines on the ground", [&] { o_ground(stand_in); });
    std::memcpy(manager + kMade, stand_in + kMade, kMadeEnd - kMade);
}

std::string NameOf(PlayerId id) {
    if (id == players::kEcho) return "Echo";
    const std::string s = text::Clean(session::Name(id));
    return s.empty() ? "Player " + std::to_string(id + 1) : s;
}

class Map : public Feature {
public:
    Map() : Feature("map", 13) {}
    void Types() override {
        TypeInfo t;
        t.fields = kGroups;
        t.players_create = true;
        t.dies_with_owner = true;
        t.interval_ms = 500;
        session::Define(kPins, "pins", t);
    }
    void Setup() override {
        const bool players = g_set.on("map.players", g_set.on("names.map", true)), pins = g_set.on("map.pins", true), hud = g_set.on("map.pins_hud", true),
                   lines = g_set.on("map.lines", true);
        if ((players || pins || hud) && !(hook::Install(BuildTitle, &OnTitle, &o_title) && hook::Install(CollectIcons, &OnIcons, &o_icons))) { state = FeatureState::failed; return; }
        g_players.ready = g_players.on = players;
        if ((pins || hud) && Found("map_pins") && HookLookup()) {
            g_pins.ready = g_pins.on = pins;
            g_hud.ready = g_hud.on = hud;
            // On the compass only with the rest of the scanner: there it must not take a friend's marker for one's own.
            if (hud && Found("map_scan") && hook::Install(HandFocus, &OnFocus, &o_focus)) {
                hook::Install(IconSize, &OnSize, &o_size);
                g_compass.ready = g_compass.on = g_set.on("map.compass", true) && Found("map_compass") && hook::Install(MarkerName, &OnName, &o_name) &&
                                                  hook::Install(Compass, &OnCompass, &o_compass);
            }
        }
        // First what counts the game's slots: without it ours would overwrite them.
        if (lines && Found("map_pins") && Found("map_lines") && hook::Install(DrawLine, &OnLine, &o_line) && hook::Install(UpdateLines, &OnLines, &o_lines)) g_lines.ready = g_lines.on = true;
        if (g_set.on("map.ground", true) && Found("map_pins") && Found("map_ground") && hook::Install(RebuildGround, &OnGround, &o_ground)) g_ground.ready = g_ground.on = true;
        counters["parts"] = g_players.on + g_pins.on + g_hud.on + g_compass.on + g_lines.on + g_ground.on;
    }
    void SessionStart() override {
        session::Create(Key(session::Self()));
        for (Bytes& b : sent_) b.clear();
        spots_.clear();
        changed_ = true;
    }

    void Before(float) override {
        const u64 now = NowMs();
        g_beat = now;
        auto p = std::make_shared<Picture>();
        bool again = false;
        if (g_world.in) {
            p->now = g_world.area;
            p->hidden = g_world.bits[1] & kMarkersHidden;
            Look(now);
            Blips(*p, now);
            if (!session::Updates(kPins).empty()) changed_ = true;
            if (changed_ || now >= next_pins_) { changed_ = false; next_pins_ = now + 500; Pins(); }
            p->pins = pins_;
            const Shown* s = In(*p, p->now);
            std::vector<std::vector<PinWire>> lines = s && g_ground.on ? s->lines : std::vector<std::vector<PinWire>>{};
            if (lines != on_ground_) { on_ground_ = std::move(lines); again = true; }
        } else on_ground_.clear();      // the game makes its lines anew after a load, and has to be told of these once more
        std::shared_ptr<const Picture> old = std::move(p);      // the last reader frees it, outside the lock
        { std::lock_guard l(g_mutex); g_picture.swap(old); }
        // The game makes the lines when its own markers change: the same mark says it when another player's did.
        if (again && Markers && *Markers) InterlockedOr(&At<volatile LONG>(*Markers, 0x7638), 4);
    }

    // The player's own markers, for the others.
    void After(float) override {
        if (!Markers || !g_world.in || game::LoadBusy() || game::SaveEntryOpen() || NowMs() < next_own_) return;
        next_own_ = NowMs() + 500;
        if (!Own()) return;
        if (session::GuestRole() && copied_in_ != g_world.serial) { copied_in_ = g_world.serial; copied_ = Copied(own_, mine_, copied_); }
        mine_ = session::GuestRole() ? Mine(own_, copied_) : own_;
        if (!Acting()) return;
        for (unsigned g = 0; g < kGroups; ++g) {
            Bytes b = Pack(mine_[g]);
            if (b == sent_[g] || !session::Set(Key(session::Self()), g, b)) continue;
            sent_[g] = std::move(b);
            ++counters["sent"];
        }
    }

    std::string Command(const std::vector<std::string>& a) override {
        const std::string c = a.empty() ? "state" : a[0];
        if (c == "state" && a.size() <= 1) return State();
        if (c == "far" && a.size() == 2) { far_metres_ = std::atof(a[1].c_str()); return Ok(); }
        if (c == "fake") {                      // others' markers without another player
            changed_ = true;
            if (a.size() == 2 && a[1] == "off") { fake_.clear(); return Ok(); }
            if (a.size() >= 3 && a[1].size() == 1 && a[1][0] >= 'A' && a[1][0] <= 'E' && g_world.in) {
                const auto number = [&](std::size_t i, int low, int high, int def) { return a.size() > i ? std::clamp(std::atoi(a[i].c_str()), low, high) : def; };
                Fake(static_cast<unsigned>(a[1][0] - 'A'), number(2, 0, kLastNumber, 1), number(3, -20000, 20000, 100), number(4, 1, 100, 1));
                return Ok();
            }
        }
        for (Part* p : {&g_players, &g_pins, &g_hud, &g_compass, &g_lines, &g_ground}) {
            if (c != p->name || a.size() != 2 || (a[1] != "on" && a[1] != "off")) continue;
            if (!p->ready) return Fail("not there: off in st2.ini, not found in this game version, or stopped after a fault");
            p->on = a[1] == "on";
            return Ok();
        }
        return Fail("state | players|pins|pins_hud|compass|lines on|off | far <metres, 0 = none> | fake <A..E> <points, 0 = none> [metres away] [players] | fake off");
    }

private:
    static ObjKey Key(PlayerId id) { return MakeKey(kPins, MadeId(id, 0)); }
    bool Found(const char* part) {
        std::string s;
        for (const auto& m : bind::Missing(part)) s += " " + m;
        if (!s.empty()) Note("not found in this game version:" + s);
        return s.empty();
    }
    // True when they were the same the last time: the game changes them without a lock, all but their heights.
    bool Own() {
        u8* m = *Markers;
        u8* table = m ? At<u8*>(m, 0x7620) : nullptr;
        if (!table) return false;
        static u8 copy[kMarkers * kMarkerSize];
        {
            const auto lock = reinterpret_cast<PSRWLOCK>(m + 0x10);
            if (!TryAcquireSRWLockShared(lock)) return false;    // next time
            const std::unique_ptr<SRWLOCK, decltype(&ReleaseSRWLockShared)> held(lock, &ReleaseSRWLockShared);
            std::memcpy(copy, table, sizeof copy);
        }
        Table t = Read(copy, g_world.area);
        const bool same = read_in_ == g_world.serial && t == read_;
        read_in_ = g_world.serial;
        read_ = std::move(t);
        if (same) own_ = read_;
        return same;
    }
    static bool Away(PlayerId id) {
        session::Update u;
        return session::Get(MakeKey(kPlayers, id), u) && u.data.size() > kPfState && !u.data[kPfState].empty() && u.data[kPfState][0] == static_cast<u8>(PlayerState::away);
    }
    void Look(u64 now) {
        std::map<PlayerId, Spot> seen;
        if (Acting()) for (const session::Update& u : session::All(kPresence)) {
            PresenceWire w;
            if (u.owner == session::Self() || u.key != MakeKey(kPresence, MadeId(u.owner, 0)) || u.data.empty() || u.data[0].size() != sizeof w) continue;
            std::memcpy(&w, u.data[0].data(), sizeof w);
            const auto old = spots_.find(u.owner);
            Spot& s = seen[u.owner] = old == spots_.end() ? Spot{} : old->second;
            const bool with = s.with;
            See(s, w, Away(u.owner), now);
            if (s.with != with) changed_ = true;
        }
        if (seen.size() != spots_.size()) changed_ = true;
        spots_.swap(seen);
    }
    // Everybody, however far, by his presence, and exactly where a body stands.
    void Blips(Picture& p, u64 now) const {
        std::map<u32, Blip> all;
        const auto named = [](PlayerId id) {
            const friends::Friend* f = friends::Find(id);
            return f ? friends::With(NameOf(id), friends::Said(f->sign)) : NameOf(id);
        };
        const auto put = [&](u32 who, const std::string& text, u16 area, const double* at) {
            all[who] = {who, area, {static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2]), static_cast<float>(at[2])}, TitleOf(text)};
        };
        for (const auto& [id, s] : spots_) if (Seen(s, now)) put(id, named(id), s.area, s.pos);
        const Feature* bodies = FindFeature("players");
        if (bodies && (bodies->state == FeatureState::ok || bodies->state == FeatureState::degraded))     // or its list is an old one
            for (const auto& b : players::Bodies()) put(b.id, named(b.id), g_world.area, b.pos);
        if (far_metres_ != 0) {
            const double at[3] = {g_world.pos[0] + far_metres_, g_world.pos[1], g_world.pos[2]};
            put(kFar, "Far", g_world.area, at);
        }
        for (const auto& [who, b] : all) p.blips.push_back(b);
    }
    void Pins() {
        std::vector<Foreign> all;
        std::map<u32, std::string> names;
        for (const session::Update& u : session::All(kPins)) {
            if (u.key != Key(u.owner)) continue;             // one per player, whatever another game makes
            const auto s = spots_.find(u.owner);
            if (s == spots_.end() || !s->second.with) continue;
            Foreign f{u.owner, {}};
            for (std::size_t g = 0; g < kGroups && g < u.data.size(); ++g) f.table[g] = Unpack(u.data[g]);
            names[f.who] = NameOf(u.owner);
            all.push_back(std::move(f));
        }
        for (const Foreign& f : fake_) { names[f.who] = "Fake " + std::to_string(f.who - kFake + 1); all.push_back(f); }
        auto by_area = std::make_shared<ByArea>();
        for (const Foreign& f : all) for (const Group& g : f.table) if (!g.points.empty()) (*by_area)[g.area];
        const auto titled = [&](const std::vector<Pin>& pins, std::vector<Titled>& to) {
            for (const Pin& p : pins) to.push_back({p, TitleOf(Title(names[p.who], p.group, p.number))});
        };
        for (auto& [area, s] : *by_area) {
            Choice c = Choose(all, own_, area);
            titled(c.pins, s.map);
            s.lines = std::move(c.lines);
            if (area == g_world.area) titled(ForHud(Choose(all, own_, area, kMarkers * all.size()).pins, g_world.pos), s.hud);
        }
        pins_ = std::move(by_area);
    }
    void Fake(unsigned group, int points, int metres, int players) {
        while (fake_.size() < static_cast<std::size_t>(players)) fake_.push_back({kFake + static_cast<u32>(fake_.size()), {}});
        for (std::size_t p = 0; p < static_cast<std::size_t>(players); ++p) {
            Group& g = fake_[p].table[group] = {g_world.area, {}};
            for (int i = 0; i < points; ++i) {
                const float at[2] = {static_cast<float>(g_world.pos[0] + metres * (1 + 0.5 * i)), static_cast<float>(g_world.pos[1] + 60.0 * group + 30.0 * static_cast<double>(p) + (i % 2 ? 40 : 0))};
                g.points.push_back({static_cast<u8>(i), static_cast<u8>(i + 1), kOnMap | kInHud, 0, {at[0], at[1], static_cast<float>(g_world.pos[2])}});
            }
        }
    }

    static std::string Show(const Table& t) {
        return JsonList(t, [](const Group& g) {
            return Json().Int("area", g.area).Raw("points", JsonList(g.points, [](const PinWire& p) { return Fmt("[%u,%u,%u,%.1f,%.1f,%.1f]", p.index, p.number, p.flags, p.pos[0], p.pos[1], p.pos[2]); })).Object();
        });
    }
    std::string State() const {
        const auto p = Now();
        Json j;
        for (const Part* x : {&g_players, &g_pins, &g_hud, &g_compass, &g_lines, &g_ground}) j.Bool(x->name, x->on);
        j.Int("grounded", g_grounded);
        j.Int("area", g_world.area).Raw("blips", JsonList(p->blips, [](const Blip& b) { return Json().Int("who", b.who).Int("area", b.area).Raw("pos", Fmt("[%.1f,%.1f,%.1f]", b.pos[0], b.pos[1], b.pos[2])).Object(); }));
        j.Raw("own", Show(own_)).Raw("mine", Show(mine_)).Raw("others", JsonList(session::All(kPins), [](const session::Update& u) {
            Table t;
            for (std::size_t g = 0; g < kGroups && g < u.data.size(); ++g) t[g] = Unpack(u.data[g]);
            return Json().Int("who", u.owner).Raw("groups", Show(t)).Object();
        }));
        std::string chosen;
        if (p->pins) for (const auto& [area, s] : *p->pins) chosen += (chosen.empty() ? "" : ",") + Json().Int("area", area).Int("pins", static_cast<i64>(s.map.size())).Int("hud", static_cast<i64>(s.hud.size())).Int("lines", static_cast<i64>(s.lines.size())).Object();
        const Stats& s = g_stats;
        j.Raw("chosen", "[" + chosen + "]").Raw("added", Json().Int("players", s.blips).Int("pins", s.pins).Int("hud", s.hud).Int("lines", s.lines).Int("refused", s.refused).Int("titles", s.titles).Int("pictures", s.pictures).Int("after_scan", s.after).Int("middle", s.middle).Int("compass", s.compass).Object());
        j.Raw("last", Json().Int("mode", s.mode).Int("shown", s.shown).Str("flags", Fmt("%x", s.flags.load())).Str("bits", Fmt("%x", s.bits.load())).Int("items", s.items).Int("line_area", s.line_area).Int("slot", s.slot).Int("points", s.points).Object());
        j.Raw("threads", Json().Int("game", GetCurrentThreadId()).Int("icons", s.icon_thread).Int("title", s.title_thread).Int("picture", s.find_thread).Int("lines", s.line_thread).Int("compass", s.compass_thread).Object());
        return Ok(j.Fields());
    }

    std::map<PlayerId, Spot> spots_;
    Table read_, own_;                          // the last look, and what two looks in a row agree on
    Table copied_, mine_;                       // of own_: what came with the host's world, and what is this player's
    u32 read_in_ = 0, copied_in_ = 0;           // worlds, by their serial
    std::array<Bytes, kGroups> sent_;
    std::shared_ptr<const ByArea> pins_;
    std::vector<Foreign> fake_;
    std::vector<std::vector<PinWire>> on_ground_;     // the routes the ground lines were last made of
    u64 next_own_ = 0, next_pins_ = 0;
    bool changed_ = false;
    double far_metres_ = 0;
} g_map;
} // namespace
} // namespace st2
