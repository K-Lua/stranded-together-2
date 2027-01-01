// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Sam's voice. Whoever plays somebody else who has none of it is silent in his own game and in everybody else's, and who has it is heard
// by all from where he stands. Research: docs/re/voice.md.
//
// All that comes out of Sam's mouth is a sentence, breath and groans too, and every sentence of anybody begins at one place. There the speaker
// and the voice are known: a line of the local Sam is told to the others as the sentence's id, and theirs is played here at their body, each in
// this game's own language. A line that must not be heard runs on without a sound, for scripts wait for its end, and the game counts a line's
// time only while it plays.
#include <array>
#include <deque>
#include <memory>
#include <set>

#include "../hook.hpp"
#include "../world.hpp"
#include "players.hpp"
#include "players_bodies.hpp"
#include "players_voice_rules.hpp"
#include "players_voice_tap.hpp"
#include "world_common.hpp"

namespace st2 {
namespace {
using namespace voice;
using shared_world::Dist;
using shared_world::Hex;

using WwiseCallback = void (*)(u32 type, u8* info);
bind::Fn<u8*(u8* talk, u8* out)> BeginLine{"voice", "Talk_BeginLine"};
bind::Fn<void(u8* talk)> EndLine{"voice", "Talk_EndLine"};
bind::Fn<u8*(u8* system, u64 zero, u8* resource, i32 how)> CreateSound{"voice", "SoundSystem_Create"};
bind::Fn<u32(u32 event, u64 object, u32 flags, WwiseCallback, void* cookie, u32 externals, void* external, u32 playing)> PostEvent{"voice", "WwisePostEvent"};
bind::Fn<i32(u64 object, u64 listener, float level)> SetBusVolume{"voice", "WwiseSetOutputBusVolume"};
bind::Fn<i32(u64 object, void* sends, u32 count)> SetAuxSends{"voice", "WwiseSetAuxSends"};
bind::Fn<void(void* object)> Release{"voice", "RefObject_Release"};
bind::Fn<void(u8* shown, u8* sound, u8 how, void* where, u8 more)> PlayMove{"voice", "SoundComponent_Play"};
bind::Fn<u8*(void* unused, const Guid* id)> FindObject{"voice", "FindObjectByUUID"};
bind::Var<u8> TSound{"voice", "RTTI_SoundResource"};
bind::Var<u8> TAnimation{"voice", "RTTI_MorphemeAnimationManager"};
bind::Var<u8> TEvents{"voice", "RTTI_MorphemeEventMappingsResource"};
bind::Fn<u8*(void* container, const void* type)> FindComponent{"voice", "EntityFindComponent"};
bind::Fn<u8*(void* sound, const double* at)> SoundAt{"voice", "Sound_At"};
bind::Fn<u64(u8* system, u8** sound)> SoundSubmit{"voice", "Sound_Submit"};
bind::Fn<void(u8* sound, const double* at)> SetPosition{"voice", "SoundInstance_SetPosition"};
bind::Var<u8*> SoundSystem{"voice", "SoundSystemPtr"};
bind::Var<u8*> Subspace{"voice", "SubspaceManagerPtr"};
bind::Var<u8> TTalk{"voice", "RTTI_DSTalkComponent"};
// Only for the command.
bind::Fn<void(const char** name, u32 hash, u8 now, u8 again, u8 kind)> PlayVoice{"voice_test", "PlayVoice"};

constexpr Guid kSamsVoice{0xe346704de77d4370, 0xe9c7516360d4a994};      // the game's VoiceResource of him
constexpr u32 kNoSubtitle = 1, kOurs = 1u << 31;                        // of a talk's flags; the second one is free and says that the first is ours

template <class R, class... A> R Call(u8* o, std::size_t slot, A... a) { return reinterpret_cast<R (*)(u8*, A...)>(At<u8**>(o, 0)[slot / 8])(o, a...); }
// What an object of the engine is: its type, and the first base type of each.
void* TypeOf(u8* object) { return Call<void*>(object, 0); }
bool IsA(u8* object, const void* base) {
    void* type = TypeOf(object);
    for (int i = 0; type && i < 32; ++i) {
        if (type == base) return true;
        if (At<u8>(type, 4) != 4 || !At<u8>(type, 6)) return false;
        type = *At<void**>(type, 0x58);
    }
    return false;
}
void Hold(u8* object) { InterlockedIncrement(&At<volatile LONG>(object, 8)); }
bool OnlyOurs(u8* object) { return (At<i32>(object, 8) & 0x3FFFFF) == 1; }

// ---- what the detours go by, written by the game's thread
struct Mouth { std::atomic<u64> a{0}, b{0}; void Set(const Guid& g) { a = g.a; b = g.b; } bool Is(const Guid& g) const { return g && a == g.a && b == g.b; } };
Mouth g_own, g_menu;
std::atomic<u32> g_moment{0};              // 1 the feature runs, 2 silent, 4 sams, 8 shared
struct Known { Guid id; u8* sentence; bool harmonica; };
using Lines = std::vector<Known>;                          // by id
std::atomic<const Lines*> g_lines{nullptr};
const Known* Find(const Lines* l, const Guid& id) {
    if (!l) return nullptr;
    const auto i = std::lower_bound(l->begin(), l->end(), id, [](const Known& x, const Guid& g) { return x.id < g; });
    return i != l->end() && i->id == id ? &*i : nullptr;
}

struct Said { Guid sentence; u64 t = 0; };
std::mutex g_mutex;
std::vector<Said> g_said;
struct Moved { Guid sound; u64 t = 0; Play how = Play::once; };
std::vector<Moved> g_moved;                // with g_mutex
std::atomic<u8*> g_player{nullptr};
std::atomic<u8*> g_telling{nullptr};       // the talk whose line the others were told of
std::atomic<i64> g_muted{0}, g_hidden{0}, g_unmuted{0}, g_story{0}, g_elsewhere{0}, g_played{0};

// Sounds that play unheard. A reference is kept, so that none of these addresses is another sound's meanwhile.
std::array<std::atomic<u64>, 64> g_silent;
std::atomic<int> g_silents{0};
bool Silent(u64 object) {
    if (!g_silents || !object) return false;
    for (const auto& s : g_silent) if (s == object) return true;
    return false;
}
bool Silence(u8* sound) {
    for (auto& s : g_silent) {
        u64 none = 0;
        if (!s.compare_exchange_strong(none, reinterpret_cast<u64>(sound))) continue;
        Hold(sound);
        ++g_silents;
        return true;
    }
    return false;
}

std::array<std::atomic<u64>, 16> g_friends;             // the sounds that are friends' voices
bool Friends(u64 object) {
    for (const auto& f : g_friends) if (f == object) return true;
    return false;
}

// ---- the trace: what Wwise was given for whom, and how loud it came out. For the command only
struct Tag { int who = -1; Guid sentence; std::string from; };        // -1 somebody else, -2 this player, -3 the Sam of the menus, else the friend's number.
                                           // The sentence, or what else it is the sound of; from: whose component played it
struct Post {
    u64 t = 0, object = 0;
    u32 event = 0, playing = 0;
    bool silent = false, speech = false;
    Tag tag;
    float level = 1;                       // what the mod makes of its loudness: 0 for a muted line
    float length = 0;                      // seconds the line should run
    double metres = -1;                    // from the listener's player
    WwiseCallback callback = nullptr;
    void* cookie = nullptr;
    std::atomic<u32> frames{0};
    std::atomic<float> loudest{0};         // as Wwise is told to mix it
    std::atomic<float> mixed{0};           // as it did, read in the frame after
    std::atomic<u64> ended{0};
};
std::atomic<bool> g_trace{false};
std::array<Post, 512> g_posts;
std::size_t g_next_post = 0;               // with g_mutex, as all that follows
std::map<u64, Tag> g_tags;
struct Near { int who; double pos[3]; i64 voices = 0, others = 0; };
std::vector<Near> g_near;                  // everybody's head, and what was posted within 3 m of it

struct Begun { u64 t; Guid sentence; int who; Kind kind; Verdict verdict; bool his, started; };
std::deque<Begun> g_begun;                 // the last lines anybody began

void OnWwise(u32 type, u8* info) {
    Post& p = *static_cast<Post*>(At<void*>(info, 0));
    if (type == 0x10) {
        // The levels of one way of the voice to the ear, the straight one or an echo, for every audio frame: a matrix, a row for each channel going
        // in, and two numbers it is multiplied with. They are the mixer's own, it reads them next. In front of each number stands that of the last frame.
        const u32 in = At<u32>(info, 0x20) & 0xFF, out = At<u32>(info, 0x24) & 0xFF, stride = (out + 7) & ~7u;
        const float *m = At<const float*>(info, 0x18), *distance = At<const float*>(info, 0x30);
        float* base = At<float*>(info, 0x28);
        if (++p.frames > 8) p.mixed = std::max(p.mixed.load(), base[-1] * distance[-1]);
        base[0] *= p.level;
        if (!p.level) base[-1] = 0;        // it does not fade from what was
        float top = m && in <= 16 && out <= 16 ? 0.f : 1.f;
        if (!top) for (u32 i = 0; i < in; ++i) for (u32 k = 0; k < out; ++k) top = std::max(top, m[i * stride + k]);
        p.loudest = std::max(p.loudest.load(), top * base[0] * distance[0]);
        return;
    }
    if (type == 1) p.ended = NowMs();
    if (!p.callback) return;
    At<void*>(info, 0) = p.cookie;
    p.callback(type, info);
}
// Notes a sound that starts, if it is of interest: whose level is changed, a voice, or for the trace what plays near a player.
Post* Follow(u32 event, u64 object, u32 externals, bool silent, float level) {
    std::lock_guard l(g_mutex);
    const double* at = object > 0x10000 ? &At<double>(reinterpret_cast<u8*>(object), 0x20) : nullptr;
    bool close = false;
    for (Near& n : g_near) if (at && Dist(at, n.pos) < 3) { ++(externals ? n.voices : n.others); close = true; }
    if (level == 1 && !(g_trace && (externals || close))) return nullptr;
    const auto busy = [](const Post& p) { return p.t && !p.ended && NowMs() - p.t < 600000; };              // Wwise still knows its address
    for (std::size_t i = 0; i < g_posts.size() && busy(g_posts[g_next_post % g_posts.size()]); ++i) ++g_next_post;
    Post& p = g_posts[g_next_post++ % g_posts.size()];
    if (busy(p)) return nullptr;
    p.level = level;
    p.t = NowMs(); p.object = object; p.event = event; p.playing = 0; p.length = 0; p.silent = silent; p.speech = externals != 0;
    p.frames = 0; p.loudest = 0; p.mixed = 0; p.ended = 0;
    const auto tag = g_tags.find(object);
    p.tag = tag == g_tags.end() ? Tag{} : tag->second;
    p.metres = at && !g_near.empty() ? Dist(at, g_near[0].pos) : -1;
    return &p;
}

// ---- the detours, on any thread
decltype(BeginLine)::Ptr o_begin = nullptr;
decltype(EndLine)::Ptr o_end = nullptr;
decltype(CreateSound)::Ptr o_create = nullptr;
decltype(PostEvent)::Ptr o_post = nullptr;
decltype(SetBusVolume)::Ptr o_volume = nullptr;
decltype(SetAuxSends)::Ptr o_sends = nullptr;
struct Making { bool mute; Tag tag; bool failed = false; };
thread_local Making* t_making = nullptr;   // a line's sound is being made on this thread
thread_local u8* t_mover = nullptr;        // the entity whose component plays one

u8* OnBegin(u8* talk, u8* out) {
    u8** line = At<u8**>(talk, 0xC8);
    u8* s = line ? line[0] : nullptr;
    const u32 now = g_moment;
    if (!s || !(now & 1)) return o_begin(talk, out);
    const Guid speaker = At<Guid>(talk, 0x48), id = At<Guid>(s, 0x10);
    const Who who = g_own.Is(speaker) ? Who::own : g_menu.Is(speaker) ? Who::menu : Who::other;
    const u8* spoken = At<u8*>(s, 0x50);
    const bool his = spoken && At<Guid>(spoken, 0x10) == kSamsVoice;
    const Known* known = Find(g_lines, id);
    const Kind kind = !known ? Kind::story : known->harmonica ? Kind::harmonica : Kind::comment;
    const Verdict v = Judge({(now & 2) != 0, (now & 4) != 0, (now & 8) != 0}, who, his, kind);
    u32& flags = At<u32>(talk, 0x68);
    if (flags & kOurs) flags &= ~(kOurs | kNoSubtitle);                 // one talk may have several lines
    if (v.hide && !(flags & kNoSubtitle)) flags |= kOurs | kNoSubtitle;
    Making m{v.mute, {who == Who::own ? -2 : who == Who::menu ? -3 : -1, id}};
    t_making = &m;
    u8* r = o_begin(talk, out);
    t_making = nullptr;
    if (g_trace) {
        std::lock_guard l(g_mutex);
        g_begun.push_back({NowMs(), id, m.tag.who, kind, v, his, out[0] != 0});
        if (g_begun.size() > 100) g_begun.pop_front();
    }
    if (!out[0]) return r;                                              // the game lets it go: neither heard nor seen
    voice_tap::Tell(speaker, id);
    if (v.mute) ++(m.failed ? g_unmuted : g_muted);
    g_hidden += v.hide;
    if (his) { g_elsewhere += who == Who::other; g_story += who == Who::own && !known; }
    if (v.tell) {
        g_telling = talk;
        std::lock_guard l(g_mutex);
        if (g_said.size() < 32) g_said.push_back({id, NowMs()});
    }
    return r;
}
void OnEnd(u8* talk) {
    if (talk && g_telling == talk) {
        g_telling = nullptr;
        u8 is[2]{};                        // it was started; it has not come to its end
        if (u8* sound = At<u8*>(talk, 0xD8)) Call<void*>(sound, 0x58, static_cast<u8*>(is), 0.f);
        if (is[0] && is[1]) { std::lock_guard l(g_mutex); if (g_said.size() < 32) g_said.push_back({{}, NowMs()}); }
    }
    o_end(talk);
}
u8* OnCreate(u8* system, u64 zero, u8* resource, i32 how) {
    u8* sound = o_create(system, zero, resource, how);
    Making* m = sound ? t_making : nullptr;
    if (m && m->mute && !Silence(sound)) m->failed = true;
    if (!sound || !g_trace) return sound;
    Tag tag = m ? m->tag : Tag{t_mover && t_mover == g_player ? -2 : -1, resource ? At<Guid>(resource, 0x10) : Guid{}, t_mover ? At<const char*>(TypeOf(t_mover), 0x40) : ""};
    std::lock_guard l(g_mutex);
    if (g_tags.size() > 4096) g_tags.clear();
    g_tags[reinterpret_cast<u64>(sound)] = std::move(tag);
    return sound;
}
u32 OnPost(u32 event, u64 object, u32 flags, WwiseCallback callback, void* cookie, u32 externals, void* external, u32 playing) {
    const bool silent = Silent(object);
    float level = silent ? 0.f : 1.f;
    if (silent) { o_volume(object, 0, 0); o_sends(object, nullptr, 0); }        // before its first moment
    // The name of the source is the caller's: it gets it back.
    struct Lent { u32* name = nullptr; u32 was = 0; ~Lent() { if (name) *name = was; } } lent;
    if (externals == 1 && external && Friends(object) && At<u32>(external, 0) == event) {
        lent.name = &At<u32>(external, 0);
        lent.was = event;
        level = LevelOf(event);
        event = *lent.name = kFriendsEvent;
    }
    Post* p = Follow(event, object, externals, silent, level);
    if (!p) return o_post(event, object, flags, callback, cookie, externals, external, playing);
    if (externals) p->length = Call<float>(reinterpret_cast<u8*>(object), 0x98);
    p->callback = callback;
    p->cookie = cookie;
    const u32 id = o_post(event, object, flags | 0x11, &OnWwise, p, externals, external, playing);
    p->playing = id;
    if (!id) p->ended = NowMs();
    return id;
}
// The game sets both anew with every change of the instance.
i32 OnVolume(u64 object, u64 listener, float level) { return o_volume(object, listener, Silent(object) ? 0 : level); }
i32 OnSends(u64 object, void* sends, u32 count) { return Silent(object) ? o_sends(object, nullptr, 0) : o_sends(object, sends, count); }

// Every component that plays sounds does it here: what the player himself plays, the others hear from his body.
decltype(PlayMove)::Ptr o_play = nullptr;
void OnPlay(u8* shown, u8* sound, u8 how, void* where, u8 more) {
    u8* component = shown ? At<u8*>(shown, 0x20) : nullptr;
    u8* owner = component ? At<u8*>(component, 0x48) : nullptr;
    if (sound && how <= 2 && owner && owner == g_player && g_moment & 8) {
        std::lock_guard l(g_mutex);
        if (g_moved.size() < 32) g_moved.push_back({At<Guid>(sound, 0x10), NowMs(), static_cast<Play>(how)});
    }
    t_mover = owner;
    o_play(shown, sound, how, where, more);
    t_mover = nullptr;
}

class Voice : public Feature {
public:
    Voice() : Feature("voice", 13) {}
    void Types() override {
        session::OnEvent(kEvVoice, false, [this](PlayerId from, Reader& r) {
            const Wire w = r.Pod<Wire>();
            if (!r.done() || !std::isfinite(w.ms) || heard_.size() >= 128) { ++counters["refused"]; return; }
            ++counters["heard"];
            heard_.push_back({from, w});
        });
        session::OnEvent(kEvMoves, false, [this](PlayerId from, Reader& r) {
            const Move m = r.Pod<Move>();
            if (!r.done() || !std::isfinite(m.ms) || !m.sound || m.how > Play::end || moves_.size() >= 256) { ++counters["refused"]; return; }
            ++counters["moves_heard"];
            moves_.push_back({from, m});
        });
    }
    void Setup() override {
        on_ = g_set.on("voice.on", true);
        // Off until it was seen to work in the game: docs/live-voice.md.
        friends_ = g_set.on("voice.friends", false);
        if (!on_) { state = FeatureState::off; return; }
        // The three of the sound first: a line may only be made silent when it stays so.
        if (hook::Install(SetBusVolume, &OnVolume, &o_volume) && hook::Install(SetAuxSends, &OnSends, &o_sends) && hook::Install(PostEvent, &OnPost, &o_post) &&
            hook::Install(CreateSound, &OnCreate, &o_create) && hook::Install(EndLine, &OnEnd, &o_end) && hook::Install(BeginLine, &OnBegin, &o_begin)) {
            if (friends_ && !hook::Install(PlayMove, &OnPlay, &o_play)) Note("nobody hears how the others move");
            return;
        }
        on_ = false;
        state = FeatureState::failed;
        Note("a hook is missing: everybody has Sam's voice, and nobody hears the others'");
    }
    void SessionStart() override { heard_.clear(); moves_.clear(); }
    void Stopped() override { g_moment = 0; g_player = nullptr; }

