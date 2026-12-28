// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "status.hpp"

#include <algorithm>

#include "feature.hpp"
#include "json.hpp"
#include "title.hpp"
#include "transfer.hpp"
#include "world.hpp"

namespace st2::status {
namespace {
double g_fps = 0, g_avg = 0, g_max = 0, g_sum = 0, g_top = 0, g_long = 0, g_longest = 0;   // the last two: whole frames
unsigned g_n = 0;
u64 g_from = 0;
const u64 g_start = NowMs();
}
std::string Make() {
    std::vector<std::string> bits;
    for (unsigned i = 0; i < 128; ++i) if (g_world.bit(i)) bits.push_back(game::kBitNames[i] ? game::kBitNames[i] : "b" + std::to_string(i));
    Json g;
    g.Str("phase", kPhaseNames[static_cast<int>(g_world.phase)]).Int("area", g_world.area).Raw("pos", Fmt("[%.2f,%.2f,%.2f]", g_world.pos[0], g_world.pos[1], g_world.pos[2]));
    g.Raw("bits", JsonList(bits, Quote)).Num("fps", g_fps, 1).Num("tick_ms", g_avg).Num("tick_max_ms", g_max).Num("frame_max_ms", g_long, 1).Bool("in", g_world.in).Int("serial", g_world.serial).Bool("in_session", transfer::InSession());
    static const char* const names[] = {"ok", "off", "waiting", "degraded", "failed"};
    std::string features;
    for (Feature* f : Features()) {
        std::string counters;
        for (auto& [k, v] : f->counters) counters += (counters.empty() ? "" : ",") + Quote(k) + ":" + std::to_string(v);
        if (!features.empty()) features += ',';
        features += Quote(f->name) + ":" + Json().Str("state", names[static_cast<int>(f->state.load())]).Str("note", f->note).Raw("counters", "{" + counters + "}").Object();
    }
    Json j;
    j.Int("v", 1).Int("pid", GetCurrentProcessId()).Str("build", ST2_VERSION).Str("game", session::GameVersion()).Int("t", static_cast<long long>(UnixMs())).Int("uptime", static_cast<long long>((NowMs() - g_start) / 1000));
    std::string s = "{" + j.Fields() + "," + session::StatusJson() + ",\"game_state\":" + g.Object() + ",\"transfer\":{" + transfer::Describe() + "},\"title\":{" + title::Describe() + "},\"features\":{" + features + "}";
    if (g_set.all.count("test.pipe")) s += ",\"invite\":" + Quote(session::Invite());
    return s + ",\"errors\":" + JsonList(RecentErrors(), [](const ErrorLine& e) { return Json().Int("t", static_cast<long long>(e.t)).Str("text", e.text).Object(); }) + "}";
}
void Frame(double ms) {
    const u64 now = NowMs();
    ++g_n;
    g_sum += ms;
    LARGE_INTEGER c, hz;
    static i64 last = 0;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&hz);
    if (last) g_longest = std::max(g_longest, static_cast<double>(c.QuadPart - last) * 1000 / static_cast<double>(hz.QuadPart));
    last = c.QuadPart;
    g_top = std::max(g_top, ms);
    if (now - g_from < 1000) return;
    g_fps = g_n * 1000.0 / static_cast<double>(std::max<u64>(now - g_from, 1));
    g_avg = g_sum / g_n;
    g_max = g_top;
    g_long = g_longest;
    g_sum = g_top = g_longest = 0;
    g_n = 0;
    g_from = now;
    const std::wstring path = Dir() + L"\\status.json", tmp = path + L".tmp";
    const std::string s = Make();
    if (FILE* f = _wfopen(tmp.c_str(), L"wb")) {
        fwrite(s.data(), 1, s.size(), f);
        fclose(f);
        MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
}
} // namespace st2::status
