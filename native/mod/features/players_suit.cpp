// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The colours and patterns of the porter suits. Whatever the player lets the game put on his Sam, in the game's own menus, is what his body
// wears here and in the other games. It goes onto the single body, never into the material: two Tomorrows can differ. docs/re/suit.md
#include <fstream>
#include <mutex>
#include <optional>

#include "../feature.hpp"
#include "../hook.hpp"
#include "../json.hpp"
#include "../session_file.hpp"
#include "../transfer.hpp"
#include "players.hpp"
#include "players_bodies.hpp"
#include "players_suit.hpp"
#include "players_suit_rules.hpp"

namespace st2 {
namespace {
using players::Drawn;
using suit::Look;

bind::Fn<u8*(void* container, const void* type)> FindComponent{"suit", "EntityFindComponent"};
bind::Fn<u8*(void* unused, const Guid* id)> FindObject{"suit", "FindObjectByUUID"};
bind::Fn<u8*(u8* e, u8* variation)> AddVariation{"suit", "Entity_AddVariation"};
bind::Fn<void(u8* e, u8* component, u8 a)> RemoveComponent{"suit", "Entity_RemoveComponent"};
bind::Fn<void(u8* parts, const u32* id, const float* value, i32 count, const u32* part)> SetVariable{"suit", "ArtParts_SetShaderVariable"};
bind::Fn<void(void* drawable, u8* parts, const void* names, const void* node, u8* set)> ReplaceTextures{"suit", "ArtParts_ReplaceTextureSet"};
bind::Fn<void(void* drawable, u8* parts, const void* names, const void* node)> RestoreTextures{"suit", "ArtParts_RestoreTextureSet"};
bind::Var<u8*> Streaming{"suit", "StreamingManagerPtr"};
bind::Var<u8> EmptyPath{"suit", "EmptyPathString"};
bind::Fn<void(u8* mgr, void* ref, void* path, const Guid* id)> Register{"suit", "StreamingManager_Register"};
bind::Fn<void(u8* mgr, void* ref, char priority)> LoadRef{"suit", "StreamingManager_Load"};
bind::Var<u8> TControl{"suit", "DSPlayerModelControlComponentRtti"};
bind::Var<u8> TVariation{"suit", "RTTI_ArtPartsVariationResource"};
bind::Fn<void(u8* menu)> MenuOpen{"suit", "CostumeMenu_Open"}, MenuClose{"suit", "CostumeMenu_Close"};
bind::Fn<void(u8* state)> ToBlock{"suit", "SamLook_ToBlock"}, FromBlock{"suit", "SamLook_FromBlock"};
bind::Var<suit::Page*> Block{"suit", "SamLookBlockPtr"};
bind::Var<u8*> PlayerSystem{"suit", "PlayerSystemPtr"};
constexpr std::size_t kMenuOpen = 0x3A;                          // in the block

// Of the suits' shader, the same one for Sam, Tomorrow and the porters.
constexpr u32 kColour = 211533159, kPattern = 1425922776;
constexpr u32 kHerHoods[] = {0x353A946A, 0x506236FC};
// The parts of her suit that have it: body, collar, sleeves, the hood up and down.
constexpr u32 kHers[] = {0x6D95B8DD, 0x369142ED, 0x353A946A, 0x069C0378, 0x2D88FC99, 0x506236FC, 0x73207A14};
struct Names { i32 count = 0, room = 0; const u32* names = nullptr; };       // the engine's array

// The game's own changes to Sam for his patterns, and for the two metals: by the numbers in players_suit_rules.hpp.
constexpr Guid kChanges[suit::kPatterns] = {
    {}, {0x774d71f0129e1ecb, 0x95592bab25cfb5b0}, {0x154c0f888877f537, 0x61ba047a1f3531b9}, {0x6f4d5388d2259ad7, 0x92ffaa0f3d0327a1},
    {0xfd43af1232b0dfe2, 0x5fb831d33991be80}, {0x5141ae94445ef64b, 0xf9aab1e34e5ccaa4}, {0xba4de6ac7ce58562, 0xff260d067e7d58ad},
    {0x6048f80dd8896737, 0x0b633c084bd0a2a0}, {0x8b46920bcb6028a0, 0x3a7dcd598e53f0b1}, {0x7b4a75eeb36123e7, 0x7c6ff467b1576ea6},
    {0x574cc11d5e114e40, 0x349564c003c0ddb3}, {0x4940d25bfb452a68, 0x46d6b7da38f11189}, {0x90469d848b8e3124, 0x45fbe2eda19e168c},
    {0x8444038c67359c3b, 0xd12ffee78387e787}, {0x9f4d5a2ab7681b82, 0x4dd121d702c1268d}};
constexpr Guid kGoldChange{0x36439fc9d410036a, 0xc410d93e873be39a}, kMirrorChange{0x4145e3613f9d9b8a, 0x65ecac238310e3a8};

// Sam's suit as the game loads it, patterns and all. Kept from the first pattern on: he may be out of his suit while somebody else wears one.
constexpr Guid kSamsSuit{0x0542195088f7e83f, 0x0747991ac0ec29a6};
void HoldPatterns() {
    static void* ref = nullptr;
    if (ref || !*Streaming) return;
    Register(*Streaming, &ref, EmptyPath.at, &kSamsSuit);
    LoadRef(*Streaming, &ref, 7);
}
u8* ChangeOf(const Look& l) {
    HoldPatterns();
    const Guid& id = l.pattern ? kChanges[l.pattern] : l.colour == suit::kGold ? kGoldChange : kMirrorChange;
    u8* r = FindObject(nullptr, &id);
    return r && reinterpret_cast<void* (*)(void*)>((*reinterpret_cast<void***>(r))[0])(r) == TVariation.at ? r : nullptr;
}

class Suits : public Feature {
public:
    Suits() : Feature("suit", 13) {}
    void Setup() override {
        // Without them the suits are as good as ever, only a choice is not kept.
        hook::Install(MenuOpen, +[](u8* menu) { open_original(menu); Opened(menu); }, &open_original);
        hook::Install(MenuClose, +[](u8* menu) { close_original(menu); Closed(); }, &close_original);
    }
    void SessionStart() override {
        others_.clear();
        for (const auto& u : session::All(kLook)) Take(u);
        told_.reset();                                   // the object is new: feature players has just made it
    }
    void Before(float) override {
        for (const auto& u : session::Updates(kLook)) Take(u);
        if (!session::Up()) others_.clear();
        if (!g_world.in || world_ != g_world.serial) {
            world_ = g_world.serial;
            worn_.clear();
            own_body_ = menu_body_ = {};
        }
        if (!g_world.in) return;
        PutBack();
        const auto& bodies = players::Bodies();
        std::erase_if(worn_, [&](const auto& x) { return std::none_of(bodies.begin(), bodies.end(), [&](const Drawn& d) { return d.id == x.first; }); });
        for (const Drawn& d : bodies) {
            const auto it = others_.find(d.id);
            Dress(worn_[d.id], d.entity, d.id == players::kEcho ? test_.value_or(own_) : it != others_.end() ? it->second : Look{});
        }
        state = FeatureState::ok;
    }
    // His Sam has decided in this very update, whatever menu it came from.
    void After(float) override {
        LearnChoice();
        if (g_world.in && bodies::Usable(g_world.entity)) ReadLook(g_world.entity, own_);
        if (!session::Up() || told_ == own_) return;
        told_ = own_;
        session::Set(MakeKey(kLook, MadeId(session::Self(), 0)), 1, suit::Encode(own_));
        ++counters["told"];
    }
    u8 ChosenHead() const {
        if (put_back_ != g_world.serial) return 0;
        return static_cast<u8>((kept_.Has(suit::kCap) ? bodies::kHat : 0) | (kept_.Has(suit::kMask) || kept_.Has(suit::kGlasses) ? bodies::kFace : 0));
    }
    void Own(u8* body) { Dress(own_body_, body, own_); }
    void Menu(u8* body, u8* sam) {
        ReadLook(sam, menu_);
        Dress(menu_body_, body, menu_);
    }

