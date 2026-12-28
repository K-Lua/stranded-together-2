// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The local player as the character he picked. The game goes on with its Sam: only his body is unseen, and the chosen one hangs on him
// in his pose (Body::Wear). Gear, cargo and weapons stay the real ones. Sam is hidden only while the other body is there to be seen;
// whenever something is in doubt the player sees Sam. docs/re/bodies-anim.md, section 10
#include <array>
#include <set>

#include "../characters.hpp"
#include "../feature.hpp"
#include "../json.hpp"
#include "../world.hpp"
#include "players.hpp"
#include "players_bodies.hpp"

namespace st2 {
namespace {
bind::Fn<u8*(void* container, const void* type)> FindComponent{"self", "EntityFindComponent"};
bind::Fn<void(u8* e, u8 on)> SetHidden{"self", "Entity_SetHidden"};
bind::Var<u8> TControl{"self", "DSPlayerModelControlComponentRtti"};
bind::Var<SRWLOCK> TreeLock{"self", "g_EntityTreeLock"};

// The game's switchboard for the parts of Sam's body: for each part a set of reasons not to show it. The game has 37, this one is ours.
constexpr u64 kOurs = 1ull << 63;
constexpr std::size_t kParts = 0x93;
constexpr std::size_t kIndexOf = 0x58, kReasons = 0x5A8, kInverse = 0x2A80;   // in the component: i32 (8 apart), u64, u8 per part
// His exoskeleton stays: nobody else has one, and it follows the joints.
constexpr u32 kExoskeleton[] = {0x7B7E6305, 0x4446CA82, 0x11783C3E, 0x3B9973B8, 0x07328812, 0x4225024C, 0x32BAF632, 0x17C3BE65, 0x68D93105};
// Entities worn like a skin over his body: boots, combat gloves, climbing gloves.
constexpr Guid kSkins[] = {{0x3344c3d57fcf063b, 0x0f8b9d4e86b675a1}, {0x8d440903b80f176c, 0x3d4ba5ddb9c68e92}, {0xa64faa665b8433ec, 0xcf1ed3adfa9c41b3}};

// The parts to switch off so that nothing of his body is left: the topmost ones the switchboard knows. What hangs on them goes with them,
// and what the game itself wants of those stays readable for feature gear.
bool HideParts(u8* sam, bool hide) {
    u8* control = FindComponent(sam + 0xA0, TControl.at);
    u8* parts = At<u8*>(sam, 0xD8);
    const u8* resource = parts ? At<const u8*>(parts, 0x30) : nullptr;
    u8* list = parts ? At<u8*>(parts, 0x58) : nullptr;
    const u32* names = resource ? At<const u32*>(resource, 0x90) : nullptr;
    if (!control || At<u8*>(control, 0x48) != sam) return false;
    u64* reasons = &At<u64>(control, kReasons);
    if (!hide) {
        for (std::size_t k = 1; k < kParts; ++k) reasons[k] &= ~kOurs;
        return true;
    }
    constexpr i32 kMost = 512;
    const i32 n = list && names ? std::min(At<i32>(parts, 0x50), At<i32>(resource, 0x88)) : 0;
    if (n <= 0 || n > kMost) return false;
    std::array<u8, kMost> known{};                       // controller -> part, 0: the switchboard has none
    for (std::size_t k = 1; k < kParts; ++k)
        if (const i32 i = At<i32>(control, kIndexOf + 8 * k); i >= 0 && i < n) known[static_cast<std::size_t>(i)] = static_cast<u8>(k);
    bool any = false;
    for (i32 i = 0; i < n; ++i) {
        const u8 k = known[static_cast<std::size_t>(i)];
        if (!k) continue;
        bool top = std::find(std::begin(kExoskeleton), std::end(kExoskeleton), names[i]) == std::end(kExoskeleton) && !At<u8>(control, kInverse + k);
        u8* up = At<u8*>(list, static_cast<std::size_t>(i) * 0x30 + 0x10);
        for (int steps = 0; top && up && steps < 32; ++steps, up = At<u8*>(up, 0x10)) {
            const std::ptrdiff_t at = (up - list) / 0x30;
            top = !(at >= 0 && at < n && known[static_cast<std::size_t>(at)]);
        }
        if (top) reasons[k] |= kOurs;                    // applied by the game in this very update
        else reasons[k] &= ~kOurs;
        any |= top;
    }
    return any;
}
// By the flag for scenes, which the player's own equipment leaves alone. Only what was hidden here is shown again.
void HidePieces(u8* sam, u8 covers, bool hide, u8 chosen = 0) {
    static std::set<Guid> hidden;
    std::array<u8*, 128> kids{};
    std::size_t n = 0;
    {
        HoldSrw tree(&*TreeLock, HoldSrw::shared);
        for (u8* c = At<u8*>(sam, 0x88); c && n < kids.size(); c = At<u8*>(c, 0x90)) kids[n++] = c;
    }
    for (std::size_t i = 0; i < n; ++i) {
        u8* e = kids[i];
        const u64* ref = At<const u64*>(e, 0x68);
        const u8* resource = ref && ref[0] && static_cast<signed char>(ref[1] >> 52) < 0 ? At<const u8*>(reinterpret_cast<u8*>(ref[0]), 0x20) : nullptr;
        if (!resource || !bodies::Usable(e)) continue;
        const Guid id = At<Guid>(resource, 0x10), own = At<Guid>(e, 0x10);
        const bool to = hide && (std::find(std::begin(kSkins), std::end(kSkins), id) != std::end(kSkins) || players::Covered(id, covers, chosen));
        if (!to && !hidden.contains(own)) continue;
        if ((At<u64>(e, 0x98) >> 2 & 1) != static_cast<u64>(to)) SetHidden(e, to);
        if (to) hidden.insert(own);
        else hidden.erase(own);
    }
}

class SelfView : public Feature {
public:
    SelfView() : Feature("self", 12) {}
    void Before(float) override {
        if (Guarded("self", [this] { Step(); })) return;
        // Whatever went wrong, the player must not be left without a body.
        Guarded("self", [this] { ShowSam(); });
        body_.reset();
        if (++faults >= 3) { state = FeatureState::failed; Note("stopped after three faults"); }
    }
    // A scene, the camera or photo mode may have taken Sam from the picture, or given him back, in this very update.
    void After(float) override { if (shown_ && Sam()) body_->Display(SamSeen()); }

