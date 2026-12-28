// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The figure in the game's menus. It is a second Sam who stands in a place of his own ("Akukan" in the game's names) and sleeps while no
// menu shows him. The player's character is put on him as on the real one. In doubt he is Sam. docs/re/suit.md, section 6
#include "../characters.hpp"
#include "../feature.hpp"
#include "../json.hpp"
#include "players.hpp"
#include "players_bodies.hpp"

namespace st2 {
namespace {
bind::Var<u8*> Subspace{"menu_body", "SubspaceManagerPtr"};
bind::Var<u8*> Block{"menu_body", "SamLookBlockPtr"};

class MenuBody : public Feature {
public:
    MenuBody() : Feature("menu_body", 14) {}
    void Before(float) override {
        if (Guarded("menu_body", [this] { Step(); })) return;
        Guarded("menu_body", [this] { ShowSam(); });
        body_.reset();
        if (++faults >= 3) { state = FeatureState::failed; Note("stopped after three faults"); }
    }
    void After(float) override { if (shown_ && Figure() == sam_) body_->Display(Seen(sam_)); }
    std::string Command(const std::vector<std::string>& a) override {
        if (a.size() != 1 || a[0] != "state") return Fail("state");
        u8* sam = Figure();
        return Ok(Json().Bool("figure", sam != nullptr).Str("flags", sam ? Fmt("%llx", At<u64>(sam, 0x98)) : "").Bool("shown", shown_).Str("body", body_ ? body_->Describe() : "none").Fields());
    }

private:
    static bool Seen(const u8* e) { const u64 f = At<u64>(e, 0x98); return (f >> 1 & 1) && !(f >> 2 & 1) && !(f >> 9 & 1); }
    // While a menu shows him.
    static u8* Figure() {
        const u8* place = g_world.in ? *Subspace : nullptr;
        u8* weak = place ? At<u8*>(place, 0x38) : nullptr;
        u8* e = weak ? weak - 0x20 : nullptr;
        return bodies::Usable(e) && !(At<u64>(e, 0x98) >> 9 & 1) ? e : nullptr;
    }
    // The page of the looks that is open: what the cursor is on is seen there, be it the host's.
    static u8 Chosen() {
        const u8* b = *Block;
        return !b || !b[0x3A] ? u8{0} : b[0x3B] == 3 ? bodies::kHat : b[0x3B] == 4 ? bodies::kFace : u8{0};
    }
    void Step() {
        const bodies::Kind* k = session::HostRole() || session::GuestRole() ? bodies::FindKind(g_set.model) : nullptr;
        const bool own = !k || std::string_view(k->name) == kHostCharacter;
        state = FeatureState::ok;                     // also for him who plays Sam and needs nothing here: `off` would be for good
        if (body_ && world_ != g_world.serial) { shown_ = false; body_.reset(); }      // he went with his world
        u8* sam = own ? nullptr : Figure();
        if (!sam || bodies::Want(*k) != bodies::Load::ready) return;
        if (body_ && sam != sam_) { shown_ = false; body_.reset(); }
        if (!body_) {
            body_ = std::make_unique<bodies::Body>(*k, Guid{0x5354320053464D00ull | (++made_ & 0xFF), NowMs() << 8 | (made_ >> 8 & 0xFF)});
            sam_ = sam;
            world_ = g_world.serial;
        }
        if (!body_->Wear(sam, true) || !players::HideSam(sam, k->covers, true, Chosen())) { if (shown_) ShowSam(); return; }
        players::LikeMenuSam(body_->entity(), sam);
        if (!shown_) ++counters["shown"];
        shown_ = true;
        body_->Display(Seen(sam));
    }
    void ShowSam() {
        if (std::exchange(shown_, false)) ++counters["back_to_sam"];
        if (body_) body_->Display(false);
        if (sam_ && Figure() == sam_) players::HideSam(sam_, bodies::kHat | bodies::kFace, false);
    }

    std::unique_ptr<bodies::Body> body_;
    u8* sam_ = nullptr;
    u32 world_ = 0, made_ = 0;
    bool shown_ = false;
} g_menu_body;
}  // namespace
} // namespace st2
