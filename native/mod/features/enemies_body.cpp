// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "enemies_body.hpp"

#include <unordered_map>

#include "enemies_game.hpp"
#include "players_bodies.hpp"
#include "world_common.hpp"

namespace st2::npc {
namespace {
using shared_world::Srw;
bind::Var<u8> ModelTable{"players", "SkinnedModel_vt"};
bind::Fn<void(u8* pose, i32 first, i32 count)> ModelMatrices{"players", "Pose_ModelMatrices"};
bind::Fn<void(u8* pose, void* boxes, void* bounds)> Bounds{"players", "Pose_Bounds"};
bind::Var<u8> TWeapon{"shots", "RTTI_DSWeaponEntity"};
bind::Var<u8> THangs{"gear", "RTTI_AttachToHelperMover"};
bind::Var<SRWLOCK> TreeLock{"shots", "g_EntityTreeLock"};
bind::Fn<u64(u8* weapon, const Guid* link, u8* parent, const float* local, u32 mode)> Hang{"enemies", "Weapon_AttachTo"};

SRWLOCK g_table = SRWLOCK_INIT;            // shared while a pose is read or written, exclusive while a puppet comes or goes
std::unordered_map<const u8*, Puppet*> g_puppets;   // by model
std::atomic<double> g_ms{0};
std::atomic<i64> g_spent{0};

bool Is(u8* object, const void* type) {
    void* t = reinterpret_cast<void* (*)(void*)>((*reinterpret_cast<void***>(object))[0])(object);
    for (int i = 0; t && i < 32; ++i) {
        if (t == type) return true;
        if (At<u8>(t, 4) != 4 || !At<u8>(t, 6)) return false;
        t = *At<void**>(t, 0x58);
    }
    return false;
}
// The pose the model has just been given (docs/re/bodies-anim.md, 6). nullptr: none that could be written.
u8* PoseOf(u8* model, u16& joints) {
    u8* p = model + 0xD0 + (At<u32>(model, 0x230) & 1) * 0xB0;
    const u8* skeleton = At<u8*>(p, 0x20);
    const u32 n = skeleton ? At<u32>(skeleton, 0x20) : 0;
    joints = static_cast<u16>(n);
    return n && n <= 2048 && At<u8*>(skeleton, 0x28) && At<u8*>(p, 0x30) && At<u8*>(p, 0x38) - At<u8*>(p, 0x30) == n * static_cast<std::ptrdiff_t>(sizeof(Joint)) ? p : nullptr;
}
template <class F> void EachWeapon(u8* entity, F f) {
    int n = 0;
    for (u8* c = At<u8*>(entity, 0x88); c && n < 64; c = At<u8*>(c, 0x90), ++n)
        if (u8* mover = Is(c, TWeapon.at) ? At<u8*>(c, 0xC0) : nullptr; mover && Is(mover, THangs.at)) f(c, mover);
}
Arm ArmOf(u8* weapon, u8* mover) {
    Arm a;
    a.weapon = At<u16>(weapon, 0x2188);
    a.link = At<Guid>(mover, 0xD0);
    std::memcpy(a.local, mover + 0x60, sizeof a.local);
    return a;
}
} // namespace

std::shared_ptr<Puppet> Puppet::Of(u8* entity) {
    u8* model = At<u8*>(entity, 0xC8);
    if (!model || At<u8*>(model, 0) != ModelTable.at) return nullptr;
    std::shared_ptr<Puppet> p(new Puppet(entity, model));
    Srw l(&g_table, true);
    g_puppets[model] = p.get();
    return p;
}
Puppet::~Puppet() {
    Srw l(&g_table, true);
    if (const auto i = g_puppets.find(model_); i != g_puppets.end() && i->second == this) g_puppets.erase(i);
}
void Puppet::Clock(double ms) { g_ms = ms; }
i64 Puppet::Spent() { return g_spent.exchange(0); }
void Puppet::Setup() { bodies::g_on_animated = &Animated; }
void Puppet::Watch() { Srw l(&lock_, true); want_ = true; }
bool Puppet::Seen(BodyPose& out, double& ms) {
    Srw l(&lock_, true);
    if (seen_.empty()) return false;
    ms = seen_ms_;
    out = TakeBody(seen_.data(), rest_.data(), static_cast<u16>(seen_.size()), human_);
    seen_.clear();
    return true;
}
void Puppet::Show(BodyPose p) { Srw l(&lock_, true); show_ = std::move(p); shows_ = true; }
void Puppet::Free() { Srw l(&lock_, true); shows_ = false; }

void Puppet::Animated(u8* model) {
    Srw l(&g_table, false);
    const auto i = g_puppets.find(model);
    if (i == g_puppets.end()) return;
    const Stopwatch watch{g_spent};
    if (At<u8*>(model, 0x48) != i->second->entity_) return;   // another one's now, at the same address
    u16 joints = 0;
    if (u8* p = PoseOf(model, joints)) i->second->Work(p, joints);
}
void Puppet::Work(u8* p, u16 joints) {
    Srw l(&lock_, true);
    Joint* j = At<Joint*>(p, 0x30);
    const u8* skeleton = At<u8*>(p, 0x20);
    const Joint* rest = At<Joint*>(skeleton, 0x28);
    if (want_) {
        want_ = false;
        human_ = joints == pose::kJoints && At<u32>(skeleton, 0x80) == pose::kHumanLayout;
        rest_.assign(rest, rest + joints);
        seen_.assign(j, j + joints);
        seen_ms_ = g_ms;
    }
    const u64 now = NowMs();
    const float step = static_cast<float>(std::min<u64>(now - last_ms_, 100)) / 250;
    last_ms_ = now;
    weight_ = std::clamp(weight_ + (shows_ ? step : -step), 0.f, 1.f);
    if (weight_ <= 0 || show_.joints != joints) return;
    PutBody(show_, j, rest, weight_);
    ModelMatrices(p, 0, joints);
    At<u32>(p, 0x28) = 3;
    if (At<u32>(model_, 0x358)) Bounds(p, model_ + 0x328, model_ + 0x300);
}

std::vector<float> LimbsAt(u8* entity) {
    std::vector<float> v;
    u8* model = At<u8*>(entity, 0xC8);
    u16 joints = 0;
    const u8* p = model && At<u8*>(model, 0) == ModelTable.at ? PoseOf(model, joints) : nullptr;
    const float* m = p && joints == pose::kJoints ? At<const float*>(p, 0x40) : nullptr;
    if (m) for (const int j : {9, 39, 65, 70, 32}) for (int i = 0; i < 3; ++i) v.push_back(m[j * 12 + i * 4 + 3]);
    return v;
}
std::vector<Arm> ArmsOf(u8* entity) {
    std::vector<Arm> v;
    Srw l(&*TreeLock, false);
    EachWeapon(entity, [&](u8* weapon, u8* mover) { if (v.size() < 4) v.push_back(ArmOf(weapon, mover)); });
    return v;
}
int HangArms(u8* entity, const std::vector<Arm>& arms) {
    std::vector<std::pair<u8*, const Arm*>> todo;            // attaching takes the lock itself
    {
        Srw l(&*TreeLock, false);
        std::vector<bool> used(arms.size());
        EachWeapon(entity, [&](u8* weapon, u8* mover) {
            const Arm is = ArmOf(weapon, mover);
            for (std::size_t i = 0; i < arms.size(); ++i) if (!used[i] && arms[i].weapon == is.weapon) {
                used[i] = true;
                if (!(arms[i] == is)) todo.push_back({weapon, &arms[i]});
                break;
            }
        });
    }
    for (const auto& [weapon, arm] : todo) { alignas(32) float m[16]; std::memcpy(m, arm->local, sizeof m); Hang(weapon, &arm->link, entity, m, 0); }
    return static_cast<int>(todo.size());
}

} // namespace st2::npc