    void Before(float) override {
        if (!on_) return;
        Sweep();
        Look();
        const bool acting = friends_ && Acting() && !off_;
        if (!g_world.in || !acting) { heard_.clear(); moves_.clear(); Hush(); return; }
        const double now = session::Ms();
        for (auto i = heard_.begin(); i != heard_.end();) {
            const auto [from, w] = *i;
            const players::Drawn* body = BodyOf(from);
            const Due due = When(w.ms, now, body ? body->late : 100);
            if (due == Due::wait) { ++i; continue; }
            i = heard_.erase(i);
            if (due == Due::never) { ++counters["too_late"]; continue; }
            Stop(from);                                     // he has one mouth
            if (w.sentence) Speak(from, body, w.sentence);
        }
        for (auto i = mouths_.begin(); i != mouths_.end();) {
            const players::Drawn* body = BodyOf(i->first);
            u8* s = i->second.sound;
            const bool over = NowMs() - i->second.t > 500 && !Call<bool>(s, 0x38) && !Call<bool>(s, 0x48);
            if (body && !over) { SetPosition(s, body->head); ++i; continue; }
            if (!over) Call<void>(s, 0x138, 50);
            Forget(s);
            i = mouths_.erase(i);
        }
        Moves(now);
        state = FeatureState::ok;
    }
    void After(float) override {
        std::vector<Said> said;
        std::vector<Moved> moved;
        { std::lock_guard l(g_mutex); said.swap(g_said); moved.swap(g_moved); }
        bool company = false;
        for (const players::Drawn& d : players::Bodies()) company |= Dist(d.head, g_world.pos) < kHeard;
        for (const Moved& s : moved) {
            // The end of a sound is told in any case: he may have gone away since it began.
            if (!Acting() || off_ || !g_world.in || (g_moment & 4) || (!company && s.how != Play::end)) continue;
            const Move m{s.sound, session::Ms() - static_cast<double>(NowMs() - s.t), s.how};
            Bytes b(sizeof m);
            std::memcpy(b.data(), &m, sizeof m);
            session::Send(kEverybody, kEvMoves, b);
            ++counters["moves_told"];
        }
        for (const Said& s : said) {
            if (!Acting() || off_) continue;
            Wire w{s.sentence, session::Ms() - static_cast<double>(NowMs() - s.t)};
            Bytes b(sizeof w);
            std::memcpy(b.data(), &w, sizeof w);
            session::Send(kEverybody, kEvVoice, b);
            ++counters[s.sentence ? "told" : "told_end"];
        }
        counters["muted"] = g_muted; counters["subtitles_hidden"] = g_hidden; counters["not_muted"] = g_unmuted;
        counters["story_lines"] = g_story; counters["sam_elsewhere"] = g_elsewhere; counters["silent_now"] = g_silents;
    }