    // suit state | test <pattern> <colour>|off      for the test body, player 254
    std::string Command(const std::vector<std::string>& a) override {
        const auto say = [](const Look& l) { return Fmt("%d/%d", l.pattern, l.colour); };
        if (a.size() == 2 && a[0] == "test" && a[1] == "off") { test_.reset(); return Ok(); }
        if (a.size() == 3 && a[0] == "test") {
            const Look l{static_cast<u8>(std::atoi(a[1].c_str())), static_cast<u8>(std::atoi(a[2].c_str()))};
            if (!suit::Sane(l)) return Fail("no such look");
            test_ = l;
            return Ok();
        }
        if (a.size() != 1 || a[0] != "state") return Fail("state, test <pattern> <colour>|off");
        return Ok(Json().Str("own", say(own_)).Str("body", own_body_.done ? say(own_body_.as) : "none").Str("kept", KeptText()).Bool("put_back", put_back_ == g_world.serial)
                      .Raw("told", JsonList(others_, [&](const auto& x) { return Json().Int("player", x.first).Str("look", say(x.second)).Object(); }))
                      .Raw("worn", JsonList(worn_, [&](const auto& x) { return Json().Int("player", x.first).Str("look", x.second.done ? say(x.second.as) : "none").Object(); })).Fields());
    }

private:
    struct Worn {
        Guid body;                   // the entity; another one when it was made anew
        bool done = false;
        Look as;                     // the player's, as it was last put on
        u8* change = nullptr;        // the game's own change on it: a component
        const void* node = nullptr;  // hers: the textures put in there
        u64 next = 0;                // ms: when to look for a pattern again
    };

