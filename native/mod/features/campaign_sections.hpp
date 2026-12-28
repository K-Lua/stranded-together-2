// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The steps of a story order are its sections. Each has a fact of its own, and the game begins a step only when it turns that fact on itself: then the
// step's graph runs, which shows the goal and brings its scenes. A fact that is simply written from the table leaves this game without the step. So such
// a fact is not written: the section is switched, as the script of the other game did it. The game puts a switch off while a page or a scene is open and
// queues it, without asking later whether it still holds. The mod never lets that happen: it asks first, and waits by itself.
#include "campaign_missions.hpp"

namespace st2::campaign {

inline bind::Var<u8*> SectionManager{"campaign", "g_DSMissionSectionManager"};
inline bind::Var<u8*> FactDb{"campaign", "g_FactDatabase"};
inline bind::Var<Guid> GlobalContext{"campaign", "kGlobalFactContext"};
inline bind::Fn<bool(u8* db, const Guid* ctx, const u8* fact)> FactGetBool{"campaign", "FactGetBool"};
inline bind::Fn<void(u8* manager, u8* section, u8 on)> SectionSetActive{"campaign", "SectionSetActive"};
inline bind::Fn<u8()> SectionDelay{"campaign", "SectionDelayReason"};      // 0: a switch is carried out at once
inline bind::Fn<u8(u8* own, u8 on, u8* info, u8 done)> SectionRun{"campaign", "SectionRun"};      // every switch ends here, also a queued one. 0: it was so already

// ---- shared with the hook, which may run on any thread
namespace sh_step {
inline std::mutex mx;
inline std::unordered_map<const u8*, StepOnce> steps;      // by section
inline std::atomic<const u8*> ours{nullptr};               // the section the mod itself switches now
inline std::atomic<u32> late{0};
inline decltype(SectionRun)::Ptr o_run;

inline StepOnce Get(const u8* section) { std::lock_guard l(mx); const auto i = steps.find(section); return i == steps.end() ? StepOnce{} : i->second; }
template <class F> void With(const u8* section, F f) { std::lock_guard l(mx); f(steps[section]); }

inline u8 OnRun(u8* own, u8 on, u8* info, u8 done) {
    const u8* section = own ? At<u8*>(own, 0x10) : nullptr;
    if (on && section && mh::live && section != ours && Synced(At<u64>(section, 0x20))) {
        bool go = true;
        With(section, [&](StepOnce& s) { go = s.Script(NowMs()); });
        if (!go) { ++late; return 0; }
    }
    return o_run(own, on, info, done);
}
inline void OrderStarts(u64 mission) {
    std::lock_guard l(mx);
    for (auto& [section, s] : steps) if (At<u64>(section, 0x20) == mission) s.OrderStarts();
}
inline void Table(const u8* section, bool on, u32 begins, bool runs) {
    std::lock_guard l(mx);
    const u64 now = NowMs(), mission = At<u64>(section, 0x20);
    if (!steps[section].Table(now, on, begins, runs)) return;
    for (auto& [other, s] : steps) if (other != section && At<u64>(other, 0x20) == mission) s.Moved(now);
}
} // namespace sh_step

class Sections {
public:
    struct Step { u8* section; u64 mission; };
    // The step that a fact stands for. Nothing if it is any other fact.
    const Step* Find(const Guid& fact) {
        Index();
        const auto i = steps_.find(fact);
        return i == steps_.end() ? nullptr : &i->second;
    }
    static bool Runs(const Step& s) { const u8* i = Info(s.mission); return i && Active(At<u16>(i, 0x22)); }
    // What the game would do with a switch right now. runs_there is the caller's to say.
    static StepSight See(const Step& s, bool on) {
        StepSight v;
        v.runs_here = Runs(s);
        if (!v.runs_here) return v;
        v.delayed = SectionDelay() != 0 && !(on && At<u8>(s.section, 0xA9));      // some begin at any time; an end takes the steps within along
        const u8* around = on ? At<u8*>(s.section, 0x30) : nullptr;
        v.open = !around || FactGetBool(*FactDb, &*GlobalContext, At<u8*>(around, 0x88));
        return v;
    }
    static bool Follow(const Step& s, bool on) {      // as the table says. False: a fault in its graph
        sh_step::ours = s.section;
        // Its graph may count on something that this game's Sam does not have just now, and ends in a fault then.
        const bool ok = Guarded("a step of an order", [&] { SectionSetActive(*SectionManager, s.section, on); });
        sh_step::ours = nullptr;
        return ok;
    }
    // Before the game carries out its queue: which begins of scripts are in it.
    static void SeeQueue() {
        const u8* m = SectionManager ? *SectionManager : nullptr;
        const i32 n = m ? At<i32>(m, 0x38) : 0;
        const u8* e = n > 0 && n < 1000 ? At<u8*>(m, 0x40) : nullptr;
        for (i32 i = 0; e && i < n; ++i, e += 0x20)
            if (const u8* section = At<u8*>(e, 8); section && At<u8>(e, 0x18) && Synced(At<u64>(section, 0x20))) sh_step::With(section, [](StepOnce& s) { s.PutOff(NowMs()); });
    }
    // The begins that were refused and are still owed (StepOnce). True: one was made up for.
    static bool MakeUp() {
        std::vector<Step> owed;
        { std::lock_guard l(sh_step::mx); for (const auto& [section, s] : sh_step::steps) if (s.owed()) owed.push_back({const_cast<u8*>(section), At<u64>(section, 0x20)}); }
        for (const Step& step : owed) {
            const StepSight sight = See(step, true);      // takes the game's locks: not under ours
            bool waits = sight.delayed || !sight.open, due = false;
            {
                std::lock_guard l(sh_step::mx);
                StepOnce& s = sh_step::steps[step.section];
                for (const auto& [other, o] : sh_step::steps) waits |= other != step.section && At<u64>(other, 0x20) == step.mission && !Around(other, step.section) && o.OnSince(s);
                due = s.MakeUp(NowMs(), sight.runs_here, waits);
            }
            if (!due) continue;
            Log("campaign: a step of %s begins after all: its script asked once, and the order stands still", Hex(step.mission).c_str());
            Guarded("a step of an order", [&] { SectionSetActive(*SectionManager, step.section, 1); });
            return true;
        }
        return false;
    }
    // The steps of the orders that run here, or of one: its fact, and whether this game has it under way.
    std::string List(u64 mission) {
        Index();
        std::vector<std::pair<std::pair<u64, i32>, std::string>> v;
        for (const auto& [fact, s] : steps_) {
            if (mission ? s.mission != mission : !Runs(s)) continue;
            const u8* i = Info(s.mission);
            const u8* own = i ? At<u8*>(i, 0x18) : nullptr;
            bool under_way = false;
            for (i32 k = 0; own && k < At<i32>(own, 0x28) && k < 1000; ++k) under_way |= At<u8*>(At<u8**>(own, 0x30)[k], 0x10) == s.section;
            const u8* parent = At<u8*>(s.section, 0x30);
            v.push_back({{s.mission, At<i32>(s.section, 0x28)}, Json().Str("mission", Hex(s.mission)).Int("order", At<i32>(s.section, 0x28)).Str("section", Str(At<Guid>(s.section, 0x10))).Str("fact", Str(fact))
                .Str("within", parent ? Str(At<Guid>(parent, 0x10)) : "").Bool("first", At<u8>(s.section, 0xAA)).Bool("under_way", under_way).Object()});
        }
        std::sort(v.begin(), v.end());
        const u8* m = SectionManager ? *SectionManager : nullptr;
        return Json().Int("known", static_cast<i64>(steps_.size())).Int("delay", SectionDelay()).Int("put_off", m ? At<i32>(m, 0x38) : 0).Raw("sections", JsonList(v, [](const auto& x) { return x.second; })).Fields();
    }

