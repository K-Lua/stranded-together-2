// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// What a guest earned stays his: the numbers of his play record with his grade, likes, skills, training results, music and vehicle presets.
// The host's world brings the host's with every load, so the guest's are kept in files of the mod's, for each account and campaign, and are put
// back once the world stands. And how hard the host's game is, for everybody, at once. docs/re/progress.md
#include <bit>
#include <fstream>
#include <thread>

#include "../feature.hpp"
#include "../hook.hpp"
#include "../json.hpp"
#include "../session_file.hpp"
#include "../transfer.hpp"
#include "players_bodies.hpp"
#include "players_progress_rules.hpp"

namespace st2 {
namespace {
using namespace progress;

bind::Var<u8*> PlayRecord{"progress", "DSPlayRecordManagerPtr"};
bind::Fn<u32(u8* mgr, u16 i)> CountOf{"progress", "PlayRecord_GetU32"};
bind::Fn<u64(u8* mgr, u16 i)> PointsOf{"progress", "PlayRecord_GetU64"};
bind::Fn<double(u8* mgr, u16 i)> SumAt{"progress", "PlayRecord_GetDouble"};
bind::Fn<void(void* unused, u8* reader)> LoadRecord{"progress", "PlayRecord_Load"};
bind::Var<u8*> LikesMgr{"progress", "LikesManagerPtr"};
bind::Var<u8*> Apas{"progress", "ApasManagerPtr"};
bind::Fn<u8(u8* mgr, u8 id)> UnlockSkill{"progress", "Apas_Unlock"};
bind::Fn<u8(u8* mgr, u8 id, u8 on)> SwitchSkill{"progress", "Apas_SetActive"};
bind::Var<u8*> Music{"progress", "MusicPlayerPtr"};
bind::Fn<void(void* unused, u8* reader)> LoadMusic{"progress", "MusicPlayer_Load"};
bind::Var<u8*> Training{"progress", "TrainingManagerPtr"};
bind::Fn<void(void* unused, u8* writer)> SaveTraining{"progress", "Training_Save"};
bind::Fn<void(void* unused, u8* reader)> LoadTraining{"progress", "Training_Load"};
bind::Var<u8*> Garage{"progress", "GarageManagerPtr"};
bind::Fn<void(void* unused, i32 i, const void* record)> SetPreset{"progress", "Garage_SetPreset"};
bind::Fn<void(void* string, const char* text, i32 length)> AssignText{"progress", "String_AssignBuffer"};
bind::Fn<void(void* string)> ReleaseText{"progress", "String_Release"};
bind::Var<char> EmptyText{"progress", "EmptyStringText"};
bind::Var<u8*> Profile{"progress", "g_ProfileModule"};

constexpr u8 kSkills = 0x37, kBuiltIn = 4;       // the first four are always there and always on

// ---- streams as the game's writers and readers want them
struct Stream {
    void* const* calls;
    Bytes data;
    std::size_t at = 0;
};
u64 Nothing(Stream*) { return 0; }
void Put(Stream* s, const void* p, u32 n) { s->data.insert(s->data.end(), static_cast<const u8*>(p), static_cast<const u8*>(p) + n); }
u64 PutSoFar(Stream* s) { return s->data.size(); }
bool Take(Stream* s, void* p, u32 n) {
    if (s->data.size() - s->at < n) return false;
    std::memcpy(p, s->data.data() + s->at, n);
    s->at += n;
    return true;
}
void Seek(Stream* s, u64 to) { s->at = std::min<std::size_t>(static_cast<std::size_t>(to), s->data.size()); }
u64 TakenSoFar(Stream* s) { return s->at; }
void* C(auto f) { return reinterpret_cast<void*>(f); }
void* const kPutting[] = {C(Nothing), C(Put), C(Nothing), C(Nothing), C(Nothing), C(Nothing), C(PutSoFar), C(Nothing), C(Nothing), C(Nothing)};
void* const kTaking[] = {C(Nothing), C(Nothing), C(Nothing), C(Take), C(Nothing), C(Seek), C(TakenSoFar), C(Nothing), C(Nothing), C(Nothing)};

Bytes Written(void (*save)(void*, u8*)) {
    Stream s{kPutting, {}};
    std::vector<u64> writer(0x1700 / 8);
    At<Stream*>(writer.data(), 0x1188) = &s;
    At<u8>(writer.data(), 0x1194) = 1;           // without the marks around a section, which Wrap puts there
    save(nullptr, reinterpret_cast<u8*>(writer.data()));
    return std::move(s.data);
}
void ReadIn(void (*load)(void*, u8*), const Section& section, const Bytes& body) {
    Stream s{kTaking, Wrap(section, body)};
    std::vector<Entry> tags = Tags(section, body.size());
    std::vector<u64> reader(0x1700 / 8);
    u8* r = reinterpret_cast<u8*>(reader.data());
    At<Stream*>(r, 0x1060) = &s;
    At<i32>(r, 0x106C) = static_cast<i32>(s.data.size());
    At<Entry*>(r, 0x1090) = tags.data();
    At<i32>(r, 0x1098) = 2;
    At<i32>(r, 0x109C) = static_cast<i32>(tags.size());
    load(nullptr, r);
}

// ---- the parts, out of the game and back
// The record's numbers lie behind a mask that is made anew with every load; the game's own getters know it. Its setters are for what happens in
// play: they would count it as done just now, for trophies too. So the difference goes in behind the mask.
template <class T, class V> void PutMasked(u8* at, V has, V want) { At<T>(at, 0) ^= std::bit_cast<T>(has) ^ std::bit_cast<T>(want); }
u8* CountAt(std::size_t i) { return At<u8*>(*PlayRecord, 0x18) + 0x40 + i * 4; }
u8* PointsAt(std::size_t i) { return At<u8*>(*PlayRecord, 0x18) + 0x228 + i * 8; }
u8* SumPlace(std::size_t i) { return At<u8*>(*PlayRecord, 0x18) + 0x270 + i * 8; }
void PutCount(u16 i, u32 v) { PutMasked<u32>(CountAt(i), CountOf(*PlayRecord, i), v); }
void PutPoints(u16 i, u64 v) { PutMasked<u64>(PointsAt(i), PointsOf(*PlayRecord, i), v); }
void PutSum(u16 i, double v) { PutMasked<u64>(SumPlace(i), SumAt(*PlayRecord, i), v); }

std::optional<Record> RecordNow() {
    u8* m = *PlayRecord;
    if (!m || !At<u8*>(m, 0x18) || !At<u8*>(m, 0x28)) return {};
    Record r;
    for (u16 i = 0; i < kCounts; ++i) r.counts.push_back(CountOf(m, i));
    for (u16 i = 0; i < kPoints; ++i) r.points.push_back(PointsOf(m, i));
    for (u16 i = 0; i < kSums; ++i) r.sums.push_back(SumAt(m, i));
    r.since.assign(At<u8*>(m, 0x28), At<u8*>(m, 0x28) + kSince);
    return r;
}
void PutRecord(const Record& r) {
    if (!RecordNow()) return;
    for (u16 i = 0; i < kCounts; ++i) if (!SharedCount(i)) PutCount(i, r.counts[i]);
    for (u16 i = 0; i < kPoints; ++i) if (!SharedPoints(i)) PutPoints(i, r.points[i]);
    for (u16 i = 0; i < kSums; ++i) PutSum(i, r.sums[i]);
    std::memcpy(At<u8*>(*PlayRecord, 0x28), r.since.data(), kSince);
}

struct Span { std::size_t at, n; };
constexpr Span kLikeSpans[] = {{0x20, 6}, {0x50, 26}, {0x120, 26}};
std::optional<std::vector<i64>> LikesNow() {
    u8* m = *LikesMgr;
    if (!m) return {};
    std::vector<i64> v;
    const HoldSrw hold(m + 0x10, HoldSrw::shared);
    for (const Span& s : kLikeSpans) v.insert(v.end(), &At<i64>(m, s.at), &At<i64>(m, s.at) + s.n);
    return v;
}
void PutLikes(const std::vector<i64>& v) {
    u8* m = *LikesMgr;
    if (!m || v.size() != kLikes) return;
    const HoldSrw hold(m + 0x10, HoldSrw::exclusive);
    const i64* from = v.data();
    for (const Span& s : kLikeSpans) { std::memcpy(m + s.at, from, s.n * sizeof *from); from += s.n; }
}

u8* SkillAt(u8 id) { return At<u8*>(*Apas, 0x30 + id * std::size_t{8}); }
u32 MarkOf(u8 id) { return At<u32>(*Apas, 0x238 + id * std::size_t{4}); }
u8 IdOf(u32 mark) {
    u8 id = kBuiltIn;
    while (id < kSkills && MarkOf(id) != mark) ++id;
    return id;
}
std::optional<Skills> SkillsNow() {
    if (!*Apas) return {};
    Skills s;
    for (u8 id = kBuiltIn; id < kSkills; ++id) if (const u8* x = SkillAt(id)) s.owned.push_back({MarkOf(id), At<u64>(x, 8), At<u8>(x, 0x79), At<u8>(x, 0x7A)});
    for (i32 i = 0; i < At<i32>(*Apas, 0x220) && i < kSkills; ++i) if (const u8 id = At<u8>(*Apas, 0x1E8 + static_cast<std::size_t>(i)); id >= kBuiltIn && id < kSkills) s.active.push_back(MarkOf(id));
    return s;
}
// How many the game did not take: its board has no place, or the network's facilities do not give him that much here.
int PutSkills(const Skills& own) {
    const std::optional<Skills> here = SkillsNow();
    if (!here) return 0;
    int refused = 0;
    const SkillPlan plan = PlanSkills(*here, own);
    for (const Skill& s : plan.unlock) {
        const u8 id = IdOf(s.mark);
        if (id >= kSkills || !UnlockSkill(*Apas, id) || !SkillAt(id)) { ++refused; continue; }
        At<u8>(SkillAt(id), 0x79) = s.seen;
        At<u8>(SkillAt(id), 0x7A) = s.number;
    }
    for (const u32 mark : plan.off) if (const u8 id = IdOf(mark); id < kSkills) SwitchSkill(*Apas, id, 0);
    for (const u32 mark : plan.on) if (const u8 id = IdOf(mark); id >= kSkills || !SkillAt(id) || !SwitchSkill(*Apas, id, 1)) ++refused;
    return refused;
}

std::optional<Bytes> MusicNow() {
    u8* m = *Music;
    if (!m) return {};
    Bytes b(m, m + kMusicBytes);                 // as the game's save has it: which song it is lies elsewhere while one plays
    At<u32>(b.data(), 0x1904) = At<u32>(m, 0x1930);
    At<u8>(b.data(), 0x190C) = At<u8>(m, 0x1911);
    At<u16>(b.data(), 0x190D) = 0;               // and nothing plays when it comes back
    return b;
}
std::optional<Bytes> TrainingNow() { return *Training ? std::optional(Written(SaveTraining.ptr())) : std::nullopt; }

// The same results may lie in another order after a load: this sum does not mind. An entry without a result has no value worth a look.
u64 TrainingSum() {
    u8* m = *Training;
    const u8* e = m ? At<u8*>(m, 0x3A0) : nullptr;
    u64 sum = e ? At<u32>(m, 0x18C) : 0;
    for (i32 i = 0; e && i < At<i32>(m, 0x3AC); ++i, e += 0x18) if (At<u32>(e, 0x10)) sum += kept::Mix(At<i32>(e, 0xC) > 0 ? At<u32>(e, 8) + 2ull : 1, e, 8);
    return sum;
}

// The game's reader adds to the results that are there and changes none of them, so the host's go first. It takes nothing while Sam is in a
// training: then they come back.
void PutTraining(const Bytes& own) {
    u8* map = *Training + 0x3A0;
    u8* const entries = At<u8*>(map, 0);
    const i32 used = At<i32>(map, 8);
    const Bytes before(entries, entries + (entries ? At<i32>(map, 0xC) * std::size_t{0x18} : 0));
    std::fill_n(entries, before.size(), u8{0});  // a place without a hash is free
    At<i32>(map, 8) = 0;
    ReadIn(LoadTraining.ptr(), kTraining, own);
    if (used && !At<i32>(map, 8) && TrainingNow() != own) { std::copy(before.begin(), before.end(), entries); At<i32>(map, 8) = used; }
}

constexpr std::size_t kPresetsAt = 0x50048, kPresetSize = 0x20;
std::optional<std::vector<Preset>> PresetsNow() {
    u8* m = *Garage;
    if (!m) return {};
    std::vector<Preset> v(kPresets);
    const HoldSrw hold(m, HoldSrw::shared);
    for (std::size_t i = 0; i < kPresets; ++i) {
        const u8* r = m + kPresetsAt + i * kPresetSize;
        std::memcpy(v[i].parts.data(), r, 8);
        v[i].more = At<u32>(r, 8);
        const char* name = At<const char*>(r, 0x10);
        if (name) v[i].name.assign(name, strnlen(name, 1024));
    }
    return v;
}
void PutPresets(const std::vector<Preset>& own) {
    const auto here = PresetsNow();
    if (!here) return;
    for (std::size_t i = 0; i < kPresets && i < own.size(); ++i) {
        if ((*here)[i] == own[i]) continue;
        u8 r[kPresetSize]{};                     // without the mark of who made it: that one is the host's
        std::memcpy(r, own[i].parts.data(), 8);
        At<u32>(r, 8) = own[i].more;
        At<const char*>(r, 0x10) = &*EmptyText;
        AssignText(r + 0x10, own[i].name.data(), static_cast<i32>(own[i].name.size()));
        SetPreset(nullptr, static_cast<i32>(i), r);
        ReleaseText(r + 0x10);
    }
}

Progress Now() {
    Progress p;
    p.record = RecordNow();
    p.likes = LikesNow();
    p.skills = SkillsNow();
    p.music = MusicNow();
    p.training = TrainingNow();
    p.presets = PresetsNow();
    return p;
}

u8* Options() { return *Profile ? At<u8*>(*Profile, 0xA0) : nullptr; }

class ProgressFeature : public Feature {
public:
    ProgressFeature() : Feature("progress", 47) {}
    void Setup() override {
        // Without it nobody could tell the host's numbers from the player's own, and nothing would be kept.
        hooked_ = hook::Install(LoadRecord, +[](void* unused, u8* reader) { loaded = true; load_original(unused, reader); }, &load_original);
    }
    void Types() override { session::Define(kRules, "rules", TypeInfo{}); }