    // voice state | off|on | trace on|off | posts [n] | lines | ids breath|spoken|harmonica [n] | say <hash> | say breath|spoken|whistle|harmonica <n>
    std::string Command(const std::vector<std::string>& a) override {
        const std::string what = a.empty() ? "" : a[0];
        if (what == "state") return State();
        if (what == "on" || what == "off") { off_ = what == "off"; return Ok(); }
        if (what == "trace" && a.size() == 2) {
            std::lock_guard l(g_mutex);
            for (Near& n : g_near) n.voices = n.others = 0;
            if (a[1] == "on") from_post_ = NowMs();
            g_trace = a[1] == "on";
            return Ok();
        }
        if (what == "posts") return Posts(a.size() > 1 ? static_cast<std::size_t>(std::atoi(a[1].c_str())) : 40);
        if (what == "lines") {
            std::lock_guard l(g_mutex);
            std::string v;
            for (const Begun& b : g_begun)
                v += Fmt("%s{\"t\":%llu,\"sentence\":\"%s\",\"who\":%d,\"kind\":%d,\"sams\":%d,\"mute\":%d,\"hide\":%d,\"tell\":%d,\"started\":%d}", v.empty() ? "" : ",", static_cast<unsigned long long>(b.t),
                         Str(b.sentence).c_str(), b.who, static_cast<int>(b.kind), b.his, b.verdict.mute, b.verdict.hide, b.verdict.tell, b.started);
            return Ok(Json().Raw("lines", '[' + v + ']').Int("now", static_cast<i64>(NowMs())).Fields());
        }
        if (what == "ids" && a.size() >= 2) return Ids(a[1], a.size() > 2 ? static_cast<std::size_t>(std::atoi(a[2].c_str())) : 20);
        if (what == "say" && a.size() >= 2) return Say(a[1], a.size() > 2 ? std::atoi(a[2].c_str()) : -1);
        return Fail("state, on|off, trace on|off, posts [n], lines, ids breath|spoken|harmonica [n], say <hash>, say breath|spoken|whistle|harmonica <n>");
    }

private:
    struct Asked { u32 hash; int breaths = 0, words = 0; u8 tune = 0; };
    struct Speaking { u8* sound; u64 t; Guid sentence; };
    struct Moving { PlayerId who; u8* sound; u64 t; Guid id; Play how; };