    void Take(const session::Update& u) {
        const PlayerId who = MadeBy(u.key);
        if (who == session::Self() || u.id() != MadeId(who, 0)) return;
        if (u.removed) { others_.erase(who); return; }
        if (u.data.size() > 1 && !u.data[1].empty() && !suit::Decode(u.data[1], others_[who])) ++counters["bad_looks"];
    }

    // ---- what this player chose in the game's own menu
    static void Opened(u8* menu) { std::lock_guard l(menu_lock); open = Visit{menu, **Block, {}, {}}; }
    static void Closed() {
        std::lock_guard l(menu_lock);
        if (open) { open->after = **Block; closed = open; }
        open.reset();
    }
    // Who takes the cap off and puts the same one on again has chosen it.
    static void WatchMenu() {
        std::lock_guard l(menu_lock);
        if (open) for (std::size_t i = 0; i < 4; ++i) if (At<u8>(open->menu, 0x358 + i) != open->before[i]) open->touched[i] = 1;
    }
    static std::filesystem::path KeptFile() { return std::filesystem::path(Dir()) / Wide(Fmt("look-%016llx.st2", static_cast<unsigned long long>(transfer::Player()))); }
    void ReadKept() {
        if (std::exchange(read_, true)) return;
        std::ifstream in(KeptFile(), std::ios::binary);
        if (in && !kept_.Read({std::istreambuf_iterator<char>(in), {}})) LogError("suit: the file with this player's look is damaged and not used");
    }
    void LearnChoice() {
        WatchMenu();
        std::optional<Visit> menu;
        { std::lock_guard l(menu_lock); menu.swap(closed); }
        if (!menu) return;
        ReadKept();
        if (!kept_.Learn(menu->before, menu->after, menu->touched)) return;
        ++counters["chosen"];
        if (!kept::WriteWhole(KeptFile(), {kept_.File()})) LogError("suit: this player's look could not be kept");
    }
    // The host's world has the host's look on this Sam. Once it stands he gets his own back, by what the menu does when it closes.
    void PutBack() {
        if (put_back_ == g_world.serial || !session::GuestRole() || !Acting() || !bodies::Usable(g_world.entity)) return;
        u8* sam = At<u8*>(g_world.entity, 0x56D0);
        // Until the game itself has put on what the save says, the block would be filled with something else.
        const bool still = sam && *Block && !(**Block)[kMenuOpen] && At<u8>(sam, 0x16CAC) == At<u8>(sam, 0x16CAD) && At<u32>(sam, 0x16CB0) == At<u32>(sam, 0x16CB4) &&
                           At<u8>(sam, 0x16CC4) == At<u8>(sam, 0x16CC5);
        const u64 now = NowMs();
        if (!still || calm_world_ != g_world.serial) { calm_world_ = g_world.serial; calm_ = now; return; }
        if (now - calm_ < 500) return;
        put_back_ = g_world.serial;
        ReadKept();
        if (!kept_.Any()) return;
        ToBlock(sam);
        **Block = kept_.Over(**Block);
        FromBlock(sam);
        if (*PlayerSystem) std::memcpy(*PlayerSystem + 0x2263F8, &(**Block)[0x2C], 12);
        ++counters["put_back"];
    }
    std::string KeptText() const {
        std::string s;
        const suit::Page p = kept_.Over({});
        for (const suit::Choice& c : suit::kChoices) if (kept_.Has(c.at)) { s += Fmt(s.empty() ? "%02x:" : " %02x:", c.at); for (u8 i = 0; i < c.size; ++i) s += Fmt("%02x", p[c.at + i]); }
        return s;
    }
    inline static void (*open_original)(u8*) = nullptr;
    inline static void (*close_original)(u8*) = nullptr;
    inline static std::mutex menu_lock;
    struct Visit { u8* menu; suit::Page before, after, touched; };
    inline static std::optional<Visit> open, closed;
    suit::Kept kept_;
    bool read_ = false;
    u32 put_back_ = 0, calm_world_ = 0;
    u64 calm_ = 0;

