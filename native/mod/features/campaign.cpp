// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The host's campaign is everybody's campaign: orders, story facts, the chiral network, facilities and story scenes.
// docs/re/missions.md says how the game does it, campaign_*.hpp hold one part each.
#include "../hook.hpp"
#include "campaign_corpus.hpp"
#include "campaign_facts.hpp"
#include "campaign_lost.hpp"
#include "campaign_missions.hpp"
#include "campaign_places.hpp"
#include "campaign_scenes.hpp"

namespace st2::campaign {
Frame g_f;
Feature* g_feature = nullptr;

namespace {
// The page with an order's results is closed. A scene that begins in the same moment can have taken the place of what was on it: the game then
// closes nothing, by a null pointer, and is gone.
bind::Fn<u64(u8* list)> CloseResults{"results", "MissionResult_Close"};
decltype(CloseResults)::Ptr o_close_results = nullptr;
u64 OnCloseResults(u8* list) {
    if (list) return o_close_results(list);
    Log("campaign: the results were gone before their page was closed");
    return 0;
}

class Campaign : public Feature {
public:
    Campaign() : Feature("campaign", 20) { g_feature = this; }

    void Types() override {
        TypeInfo t;
        t.interval_ms = 100;
        t.fields = 2;
        t.priority = 2;
        session::Define(kMission, "mission", t);
        t.priority = 1;
        session::Define(kFact, "fact", t);
        t.fields = 1;
        session::Define(kQpid, "network", t);
        session::Define(kHousehold, "facility", t);
        session::Define(kCorpus, "corpus", t);
        session::Define(kLost, "lost cargo order", t);
        t.priority = 4;
        t.interval_ms = 50;
        t.players_create = t.dies_with_owner = true;
        session::Define(kScene, "scene", t);
    }
    void Setup() override {
        g_untried = {g_set.on("campaign.lost_orders", false), g_set.on("campaign.offline_orders", false), g_set.on("campaign.fact_sweep", false)};
        session::OnEvent(kEvMission, false, [this](PlayerId from, Reader& r) { Heard(from, r); });
        const bool facts = facts_.Setup(), missions = missions_.Setup(), scenes = scenes_.Setup(), places = places_.Setup();      // each, whatever the others say
        if (bind::Missing("results").empty()) hook::Install(CloseResults, &OnCloseResults, &o_close_results);
        if (!facts || !missions || !scenes || !places) { state = FeatureState::degraded; Note("some hooks were refused"); }
    }
    void SessionStart() override {
        Look();
        missions_.SessionStart();
        lost_.SessionStart();
        facts_.SessionStart();
        places_.SessionStart();
        corpus_.SessionStart();
        scenes_.SessionStart();
    }
    void Stopped() override {
        Missions::Stopped();
        scenes_.Stopped();
    }
    void Before(float) override {
        // Going to another area or travelling fast is a new world for every pointer, but the campaign goes on; only a load replaces it.
        const Turn::Kind turn = turn_.Step(NowMs(), transfer::World(), g_world.serial, g_world.in && transfer::InSession(), session::HostRole());
        Look();
        if (turn != Turn::same) {
            const bool loaded = turn == Turn::world;
            missions_.NewWorld(loaded);
            lost_.NewWorld(loaded);
            facts_.NewWorld(loaded);
            places_.NewWorld(loaded);
            corpus_.NewWorld(loaded);
            scenes_.NewWorld(loaded);
        }
        missions_.Before();     // an order first: it sets most of its facts by itself
        lost_.Before();
        facts_.Before();
        places_.Before();
        scenes_.Before();
    }
    void After(float) override {
        missions_.After();
        facts_.MissionsMoved(missions_.action_at());
        facts_.After();
        places_.After();
        corpus_.Step();
        scenes_.After(died_at_ == g_f.now);
    }