    // self state | as <character>|picked
    std::string Command(const std::vector<std::string>& a) override {
        if (a.size() == 2 && a[0] == "as") {
            if (a[1] != "picked" && !bodies::FindKind(a[1])) return Fail("no such character");
            test_ = a[1] == "picked" ? "" : a[1];
            return Ok();
        }
        if (a.size() != 1 || a[0] != "state") return Fail("state, as <character>|picked");
        return Ok(Json().Str("as", Model()).Bool("shown", shown_).Bool("sam_hidden", hidden_ != nullptr).Str("body", body_ ? body_->Describe() : "none").Fields());
    }

    std::string Model() const { return !test_.empty() ? test_ : session::HostRole() || session::GuestRole() ? g_set.model : kHostCharacter; }

private:
    static bool SamSeen() { const u64 f = At<u64>(g_world.entity, 0x98); return (f >> 1 & 1) && !(f >> 2 & 1) && !(f >> 9 & 1); }
    // His Sam, also while the loading screen is still up: the character is on him when the picture comes, textures and all.
    static u8* Sam() {
        if (!bodies::Usable(g_world.entity)) return nullptr;
        return g_world.in || (game::StateId() == 5 && !game::LoadBusy() && !g_world.bit(24) && !g_world.bit(31) && !g_world.bit(67)) ? g_world.entity : nullptr;
    }
    // Scenes and private rooms are Sam's.
    static bool Fits() { return (!g_world.in || g_world.phase == Phase::world || g_world.phase == Phase::dead) && !g_world.bit(6) && !g_world.bit(19) && !g_world.bit(20); }

    void Step() {
        const bodies::Kind* k = bodies::FindKind(Model());
        const bool own = !k || std::string_view(k->name) == kHostCharacter;
        u8* sam = Sam();
        // The same Sam can come out of a moment of darkness in which his body was let go, and into a scene or a private room, which have no other.
        if (sam && hidden_ && !shown_) { if (sam == hidden_) Uncover(sam); hidden_ = nullptr; }
        if (own && !body_) return;                       // as if none of this was there
        if (sam && !g_world.in) bodies::Observe(sam);    // his pose: feature players reads it only once the world is in
        if (body_ && (own || &body_->kind != k || !sam || sam != sam_)) {
            // What Sam had on belongs to the world that is gone, unless he is still there.
            if (sam && sam == sam_) ShowSam();
            shown_ = false;
            body_.reset();
        }
        // Loaded from the title menu on, so that nobody waits for it in the world.
        const bodies::Load load = own || g_world.phase == Phase::boot ? bodies::Load::none : bodies::Want(*k);
        if (own || !sam || load == bodies::Load::failed) { state = own ? FeatureState::off : FeatureState::waiting; return; }
        if (!body_) {
            if (!Fits()) return;
            // An identity is never used twice: the engine ends itself when two entities share one.
            body_ = std::make_unique<bodies::Body>(*k, Guid{0x5354320053454C00ull | (++made_ & 0xFF), NowMs() << 8 | (made_ >> 8 & 0xFF)});
            sam_ = sam;
        }
        const bool ready = body_->Wear(sam);
        const u64 now = NowMs();
        if (!ready || !Fits()) { if (shown_) ShowSam(); }
        else if (HideParts(sam, true)) {
            hidden_ = sam;
            HidePieces(sam, k->covers, true);
            if (now >= next_look_) { players::LikeSam(body_->entity()); next_look_ = now + 200; }
            if (!shown_) { ++counters["shown"]; Log("self: seen as %s", k->name); }
            shown_ = true;
            body_->Display(SamSeen());
        } else if (shown_) ShowSam();
        state = shown_ ? FeatureState::ok : FeatureState::waiting;
    }
    void ShowSam() {
        if (shown_) { ++counters["back_to_sam"]; Log("self: seen as Sam"); }
        shown_ = false;
        if (body_) body_->Display(false);
        if (!sam_ || Sam() != sam_) return;              // Step does it when he is back
        Uncover(sam_);
        hidden_ = nullptr;
    }
    static void Uncover(u8* sam) {
        HideParts(sam, false);
        HidePieces(sam, bodies::kHat | bodies::kFace, false);
    }

    std::unique_ptr<bodies::Body> body_;
    std::string test_;
    u8* sam_ = nullptr;                  // the one the body was made for
    u8* hidden_ = nullptr;               // whose parts are hidden
    u32 made_ = 0;
    u64 next_look_ = 0;
    bool shown_ = false;                 // the body instead of Sam
} g_self_view;
}  // namespace

std::string players::OwnCharacter() { return g_self_view.Model(); }
bool players::HideSam(u8* sam, u8 covers, bool hide, u8 chosen) {
    const bool done = HideParts(sam, hide);
    HidePieces(sam, covers, hide && done, chosen);
    return done;
}
} // namespace st2