    // From the middle of the body: what he wears and carries.
    static void Middle(const players::Drawn* body, double* at) { at[0] = body->head[0]; at[1] = body->head[1]; at[2] = body->head[2] - 0.6; }
    void Moves(double now) {
        for (auto i = moves_.begin(); i != moves_.end();) {
            const auto [from, m] = *i;
            const players::Drawn* body = BodyOf(from);
            const Due due = When(m.ms, now, body ? body->late : 100);
            if (due == Due::wait) { ++i; continue; }
            i = moves_.erase(i);
            if (m.how == Play::end) {
                for (Moving& x : moving_) if (x.who == from && x.id == m.sound && x.how == Play::begin) { Call<void>(x.sound, 0x138, 50); x.how = Play::end; break; }
                continue;
            }
            if (due == Due::never) { ++counters["moves_too_late"]; continue; }
            if (!body || Dist(body->head, g_world.pos) > kHeard) { ++counters["moves_far"]; continue; }
            const auto known = sounds_.find(m.sound);
            u8* resource = moving_.size() >= 128 ? nullptr : known != sounds_.end() ? known->second : FindObject(nullptr, &m.sound);
            if (!resource || !IsA(resource, TSound.at)) { ++counters["moves_unknown"]; continue; }
            double at[3];
            Middle(body, at);
            Making tag{false, {from, m.sound, "move"}};
            t_making = &tag;
            u8* sound = SoundAt(resource, at);
            t_making = nullptr;
            if (!sound) continue;
            Hold(sound);
            Call<void>(sound, 0x90);
            u8* given = sound;
            SoundSubmit(*SoundSystem, &given);
            moving_.push_back({from, sound, NowMs(), m.sound, m.how});
            ++counters["moves_played"];
        }
        std::erase_if(moving_, [&](Moving& x) {
            const players::Drawn* body = BodyOf(x.who);
            const bool over = NowMs() - x.t > 500 && !Call<bool>(x.sound, 0x38) && !Call<bool>(x.sound, 0x48);
            if (body && !over) { double at[3]; Middle(body, at); SetPosition(x.sound, at); return false; }
            if (!over) Call<void>(x.sound, 0x138, 50);
            Release(x.sound);
            return true;
        });
    }