    std::string Command(const std::vector<std::string>& a) override {
        const auto arg = [&](std::size_t i, const char* def = "") { return i < a.size() ? a[i] : std::string(def); };
        const auto done = [](const std::string& why) { return why.empty() ? Ok() : Fail(why); };
        const std::string c = arg(0, "state");
        const u64 id = std::strtoull(arg(1).c_str(), nullptr, 16);
        if (c == "state") {
            return Ok(Json().Str("role", g_f.host ? "host" : g_f.guest ? "guest" : "none").Bool("acting", g_f.acting).Bool("settled", g_f.settled).Bool("quiet", g_f.quiet).Bool("dying", g_f.dying)
                .Raw("missions", missions_.State()).Raw("facts", facts_.State()).Fields() + "," + places_.State() + ",\"corpus\":" + corpus_.State() + ",\"scene\":" + scenes_.State() + "," + Hashes());
        }
        if (c == "hash") return Ok(Hashes() + "," + Json().Str("saved_facts", Hex(facts_.HashAll())).Fields());
        if (c == "missions") return Ok(missions_.List(arg(1, "active")));
        if (c == "mission") { const std::string s = missions_.Show(id); return s.empty() ? Fail("no such mission") : Ok(s); }
        for (const u8 op : {kStart, kSuccess, kFail, kCancel}) if (c == OpName(op)) return done(missions_.Press(op, id, static_cast<u32>(std::strtoul(arg(2, "0").c_str(), nullptr, 0))));
        if (c == "lost") return Ok(lost_.List());
        if (c == "steps") return Ok(facts_.Steps(id));
        if (c == "step") return done(facts_.PressStep(arg(1), arg(2, "1") != "0"));
        if (c == "facts") return Ok(facts_.List(arg(1, "recent")));
        if (c == "fact" && a.size() == 5) return done(facts_.Press(a[1], a[2], a[3], a[4]));
        if (c == "filtered") return Ok(facts_.FilteredList());
        if (c == "network") return Ok(places_.ListQpids());
        if (c == "connect") return done(places_.PressQpid(static_cast<u32>(std::strtoul(arg(1).c_str(), nullptr, 0)), static_cast<u8>(std::atoi(arg(2, "2").c_str())), std::atoi(arg(3, "-1").c_str())));
        if (c == "facilities") return Ok(places_.ListHomes());
        if (c == "points") return done(places_.PressPoints(static_cast<u32>(std::strtoul(arg(1).c_str(), nullptr, 0)), std::atoi(arg(2).c_str())));
        if (c == "corpus") return arg(1) == "open" ? done(Corpus::Press()) : Ok(corpus_.List());
        if (c == "scenes") return Ok(scenes_.List());
        if (c == "scene") return done(scenes_.PressStart(arg(1), arg(2)));
        if (c == "bring") return done(scenes_.PressBring(arg(1), arg(2)));
        if (c == "skip") return done(scenes_.PressSkip());
        if (c == "busy") { hold_until_ = NowMs() + static_cast<u64>(std::clamp(std::atoi(arg(1).c_str()), 0, 3600)) * 1000; return Ok(); }
        return Fail("state | hash | missions [active|open|done|differ|all|<part of id>] | mission <id> | start|success|fail|cancel <id> [arg] | lost | steps [id] | step <section> [0|1] | facts [recent|shared|differ|<part>] | "
                    "fact <global|goals> <guid> <bool|int|enum|float> <value> | filtered | network | connect <id> [state] [bandwidth] | facilities | points <id> <add> | corpus [open] | scenes | scene <network> <node> | bring <group> [actor] | skip | "
                    "busy <seconds>: as if in a scene or a menu");
    }

private:
    void Look() {
        Frame& f = g_f;
        const u64 now = NowMs();
        if (g_world.serial != seen_serial_ || !f.world_since) { seen_serial_ = g_world.serial; f.world_since = now; }
        f.now = now;
        f.acting = Acting() && !turn_.loading;
        f.host = session::Host();
        f.guest = session::Guest();
        f.self = session::Self();
        if (now >= next_count_) { next_count_ = now + 500; f.others = session::Players().size() > 1; }
        const auto bit = [](unsigned n) { return g_world.bit(n); };
        if (bit(10) || bit(14) || bit(15) || bit(18) || bit(41) || bit(42)) died_at_ = now;      // KnotSpace (he stays in the Seam as long as he likes), GameOver, Faint, Annihilation, PlayerDied, PlayerFainted
        f.dying = died_at_ && now - died_at_ < 10000;
        // TerminalOperation (0, 1), Cutscene, Result, FastTravel, Movie, InGameCutscene, EventsRestricted
        if (g_world.phase != Phase::world || bit(0) || bit(1) || bit(6) || bit(12) || bit(13) || bit(19) || bit(20) || bit(37) || now < hold_until_) f.busy_until = now + 1000;
        f.quiet = f.acting && now >= f.busy_until;
        f.settled = f.acting && now - f.world_since > 3000;
        f.scene = scenes_.InScene();
    }
    void Heard(PlayerId from, Reader& r) {
        const u8 kind = r.U8();
        if (r.U64() != transfer::World()) { Count("asks_of_another_world")++; return; }
        const auto get = [&]<class T>(T, auto f) { const T v = r.Pod<T>(); if (r.done()) f(v); };
        if (kind == kAnswerMission || kind == kAnswerPlace) {
            if (from == kHost && session::Guest()) get(Answer{}, [&](const Answer& v) { if (kind == kAnswerMission) missions_.OnAnswer(v); else places_.OnAnswer(v); });
            return;
        }
        if (kind == kRefuseFact) { if (from == kHost && session::Guest()) get(FactName{}, [&](const FactName& v) { facts_.OnRefused(v); }); return; }
        if (!session::Host()) return;
        if (kind == kAskMission) get(MissionAsk{}, [&](const MissionAsk& v) { missions_.OnAsk(from, v); });
        else if (kind == kAskFact) get(FactAsk{}, [&](const FactAsk& v) { facts_.OnAsk(from, v); });
        else if (kind == kAskQpid) get(QpidAsk{}, [&](const QpidAsk& v) { places_.OnAsk(from, v); });
        else if (kind == kAskPoints) get(PointsAsk{}, [&](const PointsAsk& v) { places_.OnAsk(from, v); });
        else if (kind == kAskLost) get(LostWire{}, [&](const LostWire& v) { lost_.OnAsk(from, v); });
        else if (kind == kAskCorpus) get(CorpusBits{}, [&](const CorpusBits& v) { corpus_.OnAsk(v); });
        else if (kind == kAskScene) get(Spot{}, [&](const Spot& v) { scenes_.OnAsk(from, v); });
        else if (kind == kSceneEnded) get(EndWire{}, [&](const EndWire& v) { scenes_.OnEnded(v); });
    }
    // here: what this game has; table: what everybody should have. Equal in all games, and here equal to table, when all is well.
    std::string Hashes() const {
        const auto one = [&](bool t) {
            const u64 m = missions_.Hash(t), f = facts_.Hash(t), q = places_.HashQpids(t), h = places_.HashHomes(t);
            return Json().Str("all", Hex(Mix(Mix(Mix(m, f), q), h))).Str("missions", Hex(m)).Str("facts", Hex(f)).Str("network", Hex(q)).Str("facilities", Hex(h)).Object();
        };
        return Json().Raw("here", one(false)).Raw("table", one(true)).Fields();
    }

    Missions missions_;
    Lost lost_{missions_};
    Facts facts_;
    Places places_;
    Corpus corpus_;
    Scenes scenes_;
    Turn turn_;
    u32 seen_serial_ = 0;
    u64 next_count_ = 0, died_at_ = 0, hold_until_ = 0;
} g_campaign;
}  // namespace
} // namespace st2::campaign