    static void ReadLook(u8* sam, Look& out) {
        if (const u8* c = FindComponent(sam + 0xA0, TControl.at); c && At<u8*>(c, 0x48) == sam) suit::Wanted(At<u8>(c, 0x2E08), At<float>(c, 0x2E20), out);
    }
    enum class Cut { none, sam, tomorrow };
    static Cut CutOf(u8* e) {
        const u64* ref = At<const u64*>(e, 0x68);
        const u8* r = ref && ref[0] && static_cast<signed char>(ref[1] >> 52) < 0 ? At<const u8*>(reinterpret_cast<u8*>(ref[0]), 0x20) : nullptr;
        static const bodies::Kind *const sam = bodies::FindKind("sam"), *const tomorrow = bodies::FindKind("tomorrow");
        // Our copy of a description has a name of its own in the first half.
        return !r ? Cut::none : At<Guid>(r, 0x10).b == tomorrow->resource.b ? Cut::tomorrow : At<Guid>(r, 0x10).b == sam->resource.b ? Cut::sam : Cut::none;
    }
    static void Variable(u8* e, u32 id, float value, u32 part = 0) {   // 0: every part
        const float v[4] = {value};
        SetVariable(At<u8*>(e, 0xD8), &id, v, 1, &part);
    }
    void Dress(Worn& w, u8* e, Look want) {
        const Guid id = At<Guid>(e, 0x10);
        if (w.body != id) { w = {}; w.body = id; }
        const Cut cut = CutOf(e);
        if (cut == Cut::none || !At<u8*>(e, 0xD8)) return;
        if (w.done && w.as == want) return;
        const Look asked = want;
        if (cut == Cut::tomorrow) want = suit::OnTomorrow(want);
        const bool textures = want.pattern || want.colour > suit::kColours;
        u8* change = nullptr;
        if (textures) {
            const u64 now = NowMs();
            if (now < w.next) return;
            w.next = now + 1000;
            if (!(change = ChangeOf(want))) { ++counters["not_loaded"]; return; }
        }
        // A new body has the plain suit on.
        if (w.change) RemoveComponent(e, w.change, 1);
        if (w.node) RestoreTextures(nullptr, At<u8*>(e, 0xD8), &kHerNames, w.node);
        w.change = nullptr;
        w.node = nullptr;
        if (cut == Cut::sam && change) w.change = AddVariation(e, change);
        else if (change) w.node = Pattern(e, change);
        Variable(e, kColour, textures ? suit::kPlain : want.colour);
        if (cut == Cut::tomorrow) for (const u32 hood : kHerHoods) Variable(e, kColour, suit::HoodOnTomorrow(asked, want), hood);
        Variable(e, kPattern, want.pattern && !(want.pattern == suit::kPizza || want.pattern == suit::kAsus) ? 1.f : 0.f);
        w.as = asked;
        w.done = true;
        w.next = 0;
        ++counters["dressed"];
    }
    // The change names the parts of Sam's suit; its texture goes onto hers.
    static const void* Pattern(u8* e, u8* change) {
        u8** list = At<u8**>(change, 0x48);
        for (i32 i = 0; i < At<i32>(change, 0x40) && list; ++i) {
            u8* set = At<u8*>(list[i], 0x28);
            if (!set || At<i32>(list[i], 0x30) < 8) continue;    // the second one, with two parts, is for his gloves
            const void* node = list[i] + 0x20;
            ReplaceTextures(nullptr, At<u8*>(e, 0xD8), &kHerNames, node, set);
            return node;
        }
        return nullptr;
    }
    static constexpr Names kHerNames{static_cast<i32>(std::size(kHers)), static_cast<i32>(std::size(kHers)), kHers};

    Look own_;                       // the own Sam's, as last seen
    std::optional<Look> told_, test_;
    std::map<PlayerId, Look> others_;
    std::map<PlayerId, Worn> worn_;
    Worn own_body_, menu_body_;
    Look menu_;
    u32 world_ = 0;
} g_suits;
}  // namespace

void players::OwnSuit(u8* body) { g_suits.Own(body); }
void players::MenuSuit(u8* body, u8* sam) { g_suits.Menu(body, sam); }
u8 players::ChosenHead() { return g_suits.ChosenHead(); }
}  // namespace st2