    static const players::Drawn* BodyOf(PlayerId id) {
        for (const players::Drawn& d : players::Bodies()) if (d.id == id) return &d;
        return nullptr;
    }
    static u8* TalkOf(u8* entity) { return bodies::Usable(entity) ? FindComponent(entity + 0xA0, TTalk.at) : nullptr; }
    static Guid SpeakerId(u8* entity) {
        u8* talk = TalkOf(entity);
        u8* shown = talk && At<u8*>(talk, 0x48) == entity ? At<u8*>(talk, 0x40) : nullptr;
        return shown ? At<Guid>(shown, 0x48) : Guid{};
    }
    // Who speaks for this player, and what is to be done about it.
    void Look() {
        const u8* place = g_world.in ? *Subspace : nullptr;
        u8* weak = place ? At<u8*>(place, 0x38) : nullptr;
        g_player = g_world.in ? g_world.entity : nullptr;
        g_own.Set(g_world.entity ? SpeakerId(g_world.entity) : Guid{});
        g_menu.Set(weak ? SpeakerId(weak - 0x20) : Guid{});
        if (g_world.in && serial_ != g_world.serial) Learn();
        const bool sams = g_world.bit(6) || g_world.bit(19) || g_world.bit(20) || (g_world.in && g_world.phase != Phase::world && g_world.phase != Phase::dead);
        g_moment = (off_ ? 0u : 1u) | (WithoutSam(players::OwnCharacter()) ? 2u : 0u) | (sams ? 4u : 0u) | (friends_ && Acting() ? 8u : 0u);
        if (!g_trace) return;
        std::lock_guard l(g_mutex);
        const auto old = std::move(g_near);
        g_near.clear();
        const auto add = [&](int who, const double* pos, double up) {
            Near n{who, {pos[0], pos[1], pos[2] + up}};
            for (const Near& o : old) if (o.who == who) { n.voices = o.voices; n.others = o.others; }
            g_near.push_back(n);
        };
        add(-2, g_world.pos, 1.5);
        for (const players::Drawn& d : players::Bodies()) add(d.id, d.head, 0);
    }
    // Sam's own lines, breaths and groans, which every game has loaded as long as there is a Sam: situations, and what fits each.
    void Learn() {
        sounds_.clear();                                    // of the world before
        u8* manager = At<u8*>(g_world.entity, 0x5730);
        u8* group = manager ? At<u8*>(manager, 0x30) : nullptr;
        if (!group) return;                                 // not yet: again in the next frame
        serial_ = g_world.serial;
        if (friends_) LearnMoves();
        std::map<u32, u8> tunes;                            // situations with a tune: 1 he whistles, 2 the harmonica
        if (u8* table = At<u8*>(manager, 0x38)) for (i32 i = 0; i < At<i32>(table, 0x30); ++i)
            if (const u8* x = At<u8**>(table, 0x38)[i]; x && At<u8>(x, 0x31)) tunes[At<u32>(x, 0x20)] = At<u8>(x, 0x31);
        counters["tunes"] = static_cast<i64>(tunes.size());
        situations_.clear();
        auto l = std::make_unique<Lines>();
        for (i32 i = 0; i < At<i32>(group, 0x20); ++i) {
            u8* situation = At<u8**>(group, 0x28)[i];
            if (!situation) continue;
            Asked asked{At<u32>(situation, 0x30)};
            if (const auto t = tunes.find(asked.hash); t != tunes.end()) asked.tune = t->second;
            for (i32 k = 0; k < At<i32>(situation, 0x20); ++k) {
                u8* choice = At<u8**>(situation, 0x28)[k];
                u8* s = choice ? At<u8*>(choice, 0x20) : nullptr;
                const u8* spoken = s ? At<u8*>(s, 0x50) : nullptr;
                if (!spoken || At<Guid>(spoken, 0x10) != kSamsVoice) continue;
                l->push_back({At<Guid>(s, 0x10), s, asked.tune == 2});
                (At<u8>(s, 0x35) ? asked.breaths : asked.words) += At<u8>(s, 0x35) || (At<u8>(s, 0x30) && At<u8*>(s, 0x48));
            }
            situations_.push_back(asked);
        }
        std::sort(l->begin(), l->end(), [](const Known& x, const Known& y) { return x.id < y.id || (x.id == y.id && x.harmonica > y.harmonica); });
        l->erase(std::unique(l->begin(), l->end(), [](const Known& x, const Known& y) { return x.id == y.id; }), l->end());
        if (l->empty()) Note("none of Sam's lines found");
        counters["lines"] = static_cast<i64>(l->size());
        g_lines = l.get();
        lists_.push_back(std::move(l));
        if (lists_.size() > 4) lists_.pop_front();          // a detour may still be reading the last one
    }
    // What the player's animations sound like. A number of an event stands for one sound in every game, and all of them are there with Sam.
    void LearnMoves() {
        u8* animation = FindComponent(g_world.entity + 0xA0, TAnimation.at);
        u8* listener = animation ? At<u8*>(animation, 0xB8) : nullptr;
        u8* resource = Readable(listener, 0x40) ? At<u8*>(listener, 0x38) : nullptr;
        u8* events = Readable(resource, 0x88) ? At<u8*>(resource, 0x80) : nullptr;
        if (!Readable(events, 0x80) || !IsA(events, TEvents.at)) {
            Note(Fmt("the sounds of the animations are not where they should be (%d)", !!animation + !!listener + !!resource + !!events));
            return;
        }
        u8* entries = At<u8*>(events, 0x40);
        for (i32 i = 0; entries && i < At<i32>(events, 0x4C); ++i) {
            u8* e = entries + i * std::ptrdiff_t{0x90};
            if (u8* sound = At<u32>(e, 0x80) ? At<u8*>(e, 8) : nullptr) sounds_.emplace(At<Guid>(sound, 0x10), sound);
        }
        counters["sounds"] = static_cast<i64>(sounds_.size());
    }
    void Sweep() {
        for (auto& s : g_silent) {
            u8* sound = reinterpret_cast<u8*>(s.load());
            if (!sound || !OnlyOurs(sound)) continue;
            s = 0;
            --g_silents;
            Release(sound);
        }
    }
    static void Forget(u8* voice) {
        for (auto& f : g_friends) if (f == reinterpret_cast<u64>(voice)) f = 0;
        Release(voice);
    }
    void Stop(PlayerId who) {
        const auto i = mouths_.find(who);
        if (i == mouths_.end()) return;
        Call<void>(i->second.sound, 0x138, 50);
        Forget(i->second.sound);
        mouths_.erase(i);
    }
    void Hush() {
        while (!mouths_.empty()) Stop(mouths_.begin()->first);
        for (const Moving& x : moving_) { Call<void>(x.sound, 0x138, 50); Release(x.sound); }
        moving_.clear();
    }
    void Speak(PlayerId who, const players::Drawn* body, const Guid& id) {
        const Known* known = Find(g_lines, id);
        u8* s = known ? known->sentence : nullptr;
        if (!body || !s || !At<void*>(s, 0x38)) { ++counters[body ? "unknown_line" : "nobody_there"]; return; }
        if (!known->harmonica && WithoutSam(body->model)) { ++counters["has_no_voice"]; return; }        // he became another one a moment ago
        Making m{false, {who, id}};
        t_making = &m;
        u8* sound = SoundAt(At<void*>(s, 0x38), body->head);
        t_making = nullptr;
        if (!sound) { ++counters["no_sound"]; return; }
        Hold(sound);
        for (auto& f : g_friends) if (u64 free = 0; f.compare_exchange_strong(free, reinterpret_cast<u64>(sound))) break;
        Call<void>(sound, 0x90);
        u8* given = sound;
        SoundSubmit(*SoundSystem, &given);
        mouths_[who] = {sound, NowMs(), id};
        ++counters["played"];
    }

