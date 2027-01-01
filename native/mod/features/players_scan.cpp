// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The scan of a player's Odradek: the others hear its pulse from where he stands. What it shows on the ground and marks is his own aid and stays
// with him. How his Odradek turns comes with the joints of his gear. docs/re/bodies-gear.md, "6c. The scan".
#include "../feature.hpp"
#include "../json.hpp"
#include "../session.hpp"
#include "../world.hpp"
#include "players.hpp"
#include "rate.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using namespace shared_world;

bind::Var<u8*> Survey{"gear", "SurveySystemPtr"};
bind::Fn<u8*(void* unused, const Guid* id)> FindObject{"gear", "FindObjectByUUID"};
bind::Fn<u8*(void* sound, const double* at)> SoundAt{"shots", "Sound_At"};
bind::Fn<u64(u8* system, u8** sound)> SoundSubmit{"shots", "Sound_Submit"};
bind::Var<u8*> SoundSystem{"shots", "SoundSystemPtr"};

constexpr std::size_t kScans = 0xA4, kPlace = 0x38;      // how many there were, i32; where the last one started, f64[3]
constexpr double kHeard = 150;                           // metres; the pulse itself reaches 50
constexpr Guid kPulse = {0xc74cfd13ca113782ull, 0xf6f946e0c17e2496ull};      // sd_hud_sonar_ping

class Scan : public Feature {
public:
    Scan() : Feature("scan", 15) {}
    void Types() override {
        session::OnEvent(kEvScan, false, [this](PlayerId from, Reader& r) {
            double at[3];
            for (double& v : at) v = r.Pod<double>();
            if (!r.done() || !std::isfinite(at[0] + at[1] + at[2]) || !heard_.try_emplace(from, 5, 1).first->second.Take(static_cast<double>(NowMs()))) { ++counters["bad"]; return; }
            Heard(from, at);
        });
    }
    void After(float) override {
        const u8* s = *Survey;
        if (!s || !g_world.in) { known_ = false; return; }
        const i32 n = At<i32>(s, kScans);
        const bool again = known_ && n != scans_;
        known_ = true;
        scans_ = n;
        if (!again) return;
        ++counters["own"];
        if (!Acting()) return;
        Bytes b;
        Writer w(b);
        w.Raw(s + kPlace, sizeof(double) * 3);
        session::Send(kEverybody, kEvScan, b);
    }

private:
    void Heard(PlayerId from, const double* told) {
        if (!g_world.in) return;
        const double* at = told;
        for (const players::Drawn& d : players::Bodies()) if (d.id == from) at = d.head;
        if (Dist(at, g_world.pos) > kHeard) { ++counters["far"]; return; }
        u8* resource = FindObject(nullptr, &kPulse);
        u8* sound = resource ? SoundAt(resource, at) : nullptr;
        if (!sound) { ++counters["no_sound"]; return; }
        reinterpret_cast<void (*)(u8*)>(At<void*>(At<void*>(sound, 0), 0x90))(sound);
        SoundSubmit(*SoundSystem, &sound);
        ++counters["heard"];
    }

    std::map<PlayerId, Allowance> heard_;
    bool known_ = false;
    i32 scans_ = 0;
} g_scan;
}  // namespace
} // namespace st2