    std::string Press(const std::string& section, bool on) {      // as a script of the order does it
        Index();
        for (const auto& [fact, s] : steps_) if (Str(At<Guid>(s.section, 0x10)) == section) { SectionSetActive(*SectionManager, s.section, on); return {}; }
        return "no such step";
    }

private:
    static bool Around(const u8* outer, const u8* section) {      // the one is within the other, at any depth
        for (int depth = 0; section && depth < 16; ++depth) if ((section = At<u8*>(section, 0x30)) == outer) return section != nullptr;
        return false;
    }
    static u8* Info(u64 id) { return MissionSystem && *MissionSystem ? MissionInfoById(*MissionSystem, id) : nullptr; }
    // The manager's map from a section's GUID to the section: entries of 0x20, the pointer at +0x10, hash at +0x18. It belongs to the game's data and stays.
    void Index() {
        const u8* m = SectionManager ? *SectionManager : nullptr;
        const u8* e = m ? At<u8*>(m, 8) : nullptr;
        const i32 n = m ? At<i32>(m, 0x10) : 0, cap = m ? At<i32>(m, 0x14) : 0;
        if (!e || cap <= 0 || cap > 1 << 20) { steps_.clear(); seen_ = 0; return; }
        if (n == seen_ && e == at_) return;
        steps_.clear();
        for (i32 i = 0; i < cap; ++i) {
            u8* s = At<u32>(e + i * 0x20ull, 0x18) ? At<u8*>(e + i * 0x20ull, 0x10) : nullptr;
            if (const u8* fact = s ? At<u8*>(s, 0x88) : nullptr; fact && Synced(At<u64>(s, 0x20))) steps_[At<Guid>(fact, 0x10)] = {s, At<u64>(s, 0x20)};
        }
        seen_ = n;
        at_ = e;
    }

    std::map<Guid, Step> steps_;      // by the step's fact
    i32 seen_ = 0;
    const u8* at_ = nullptr;
};

} // namespace st2::campaign