    std::string State() const {
        std::string s;
        for (const auto& [who, m] : mouths_) s += Fmt("%s{\"who\":%d,\"sentence\":\"%s\"}", s.empty() ? "" : ",", who, Str(m.sentence).c_str());
        const u32 now = g_moment;
        return Ok(Json().Str("as", players::OwnCharacter()).Bool("silent", now & 2).Bool("sams", now & 4).Bool("shared", now & 8).Bool("on", now & 1).Bool("friends", friends_)
                      .Bool("own", g_own.a != 0).Bool("menu", g_menu.a != 0).Int("lines", g_lines ? static_cast<i64>(g_lines.load()->size()) : 0)
                      .Int("silent_now", g_silents).Raw("speaking", '[' + s + ']').Fields());
    }
    std::string Posts(std::size_t most) const {
        std::lock_guard l(g_mutex);
        std::string v, n;
        std::vector<const Post*> after;
        for (const Post& p : g_posts) if (p.t && p.t >= from_post_) after.push_back(&p);
        std::sort(after.begin(), after.end(), [](const Post* x, const Post* y) { return x->t < y->t; });
        const std::size_t all = after.size();
        for (std::size_t i = all - std::min(all, most); i < all; ++i) {
            const Post& p = *after[i];
            v += Fmt("%s{\"t\":%llu,\"who\":%d,\"event\":\"%08x\",\"playing\":%u,\"silent\":%s,\"metres\":%.1f,\"frames\":%u,\"loudest\":%.5f,\"mixed\":%.5f,\"ms\":%lld,\"length\":%.0f,\"speech\":%s,\"from\":\"%s\",\"sentence\":\"%s\"}", v.empty() ? "" : ",",
                     static_cast<unsigned long long>(p.t), p.tag.who, p.event, p.playing, p.silent ? "true" : "false", p.metres, p.frames.load(), p.loudest.load(), p.mixed.load(),
                     p.ended ? static_cast<long long>(p.ended - p.t) : -1, p.length * 1000.0, p.speech ? "true" : "false", p.tag.from.c_str(), Str(p.tag.sentence).c_str());
        }
        for (const Near& x : g_near) n += Fmt("%s{\"who\":%d,\"voices\":%lld,\"others\":%lld}", n.empty() ? "" : ",", x.who, static_cast<long long>(x.voices), static_cast<long long>(x.others));
        return Ok(Json().Int("all", static_cast<i64>(all)).Raw("posts", '[' + v + ']').Raw("near", '[' + n + ']').Int("now", static_cast<i64>(NowMs())).Fields());
    }
    // Lines a player without a game can be made to say: some of a kind, from all over the list.
    std::string Ids(const std::string& kind, std::size_t most) const {
        std::vector<Guid> fit;
        if (const Lines* l = g_lines; l && g_world.in) for (const Known& x : *l) {
            const bool breath = At<u8>(x.sentence, 0x35), words = At<u8>(x.sentence, 0x30) && At<u8*>(x.sentence, 0x48);
            if (At<u8*>(x.sentence, 0x38) && (kind == "harmonica" ? x.harmonica : !x.harmonica && (kind == "breath" ? breath : kind == "spoken" && !breath && words))) fit.push_back(x.id);
        }
        std::string v;
        for (std::size_t i = 0, n = std::min(most, fit.size()); i < n; ++i) v += Fmt("%s\"%s\"", v.empty() ? "" : ",", Str(fit[i * fit.size() / n]).c_str());
        return Ok(Json().Int("all", static_cast<i64>(fit.size())).Raw("ids", '[' + v + ']').Fields());
    }
    // As the game asks for a line: by the situation. What fits it, or whether he says anything now, is the game's own choice.
    std::string Say(const std::string& kind, int n) const {
        if (!PlayVoice || !g_world.in) return Fail("not now");
        u32 hash = 0;
        if (n < 0) hash = static_cast<u32>(std::strtoul(kind.c_str(), nullptr, 16));
        else {
            std::vector<u32> fit;
            for (const Asked& x : situations_) if (kind == "breath" ? x.breaths : kind == "spoken" ? x.words : kind == "whistle" ? x.tune == 1 : kind == "harmonica" && x.tune == 2) fit.push_back(x.hash);
            if (fit.empty()) return Fail("none");
            hash = fit[static_cast<std::size_t>(n) % fit.size()];
        }
        static struct { i32 refs = 1 << 30; u32 hash = 0; i32 length = 0, room = 0; char text[8]{}; } none;
        const char* text = none.text;
        PlayVoice(&text, hash, 1, 0, 0);
        return Ok(Json().Str("situation", Fmt("%08x", hash)).Fields());
    }

    bool on_ = false, off_ = false, friends_ = false;
    u32 serial_ = 0;
    std::deque<std::unique_ptr<Lines>> lists_;
    std::deque<std::pair<PlayerId, Wire>> heard_;
    std::map<PlayerId, Speaking> mouths_;
    std::deque<std::pair<PlayerId, Move>> moves_;
    std::vector<Moving> moving_;
    std::map<Guid, u8*> sounds_;
    std::vector<Asked> situations_;
    u64 from_post_ = 0;
} g_voice;
}  // namespace
} // namespace st2