    void After(float) override {
        const u64 now = NowMs();
        SameLevel(now);
        if (!hooked_ || !session::GuestRole()) return;
        if (loaded.exchange(false)) own_ = mixed_ = false;
        if (own_ && !mixed_ && g_world.in && g_world.phase != Phase::loading && now >= next_ms_) {
            next_ms_ = now + 1000;
            Learn(now);
        }
        if (!own_) PutBack(now);
        const bool leaves = !own_ || !g_world.in || !session::Up();
        if (changed_ && !writing && now >= (leaves ? 0 : due_ms_)) Write(now);
    }

    std::string Command(const std::vector<std::string>& a) override {
        const std::string c = a.empty() ? "state" : a[0];
        const std::size_t i = a.size() > 1 ? std::strtoul(a[1].c_str(), nullptr, 10) : ~std::size_t{0};
        if (c == "level" && a.size() == 3 && Options()) {        // what the game's own menu writes
            Options()[1] = static_cast<u8>(i);
            Options()[0x48] = a[2] == "1";
            return Ok();
        }
        if (!g_world.in) return Fail("no world");
        const Progress p = Now();
        if (!p.record || !p.likes || !p.skills || !p.music || !p.training || !p.presets) return Fail("the game does not have it all");
        const auto sum = [](const Bytes& b) { return Fmt("%016llx", static_cast<unsigned long long>(kept::Mix(1, b.data(), b.size()))); };
        const auto num = [](const auto& v) { return std::to_string(v); };
        if (c == "state") {
            Json j;
            j.Bool("own", own_ && !mixed_).Int("order", static_cast<i64>(order_)).Bool("to_write", changed_).Int("level", Options() ? Options()[1] : -1).Bool("brutal", Options() && Options()[0x48]);
            j.Raw("counts", JsonList(p.record->counts, num)).Raw("points", JsonList(p.record->points, num)).Raw("sums", JsonList(p.record->sums, [](double v) { return Fmt("%.17g", v); }));
            j.Str("since", sum(p.record->since)).Raw("likes", JsonList(*p.likes, num));
            j.Raw("skills", JsonList(p.skills->owned, [](const Skill& s) { return std::to_string(IdOf(s.mark)); })).Raw("active", JsonList(p.skills->active, [](u32 m) { return std::to_string(IdOf(m)); }));
            j.Int("capacity", At<i32>(*Apas, 8)).Str("music", sum(*p.music)).Str("training", Fmt("%016llx", static_cast<unsigned long long>(TrainingSum()))).Int("training_bytes", static_cast<i64>(p.training->size()));
            j.Raw("presets", JsonList(*p.presets, [](const Preset& x) { return Json().Str("name", x.name).Raw("parts", JsonList(x.parts, [](u16 v) { return std::to_string(v); })).Int("more", x.more).Object(); }));
            return Ok(j.Fields());
        }
        // For tests: as if he had played for it.
        const double v = a.size() > 2 ? std::atof(a[2].c_str()) : 0;
        if (c == "count" && a.size() == 3 && i < kCounts) { PutCount(static_cast<u16>(i), static_cast<u32>(v)); return Ok(); }
        if (c == "points" && a.size() == 3 && i < kPoints) { PutPoints(static_cast<u16>(i), static_cast<u64>(v)); return Ok(); }
        if (c == "sum" && a.size() == 3 && i < kSums) { PutSum(static_cast<u16>(i), v); return Ok(); }
        if (c == "like" && a.size() == 3 && i < kLikes) { auto l = *p.likes; l[i] = static_cast<i64>(v); PutLikes(l); return Ok(); }
        if (c == "unlock" && i >= kBuiltIn && i < kSkills) return UnlockSkill(*Apas, static_cast<u8>(i)) ? Ok() : Fail("the game says no");
        if (c == "switch" && a.size() == 3 && i >= kBuiltIn && i < kSkills) return SwitchSkill(*Apas, static_cast<u8>(i), a[2] == "1") ? Ok() : Fail("the game says no");
        if (c == "preset" && a.size() == 3 && i < kPresets) { auto x = *p.presets; x[i].name = a[2]; ++x[i].parts[0]; PutPresets(x); return Ok(); }
        if (c == "keep") { test_ = p; return Ok(); }              // and `back`: what a guest's load does, in any game
        if (c == "back") return PutAll(test_) ? Ok() : Fail("the game faulted");
        return Fail("state | level <0..5> <0|1> | count|points|sum|like <i> <value> | unlock <skill> | switch <skill> <0|1> | preset <i> <name> | keep | back");
    }

private:
    // ---- how hard it is
    void SameLevel(u64 now) {
        if (now < level_ms_ || !session::Up() || !Options()) return;
        level_ms_ = now + 500;
        const ObjKey key = MakeKey(kRules, 0);
        const Level here{Options()[1], Options()[0x48]};
        if (session::Host()) {
            session::Create(key);
            session::Put(key, 0, here);
            return;
        }
        session::Update u;
        Level l;
        if (!Acting() || !session::Get(key, u) || u.data.empty() || u.data[0].size() != sizeof l) return;
        std::memcpy(&l, u.data[0].data(), sizeof l);
        if (!Sane(l) || l == here) return;
        Options()[1] = l.number;                 // as the game's menu does, but his own profile is not to be written for it
        Options()[0x48] = l.brutal;
        ++counters["level_from_host"];
    }

