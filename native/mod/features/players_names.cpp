// The name above every other player's body, with the label the game itself writes over people (HoloName), and their icon on the map.
// Text, a place and other measures for the label's own parts go in; distance and hiding with the HUD are the game's. How it works: docs/re/nametag.md.
#include <cmath>
#include <deque>
#include <memory>
#include <mutex>
#include <numbers>
#include <string_view>

#include "../hook.hpp"
#include "../json.hpp"
#include "../transfer.hpp"
#include "../world.hpp"
#include "players.hpp"

namespace st2 {
namespace {

bind::Var<u8*> Controllers{"names", "DSUIControllerPtr"};
bind::Var<u8> LogicTable{"names", "HoloNameLogic_vtbl"};
bind::Fn<void(u8* hud, float dt)> HudUpdate{"names", "HUD_Update"};
bind::Fn<u8*(u8* hud, u8* resource)> AddLogic{"names", "HUD_AddLogic"};
bind::Fn<void(i32* count, i32 capacity)> GrowList{"names", "HoloName_GrowList"};
bind::Fn<void(char** to, const char* text, i32 length)> SetString{"names", "String_AssignBuffer"};
bind::Fn<void(char** s)> ReleaseString{"names", "String_Release"};
// A feature name of their own: the names above the heads work without the map.
bind::Fn<void(u8* widget)> CollectIcons{"names_map", "MarkerIcons_Rebuild"};
bind::Fn<bool(u8* widget, u16 icon, const float* pos, u8* marker, u64 zero, u64 id, u8 kind, u8 priority, u16 as)> AddIcon{"names_map", "MarkerIcons_Add"};
bind::Fn<void(u8* info, char** title, char** second, void** a, void** b, u8 c)> BuildTitle{"names_map", "Marker_BuildTitle"};
bind::Fn<char**(char** to, char* const* from)> CopyString{"names_map", "String_Copy"};
decltype(HudUpdate)::Ptr o_hud;
decltype(CollectIcons)::Ptr o_icons;
decltype(BuildTitle)::Ptr o_title;

// The head joint sits at the base of the skull: a bare head ends about 0.2 m above it. The lower edge of the letters stands on this point.
constexpr float kAboveHead = 0.23f, kAboveTop = 0.02f;
constexpr float kTextBelow = 80;                // the label's own layout lays the text this far below its place, in the HUD's units (1080 to the picture's height)
constexpr std::size_t kLetters = 24;            // a full-width one counts as two
constexpr i32 kSlots = 3;                       // labels one logic instance can show
constexpr u32 kRing = 0x100, kFar = 0x200;      // test names; below them: player numbers
constexpr u16 kPorterIcon = 0xF9;
constexpr u8 kAlways = 9;                       // from 9 on neither the map's filter nor its zoom hides an icon
constexpr u64 kIconTag = 0x5354320000000000ull;

struct Exclusive {
    SRWLOCK& l;
    explicit Exclusive(SRWLOCK& lock) : l(lock) { AcquireSRWLockExclusive(&l); }
    ~Exclusive() { ReleaseSRWLockExclusive(&l); }
    Exclusive(const Exclusive&) = delete;
};

// ---- the engine's list of names
struct alignas(16) Entry {
    float pos[4]{};
    char* text = nullptr;
    u8 first_person_only = 0, marks = 0;
    i32 id = 0;                                 // the label knows its entry by this, and reads the text only when the id is new to it
    float distance2 = 0, timer = 0;             // the HUD's
    u64 unused = 0;
};
static_assert(sizeof(Entry) == 0x30 && offsetof(Entry, text) == 0x10 && offsetof(Entry, id) == 0x1C && offsetof(Entry, timer) == 0x24);
struct List {                                   // the game's controller, as far as the labels read it
    u8 head[0x28]{};
    SRWLOCK lock = SRWLOCK_INIT;
    i32 next_id = 1, unknown = 0, count = 0, capacity = 0;
    Entry** items = nullptr;
};
static_assert(sizeof(List) == 0x48 && offsetof(List, lock) == 0x28 && offsetof(List, count) == 0x38 && offsetof(List, items) == 0x40);
struct Block {                                  // names of our own, shown by one more instance of the game's label logic
    List list;
    Entry* items[kSlots]{};
    float shown[kSlots + 1]{};                  // how far the band of each slot has grown in, 0 to 1; the last one only fills up the space
    // The game's scripts hide and show the parts of the HUD by their resource and take the first part that has it. With the same
    // resource as the game's instance, ours would have its count lowered several times: each has a copy, of the same content.
    alignas(16) u8 resource[0xE0]{};
    Block() { list.items = items; list.capacity = kSlots; }
};

void Add(List& l, Entry* e) {
    Exclusive lock(l.lock);
    e->id = l.next_id++;
    if (l.count == l.capacity) GrowList(&l.count, l.count + l.count / 8 + 3);
    l.items[l.count++] = e;
}
void Drop(List& l, Entry* e) {
    Exclusive lock(l.lock);
    Entry** end = l.items + l.count;            // the HUD sorts the array: an index means nothing
    Entry** at = std::find(l.items, end, e);
    if (at == end) return;
    std::copy(at + 1, end, at);
    --l.count;
}

// ---- what is wanted (game thread) and what is there (the HUD's update)
struct Want { u32 who; std::string text; float pos[4]; };
struct Label { u32 who; std::string text; Entry* entry; Block* block; };   // block nullptr: in the game's own list
std::mutex g_mutex;
std::vector<Want> g_want;
u64 g_want_ms = 0;
u8* g_player = nullptr;
std::vector<Label> g_labels;
std::vector<std::unique_ptr<Block>> g_blocks;   // never freed: an instance may still read one
std::deque<std::pair<u64, Entry*>> g_retired;
bool g_private = true;                          // false: everything in the game's list, where the nearest three of all names show
std::atomic<bool> g_broken{false};
std::atomic<u32> g_calls{0}, g_made{0}, g_hud_thread{0};

List* GameList() { u8* c = *Controllers; return c ? At<List*>(c, 0x168) : nullptr; }
List* ListOf(const Label& l) { return l.block ? &l.block->list : GameList(); }

Entry* NewEntry(const std::string& text) {
    Entry* e = nullptr;
    // The HUD holds on to entries for a while after they left the list.
    if (!g_retired.empty() && NowMs() - g_retired.front().first > 2000) {
        e = g_retired.front().second;
        g_retired.pop_front();
        ReleaseString(&e->text);
        *e = {};
    } else e = new Entry;
    SetString(&e->text, text.data(), static_cast<i32>(text.size()));
    return e;
}
void Retire(const Label& l) {
    if (List* list = ListOf(l)) Drop(*list, l.entry);
    g_retired.emplace_back(NowMs(), l.entry);
}

// All instances hang below one element of the HUD, and each shows or hides it every frame: ours must always say what the game's says.
void Follow(u8* logic, u8* game) {
    const i32 own = At<i32>(logic, 0x70);       // the counts of conditions belong to listeners and are not written
    At<i32>(logic, 0x20) = At<i32>(game, 0x20) + At<i32>(game, 0x40) + At<i32>(game, 0x70) - At<i32>(logic, 0x40) - own;
    At<i32>(logic, 0x24) = At<i32>(game, 0x24) + At<i32>(game, 0x70) - own;
    At<u8>(logic, 0x28) = At<u8>(game, 0x28);
    At<float>(logic, 0x2C) = At<float>(game, 0x2C);
}

// ---- the look
// The game's label: letters 15 units high with a blue glow behind them, 480 wide for any name, added to the picture and so invisible before a
// bright sky. Ours has the same parts with other measures. All of it is written into the elements of our own instances, never into a resource:
// those are shared with the names of the game's people.
// Styles of the label's own typeface; with a name it does not have, no text is drawn. The first has black all around the letters, the next two a
// black shadow, the last is the one of the game's label, blue.
constexpr std::string_view kStyles[] = {"shadow", "dropshadow", "dropshadow_em", "highlight_s"};
struct Look {
    float band_width = 1, band_height = 1, band = 0.65f;   // the last one is an opacity, as in line and text
    bool blue = false;                          // the band as the game has it, added light; or a dark blue, which carries white letters anywhere
    float line = 1;                             // the thin blue line below the letters: what is left of the glow
    float letters = 1.3f, text = 1;
    std::string_view style = kStyles[0];
    float up = 0;                               // units
} g_look;
// In heights of a text line, from the font's own measures: from the line's top to the middle of the capitals, and from there to the end of a "g".
constexpr float kMiddle = 0.55f, kBelowMiddle = 0.42f;
// The band's picture is only a soft line in its middle: it has to be this high to be seen above and below the letters. Its middle is that of the small letters.
constexpr float kBandHeight = 1.44f, kBandLimit = 10.4f, kBandMiddle = 0.06f;   // of a text line; the limit is 371 units with the normal text size, the game's band has 480

template <class R, class... A> R Virtual(u8* object, std::size_t slot, A... a) { return At<R (*)(u8*, A...)>(At<u8*>(object, 0), slot)(object, a...); }

struct Parts { u8 *layer = nullptr, *branch = nullptr, *band = nullptr, *line = nullptr, *text = nullptr; };
// text nullptr: built differently from what is known, so it keeps the game's look.
Parts PartsOf(u8* logic, int i) {
    u8* slot = logic + 0xD0 + static_cast<std::size_t>(i) * 0x90;
    Parts p{.layer = At<u8*>(slot, 8)};
    if (!p.layer || At<i32>(slot, 0x10) != 2) return p;
    u8* text = At<u8**>(slot, 0x18)[1];         // the first is the one for first-person view
    u8* branch = text ? At<u8*>(text, 0xE0) : nullptr;
    if (!branch || At<i32>(branch, 0xE8) != 3) return p;
    u8** child = At<u8**>(branch, 0xF0);
    return child[2] == text ? Parts{p.layer, branch, child[0], child[1], text} : p;
}
// Before the HUD's work: a text is laid out in there when its name appears, and is to have its size by then.
void Letters(const Parts& p) {
    if (!p.text) return;
    const i32 size = std::lround(static_cast<float>(At<i32>(At<u8*>(At<u8*>(p.text, 0x120), 0xB8), 0x58)) * g_look.letters);
    if (At<i32>(p.text, 0x3B8) == size && g_look.style == At<char*>(p.text, 0x188)) return;
    At<i32>(p.text, 0x3B8) = size;
    SetString(&At<char*>(p.text, 0x188), g_look.style.data(), static_cast<i32>(g_look.style.size()));
    Virtual<void>(p.text, 0x58);                // lay it out anew
}
void Move(u8* element, float y) {
    if (At<float>(element, 0xD4) == y) return;
    At<float>(element, 0xD4) = y;
    At<u8>(element, 0x160) = 1;                 // place it anew
}
void Paint(u8* image, float width, float height, float y, const float (&rgb)[3], float opacity, bool add) {
    const float size[2] = {width, height};
    Virtual<void, const float*>(image, 0x38, size);
    Move(image, y);
    std::memcpy(&At<float>(image, 0xA0), rgb, sizeof rgb);
    At<float>(image, 0xAC) = opacity;
    At<u8>(image, 0x15C) = add;
}
// What the text's measured size is to be multiplied with to be its size on the screen: the player's own setting for the size of texts.
// A text laid out since it was last drawn was measured with the setting in it; drawing measures it again without.
float ScaleOf(u8* text) {
    const bool old = At<u8>(text, 0x1D0) != 0;
    return !old && At<i32>(text, 0x2B0) != At<i32>(text, 0x3B8) ? 1 : Virtual<float>(text, 0x60);
}
// After the HUD's work, every frame: its animations have just written size, place and opacity of the glow, and nothing is drawn yet.
void Place(u8* logic) {
    constexpr float blue[3] = {0, 0.188f, 0.578f}, dark[3] = {0, 0.04f, 0.13f};   // the first is the game's
    for (int i = 0; i < kSlots; ++i) {
        const Parts p = PartsOf(logic, i);
        if (!p.layer) continue;
        // The game means a label to lie on the chest of the person it names; ours stands on its place, whatever the distance.
        if (!p.text) { Move(p.layer, -kTextBelow); continue; }
        const float scale = ScaleOf(p.text);
        const float width = At<float>(p.text, 0x1E0) * scale, line = At<float>(p.text, 0x1E4) * scale;
        // The picture of the glow fades out over a quarter of its length and half of its height. Letters beyond the limit have their black halo.
        const float wide = std::min(width * 0.95f + 34, line * kBandLimit) * g_look.band_width;
        // The letters of a new text can come a frame after the rest, so band and line grow in over the first ten frames of the fade-in.
        const u8 state = At<u8>(logic, 0x13C + static_cast<std::size_t>(i) * 0x90);
        float& in = reinterpret_cast<Block*>(At<List*>(logic, 0xC0))->shown[i];
        in = state == 0 ? 0 : std::min(1.f, in + 0.1f);
        Paint(p.band, wide, line * kBandHeight * g_look.band_height, line * kBandMiddle, g_look.blue ? blue : dark, g_look.band * in, g_look.blue);
        Paint(p.line, wide, 6, line * 0.36f, blue, g_look.line * in, true);
        Move(p.text, -line * kMiddle);
        At<float>(p.text, 0xAC) = g_look.text;
        if (state == 2) At<float>(p.branch, 0xAC) = 1;   // the fade-in ends at 0.9
        Move(p.layer, -kTextBelow - line * kBelowMiddle - g_look.up);
    }
}

struct Logics { u8* game = nullptr; std::vector<u8*> ours; };   // ours: by the list it reads, so that no instance of the game's is ever dressed
Logics LogicsOf(u8* hud) {
    Logics l;
    u8** all = At<u8**>(hud, 0x360);
    for (i32 i = 0; i < At<i32>(hud, 0x358); ++i) {
        if (!all[i] || At<void*>(all[i], 0) != LogicTable.at) continue;
        const List* list = At<List*>(all[i], 0xC0);
        if (std::any_of(g_blocks.begin(), g_blocks.end(), [&](const auto& b) { return &b->list == list; })) l.ours.push_back(all[i]);
        else if (!l.game && list == GameList()) l.game = all[i];
    }
    return l;
}
// One instance per three names, all made at once: each new one lets every name on the screen fade in again.
// Which ones this HUD has is read from the HUD every time: it deletes them with itself, and a new one may lie at the same address.
// False: the HUD has no names yet.
bool Instances(u8* hud) {
    List* shared = GameList();
    auto [game, ours] = LogicsOf(hud);
    if (!shared || !game) return false;
    if (g_private && !g_want.empty()) {
        const std::size_t names = std::max(g_want.size(), static_cast<std::size_t>(std::clamp(g_set.max_players, 2, 250) - 1));
        while (g_blocks.size() * kSlots < names) g_blocks.push_back(std::make_unique<Block>());
        for (auto& b : g_blocks) {
            if (std::any_of(ours.begin(), ours.end(), [&](u8* p) { return At<List*>(p, 0xC0) == &b->list; })) continue;
            u8* logic = AddLogic(hud, At<u8*>(game, 8));
            if (!logic || At<void*>(logic, 0) != LogicTable.at || At<List*>(logic, 0xC0) != shared) {
                LogError("names: no label of our own, the game's three are used");
                g_private = false;
                break;
            }
            std::memcpy(b->resource, At<u8*>(game, 8), sizeof b->resource);
            At<u8*>(logic, 8) = b->resource;
            At<List*>(logic, 0xC0) = &b->list;
            At<i32>(logic, 0x280) = -1;         // no sound when a name appears
            ours.push_back(logic);
            ++g_made;
        }
    }
    for (u8* logic : ours) {
        Follow(logic, game);
        for (int i = 0; i < kSlots; ++i) Letters(PartsOf(logic, i));
    }
    return true;
}
void Sync(u8* hud) {
    std::lock_guard l(g_mutex);
    if (g_player && At<u8*>(hud, 8) != g_player) return;
    if (NowMs() - g_want_ms > 1000) g_want.clear();   // nobody writes it any more: the feature was stopped
    if (g_want.empty() && g_blocks.empty() && g_labels.empty()) return;
    const bool ready = Instances(hud);
    const auto wanted = [](u32 who) { return std::find_if(g_want.begin(), g_want.end(), [&](const Want& w) { return w.who == who; }); };
    std::erase_if(g_labels, [&](const Label& x) {
        const auto w = wanted(x.who);
        if (w != g_want.end() && w->text == x.text && g_private == (x.block != nullptr)) return false;
        Retire(x);
        return true;
    });
    if (!ready) return;
    for (const Want& w : g_want) {
        const auto x = std::find_if(g_labels.begin(), g_labels.end(), [&](const Label& o) { return o.who == w.who; });
        if (x != g_labels.end()) { std::memcpy(x->entry->pos, w.pos, sizeof w.pos); continue; }
        Block* block = nullptr;
        if (g_private) for (auto& b : g_blocks) if (b->list.count < kSlots) { block = b.get(); break; }
        Label n{w.who, w.text, NewEntry(w.text), block};
        std::memcpy(n.entry->pos, w.pos, sizeof w.pos);
        Add(*ListOf(n), n.entry);
        g_labels.push_back(std::move(n));
    }
}
void Dress(u8* hud) {
    std::lock_guard l(g_mutex);
    if (g_blocks.empty() || (g_player && At<u8*>(hud, 8) != g_player)) return;
    for (u8* logic : LogicsOf(hud).ours) Place(logic);
}
// Around the HUD's own work: it is there for certain, and none of its labels is being worked on.
void OnHud(u8* hud, float dt) {
    ++g_calls;
    g_hud_thread = GetCurrentThreadId();
    const auto run = [hud](void (*f)(u8*)) {
        if (g_broken || Guarded("names", [&] { f(hud); })) return;
        g_broken = true;
        Guarded("names", [] { std::lock_guard l(g_mutex); for (const Label& x : g_labels) Retire(x); g_labels.clear(); });
    };
    run(Sync);
    o_hud(hud, dt);
    run(Dress);
}

// ---- the text
// Whether a letter belongs in a name. Not: control and direction marks, the game's own symbols (private use), emoji (no font has them).
bool Letter(u32 c) {
    if (c < 0x20 || (c >= 0x7F && c < 0xA0) || c == 0xAD) return false;
    if ((c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F)) return false;
    if ((c >= 0xD800 && c <= 0xF8FF) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || (c >= 0xFFF0 && c <= 0xFFFF)) return false;
    return !(c >= 0x1F000 && c < 0x20000) && c < 0xE0000;
}
// Kana, Chinese characters, Hangul and full-width forms: twice as wide as a Latin letter.
bool FullWidth(u32 c) {
    return (c >= 0x1100 && c < 0x1160) || (c >= 0x2E80 && c < 0xA4D0) || (c >= 0xAC00 && c < 0xD7A4) || (c >= 0xF900 && c < 0xFB00) || (c >= 0xFF01 && c < 0xFF61) || (c >= 0xFFE0 && c < 0xFFE7) || c >= 0x20000;
}
// What the label's text parser takes: valid UTF-8 (it stops at a bad byte), no markup of the player's.
std::string Clean(const std::string& name) {
    std::string out;
    std::size_t letters = 0;
    for (std::size_t i = 0; i < name.size() && letters < kLetters;) {
        const u8 b = static_cast<u8>(name[i]);
        const std::size_t n = b < 0x80 ? 1 : b >= 0xC2 && b < 0xE0 ? 2 : b >= 0xE0 && b < 0xF0 ? 3 : b >= 0xF0 && b < 0xF5 ? 4 : 0;
        u32 c = n < 2 ? b : b & (0x7Fu >> n);
        std::size_t k = 1;
        for (; k < n && i + k < name.size() && (name[i + k] & 0xC0) == 0x80; ++k) c = c << 6 | (name[i + k] & 0x3F);
        if (!n || k < n || (n == 3 && c < 0x800) || (n == 4 && c < 0x10000)) { ++i; continue; }
        const std::string_view one(name.data() + i, n);
        i += n;
        if (!Letter(c) || (c == ' ' && out.empty())) continue;
        letters += FullWidth(c) ? 2 : 1;
        if (letters > kLetters) break;
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else out += one;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}
std::string NameOf(PlayerId id) {
    if (id == players::kEcho) return "Echo";
    const std::string s = Clean(session::Name(id));
    return s.empty() ? "Player " + std::to_string(id + 1) : s;
}

// ---- the map
struct Spot { float pos[4]{}; std::string text; char* title = nullptr; };   // title: the engine's string
SRWLOCK g_spots_lock = SRWLOCK_INIT;            // the map asks from the HUD's jobs
std::map<u32, Spot> g_spots;
std::atomic<bool> g_map{false};
std::atomic<u32> g_icons{0}, g_refused{0}, g_titles{0}, g_icon_thread{0}, g_title_thread{0};

// All icons are collected anew every time, for the HUD and for the map; ours go to the map only.
void OnIcons(u8* widget) {
    o_icons(widget);
    if (!g_map || !(At<u32>(widget, 0x10) >> 7 & 1)) return;
    const bool ok = Guarded("names map", [&] {
        g_icon_thread = GetCurrentThreadId();
        struct alignas(16) Place { float pos[4]; u64 who, unused; };   // the game's own places are aligned
        std::vector<Place> places;
        {
            Exclusive l(g_spots_lock);
            for (const auto& [who, s] : g_spots) places.push_back({{s.pos[0], s.pos[1], s.pos[2], s.pos[3]}, who, 0});
        }
        for (const Place& p : places) ++(AddIcon(widget, kPorterIcon, p.pos, nullptr, 0, kIconTag | p.who, 0, kAlways, 0) ? g_icons : g_refused);
    });
    if (!ok) g_map = false;
}
void OnTitle(u8* info, char** title, char** second, void** a, void** b, u8 c) {
    const u16 icon = At<u16>(info, 4);
    const u64 id = At<u64>(info, 8);
    o_title(info, title, second, a, b, c);
    if (icon != kPorterIcon || (id & ~0xFFFFull) != kIconTag) return;
    Exclusive l(g_spots_lock);
    const auto s = g_spots.find(static_cast<u32>(id & 0xFFFF));
    if (s == g_spots.end()) return;
    CopyString(title, &s->second.title);
    ++g_titles;
    g_title_thread = GetCurrentThreadId();
}

class Names : public Feature {
public:
    Names() : Feature("names", 12) {}
    void Setup() override {
        if (!g_set.on("names.on", true)) { state = FeatureState::off; return; }
        if (!hook::Install(HudUpdate, &OnHud, &o_hud)) { state = FeatureState::failed; return; }
        std::string why;
        if (g_set.on("names.map", false) && !Map(true, why)) Note("not on the map: " + why);
    }
    void Before(float) override {
        const Feature* bodies = FindFeature("players");
        const FeatureState there = bodies ? bodies->state.load() : FeatureState::off;
        const bool standing = there == FeatureState::ok || there == FeatureState::degraded;   // or its list is an old one
        std::vector<Want> want;
        if (g_world.in && shown_) {
            if (standing) for (const auto& b : players::Bodies()) want.push_back(Make(b.id, NameOf(b.id), b.head[0], b.head[1], b.head[2] + std::max(kAboveHead, players::Top(b.id) + kAboveTop)));
            for (u32 i = 0; i < ring_; ++i) {
                const double a = 2 * std::numbers::pi * i / ring_;
                want.push_back(Make(kRing + i, ring_text_.empty() ? "Test " + std::to_string(i + 1) : ring_text_, g_world.pos[0] + ring_metres_ * std::cos(a),
                                  g_world.pos[1] + ring_metres_ * std::sin(a), g_world.pos[2] + 2));
            }
        }
        if (g_map) Spots(standing);
        else if (!g_spots.empty()) SetSpots({});
        {
            std::lock_guard l(g_mutex);
            g_want.swap(want);
            g_want_ms = NowMs();
            g_player = g_world.in ? g_world.player : nullptr;
            counters["names"] = static_cast<i64>(g_labels.size());
        }
        counters["instances_made"] = g_made;
        if (g_broken) { state = FeatureState::failed; Note("stopped after a fault in the HUD"); }
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (!bind::Missing(name).empty()) return Fail("not found in this game version");
        const std::string c = a.empty() ? "" : a[0];
        if (c == "state" && a.size() == 1) return State();
        if (state == FeatureState::off || state == FeatureState::failed) return Fail("the names are off");
        if ((c == "on" || c == "off") && a.size() == 1) { shown_ = c == "on"; return Ok(); }
        if (c == "mode" && a.size() == 2 && (a[1] == "private" || a[1] == "game")) {
            std::lock_guard l(g_mutex);
            g_private = a[1] == "private";
            return Ok();
        }
        if (c == "ring" && a.size() >= 2) {
            ring_ = static_cast<u32>(std::clamp(std::atoi(a[1].c_str()), 0, 64));
            ring_metres_ = a.size() > 2 ? std::atof(a[2].c_str()) : 4;
            std::string text;
            for (std::size_t i = 3; i < a.size(); ++i) text += (i > 3 ? " " : "") + a[i];
            ring_text_ = Clean(text);
            return Ok(Json().Int("names", ring_).Str("text", ring_text_).Fields());
        }
        if (c == "look" && a.size() >= 2) return SetLook(a) ? Ok(LookNow()) : Fail("look band <width factor> <height factor> <opacity> [dark|blue], look line <opacity>, look text <size factor> <opacity> [shadow|dropshadow|dropshadow_em|highlight_s], look up <units>, look reset");
        if (c == "map" && a.size() >= 2) {
            if (a[1] == "far" && a.size() == 3) { far_metres_ = std::atof(a[2].c_str()); return Ok(); }
            std::string why;
            if ((a[1] == "on" || a[1] == "off") && a.size() == 2) return Map(a[1] == "on", why) ? Ok() : Fail(why);
        }
        return Fail("state, on|off, ring <n> [metres] [text], mode private|game, look ..., map on|off, map far <metres, 0 = none>");
    }

private:
    // For comparing looks in the running game.
    static bool SetLook(const std::vector<std::string>& a) {
        const auto number = [&](std::size_t i, float low, float high) { return std::clamp(static_cast<float>(std::atof(a[i].c_str())), low, high); };
        std::lock_guard l(g_mutex);
        if (a[1] == "band" && (a.size() == 5 || (a.size() == 6 && (a[5] == "dark" || a[5] == "blue")))) {
            g_look.band_width = number(2, 0, 10);
            g_look.band_height = number(3, 0, 10);
            g_look.band = number(4, 0, 1);
            if (a.size() == 6) g_look.blue = a[5] == "blue";
        } else if (a[1] == "line" && a.size() == 3) g_look.line = number(2, 0, 1);
        else if (a[1] == "text" && (a.size() == 4 || a.size() == 5)) {
            const auto style = std::find(std::begin(kStyles), std::end(kStyles), a.back());
            if (a.size() == 5 && style == std::end(kStyles)) return false;
            if (a.size() == 5) g_look.style = *style;
            g_look.letters = number(2, 0.3f, 5);
            g_look.text = number(3, 0, 1);
        } else if (a[1] == "up" && a.size() == 3) g_look.up = number(2, -300, 300);
        else if (a[1] == "reset" && a.size() == 2) g_look = {};
        else return false;
        return true;
    }
    static std::string LookNow() {
        const Look& k = g_look;
        return Json().Raw("band", Fmt("[%.2f,%.2f,%.2f]", k.band_width, k.band_height, k.band)).Bool("blue", k.blue).Num("line", k.line).Raw("text", Fmt("[%.2f,%.2f]", k.letters, k.text)).Str("style", std::string(k.style)).Num("up", k.up, 1).Fields();
    }
    static Want Make(u32 who, std::string text, double x, double y, double z) {
        return {who, std::move(text), {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), static_cast<float>(z)}};
    }
    // The hooks go in when the map is asked for the first time.
    static bool Map(bool on, std::string& why) {
        static bool hooked = false;
        if (on && !hooked) {
            for (const auto& m : bind::Missing("names_map")) why += (why.empty() ? "not found: " : " ") + m;
            if (!why.empty()) return false;
            if (!hook::Install(BuildTitle, &OnTitle, &o_title) || !hook::Install(CollectIcons, &OnIcons, &o_icons)) { why = "no hook"; return false; }
            hooked = true;
        }
        g_map = on;
        return true;
    }
    // Everybody in this area, however far: by their presence, and exactly where a body stands.
    void Spots(bool standing) {
        std::map<u32, Want> now;
        const auto put = [&](Want w) { const u32 who = w.who; now.insert_or_assign(who, std::move(w)); };
        if (Acting()) {
            for (const auto& u : session::All(kPresence)) {
                PresenceWire w;
                if (u.owner == session::Self() || u.data.empty() || u.data[0].size() != sizeof w) continue;
                std::memcpy(&w, u.data[0].data(), sizeof w);
                // Another game wrote this: a place that is no place must not reach the map.
                if (!std::ranges::all_of(w.pos, [](double p) { return std::abs(p) < 1e5; })) continue;
                if (w.area == g_world.area && w.flags & 1) put(Make(u.owner, NameOf(u.owner), w.pos[0], w.pos[1], w.pos[2]));
            }
        }
        if (g_world.in) {
            if (standing) for (const auto& b : players::Bodies()) put(Make(b.id, NameOf(b.id), b.pos[0], b.pos[1], b.pos[2]));
            if (far_metres_ != 0) put(Make(kFar, "Far", g_world.pos[0] + far_metres_, g_world.pos[1], g_world.pos[2]));
        }
        SetSpots(now);
    }
    static void SetSpots(const std::map<u32, Want>& now) {
        Exclusive l(g_spots_lock);
        std::erase_if(g_spots, [&](auto& s) {
            if (now.contains(s.first)) return false;
            ReleaseString(&s.second.title);
            return true;
        });
        for (const auto& [who, w] : now) {
            Spot& s = g_spots[who];
            std::memcpy(s.pos, w.pos, sizeof s.pos);
            if (s.title && s.text == w.text) continue;
            if (s.title) ReleaseString(&s.title);
            s.title = nullptr;                  // the map may still hold the old text: never write into it
            SetString(&s.title, w.text.data(), static_cast<i32>(w.text.size()));
            s.text = w.text;
        }
    }

    // Everything between a wanted name and the screen, the game's own instance included.
    std::string State() {
        const auto place = [](const float* p) { return Fmt("[%.1f,%.1f,%.1f]", p[0], p[1], p[2]); };
        Json j;
        std::lock_guard l(g_mutex);
        j.Bool("shown", shown_).Bool("private", g_private).Bool("broken", g_broken).Int("hud_calls", g_calls).Int("hud_thread", g_hud_thread).Int("this_thread", GetCurrentThreadId());
        j.Raw("look", "{" + LookNow() + "}").Int("wanted", static_cast<i64>(g_want.size())).Raw("labels", JsonList(g_labels, [&](const Label& x) {
            return Json().Int("who", x.who).Str("text", x.text).Int("id", x.entry->id).Raw("pos", place(x.entry->pos)).Num("metres", std::sqrt(x.entry->distance2), 1).Bool("private", x.block != nullptr).Object();
        }));
        std::vector<u8*> logics;
        u8* view = g_world.in ? At<u8*>(g_world.player, 0xC8) : nullptr;
        if (u8* hud = view ? At<u8*>(view, 0x8F0) : nullptr) {
            u8** all = At<u8**>(hud, 0x360);
            for (i32 i = 0; i < At<i32>(hud, 0x358); ++i) if (all[i] && At<void*>(all[i], 0) == LogicTable.at) logics.push_back(all[i]);
        }
        j.Raw("instances", JsonList(logics, [&](u8* p) {
            const List* list = At<List*>(p, 0xC0);
            std::string slots;
            for (int i = 0; i < kSlots; ++i) {
                const std::size_t s = 0xD0 + static_cast<std::size_t>(i) * 0x90;
                Json slot = Json().Int("id", At<i32>(p, s + 0x68)).Int("state", At<u8>(p, s + 0x6C)).Num("metres", At<float>(p, s + 0x80), 1);
                if (const Parts part = PartsOf(p, i); part.text) {
                    const u8* shared = At<u8*>(At<u8*>(part.text, 0x120), 0xB8);   // the game's own style: never another one than highlight_s 15
                    slot.Str("style", At<char*>(part.text, 0x188)).Int("letters", At<i32>(part.text, 0x3B8)).Raw("text", Fmt("[%.0f,%.0f,%.2f]", At<float>(part.text, 0x1E0), At<float>(part.text, 0x1E4), At<float>(part.text, 0xAC)));
                    slot.Raw("band", Fmt("[%.0f,%.0f,%.2f]", At<float>(part.band, 0x130), At<float>(part.band, 0x134), At<float>(part.band, 0xAC))).Num("up", -At<float>(part.layer, 0xD4), 1);
                    slot.Str("shared_style", Fmt("%s %d", At<char*>(shared, 0x28), At<i32>(shared, 0x58)));
                }
                slots += (slots.empty() ? "" : ",") + slot.Object();
            }
            return Json().Bool("game", list == GameList()).Int("names", list ? list->count : -1).Int("hides", At<i32>(p, 0x20) + At<i32>(p, 0x40) + At<i32>(p, 0x70)).Bool("visible", At<u8>(p, 0x28) != 0).Raw("slots", "[" + slots + "]").Object();
        }));
        if (List* list = GameList()) {          // why the HUD may be hidden: one word per part
            std::vector<u32> words(At<u32*>(list, 0x18), At<u32*>(list, 0x18) + std::clamp(At<i32>(list, 0x10), 0, 16));
            j.Raw("hidden", JsonList(words, [](u32 w) { return std::to_string(w); }));
        }
        AcquireSRWLockShared(&g_spots_lock);
        const std::string spots = JsonList(g_spots, [&](const auto& s) { return Json().Int("who", s.first).Str("text", s.second.text).Raw("pos", place(s.second.pos)).Object(); });
        ReleaseSRWLockShared(&g_spots_lock);
        j.Raw("map", Json().Bool("on", g_map).Raw("spots", spots).Int("icons", g_icons).Int("refused", g_refused).Int("titles", g_titles).Int("icon_thread", g_icon_thread).Int("title_thread", g_title_thread).Object());
        return Ok(j.Fields());
    }

    bool shown_ = true;
    u32 ring_ = 0;
    double ring_metres_ = 4, far_metres_ = 0;
    std::string ring_text_;
} g_names;
}  // namespace
} // namespace st2