    // ---- his own
    std::filesystem::path FileOf(int n) const {
        return std::filesystem::path(Dir()) / L"progress" / Wide(Fmt("%016llx-%016llx-%d.st2", static_cast<unsigned long long>(account_), static_cast<unsigned long long>(campaign_), n));
    }
    std::optional<File> Kept() {
        std::optional<File> best;
        turn_ = 0;
        order_ = 0;
        for (int n = 0; n < 2; ++n) {
            std::ifstream in(FileOf(n), std::ios::binary);
            if (!in) continue;
            std::optional<File> f = Decode({std::istreambuf_iterator<char>(in), {}}, account_, campaign_);
            if (!f) { LogError("progress: a file with this player's progress is damaged and not used"); ++counters["bad_files"]; }
            else if (!best || f->order > best->order) { best = std::move(f); turn_ = 1 - n; order_ = best->order; }
            else continue;
            if (!best) turn_ = n;                // the damaged one goes first
        }
        return best;
    }
    // False: the game faulted over a part of it.
    bool PutAll(const Progress& p) {
        bool whole = true;
        const auto part = [&](const char* what, bool there, const std::function<void()>& put) { if (there && !Guarded(what, put)) { ++counters["faults"]; whole = false; } };
        part("his play record", p.record.has_value(), [&] { PutRecord(*p.record); });
        part("his likes", p.likes.has_value(), [&] { PutLikes(*p.likes); });
        part("his skills", p.skills.has_value(), [&] { counters["skills_refused"] += PutSkills(*p.skills); });
        part("his training", p.training.has_value(), [&] { if (TrainingNow() != p.training) PutTraining(*p.training); });
        part("his music", p.music.has_value(), [&] { if (MusicNow() != p.music) ReadIn(LoadMusic.ptr(), kMusic, *p.music); });
        part("his vehicle presets", p.presets.has_value(), [&] { PutPresets(*p.presets); });
        return whole;
    }
    void PutBack(u64 now) {
        const bool stands = Acting() && g_world.in && g_world.phase == Phase::world && bodies::Usable(g_world.entity) && transfer::Campaign() && transfer::Player();
        if (!stands || calm_world_ != g_world.serial) { calm_world_ = g_world.serial; calm_ms_ = now; return; }
        if (now - calm_ms_ < 500 || writing || changed_) return;
        account_ = transfer::Player();
        campaign_ = transfer::Campaign();
        own_ = true;
        const std::optional<File> kept = Kept();
        if (!kept) { ++counters["first_joins"]; Learn(now); return; }
        const Progress& p = kept->progress;
        const bool whole = PutAll(p);
        last_ = p;
        if (!whole) {                            // the file has what he earned, the game now a mixture: nothing is learnt from this world
            LogError("progress: not all of this player's progress could be put back; what is kept stays as it is");
            mixed_ = true;
            return;
        }
        ++counters["put_back"];
        Log("progress: this player's own is back, as kept with number %llu", static_cast<unsigned long long>(order_));
        Learn(now);
    }
    void Learn(u64 now) {
        Progress p = Now();
        if (p == last_) return;
        // Steps and seconds change all the time and can wait a little; what he chose or unlocked cannot.
        const bool chose = p.skills != last_.skills || p.presets != last_.presets || p.training != last_.training;
        if (!changed_) due_ms_ = std::max(written_ms_ + 10000, now);
        if (chose) due_ms_ = std::min(due_ms_, now + 1000);
        last_ = std::move(p);
        changed_ = true;
    }
    void Write(u64 now) {
        changed_ = false;
        written_ms_ = now;
        writing = true;
        ++order_;
        std::error_code ec;
        std::filesystem::create_directories(FileOf(0).parent_path(), ec);
        std::thread([path = FileOf(turn_), data = Encode(last_, account_, campaign_, order_)] {
            if (!kept::WriteWhole(path, {{reinterpret_cast<const char*>(data.data()), data.size()}})) LogError("progress: this player's progress could not be kept");
            writing = false;
        }).detach();
        turn_ = 1 - turn_;
        ++counters["written"];
    }

    inline static void (*load_original)(void*, u8*) = nullptr;
    inline static std::atomic<bool> loaded{false}, writing{false};   // a save's numbers came in; a file is on its way to the disk
    bool hooked_ = false;
    bool own_ = false;                   // what the game has is this player's own
    bool mixed_ = false;                 // but for something the game did not take
    bool changed_ = false;               // and not in a file yet
    Progress last_, test_;
    u64 account_ = 0, campaign_ = 0, order_ = 0;
    int turn_ = 0;                       // which of the two files is next
    u64 next_ms_ = 0, due_ms_ = 0, written_ms_ = 0, calm_ms_ = 0, level_ms_ = 0;
    u32 calm_world_ = 0;
} g_progress;
}  // namespace
}  // namespace st2
