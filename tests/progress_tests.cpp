// What a guest earned: the file it is kept in, what of it goes back, and what the game's own readers are given.
#include <bit>
#include <limits>

#include "check.hpp"
#include "mod/features/players_progress_rules.hpp"

using namespace st2;
using namespace st2::progress;

static Progress Full() {
    Progress p;
    Record r;
    for (std::size_t i = 0; i < kCounts; ++i) r.counts.push_back(static_cast<u32>(i * 977));
    for (std::size_t i = 0; i < kPoints; ++i) r.points.push_back(i << 40 | 5);
    for (std::size_t i = 0; i < kSums; ++i) r.sums.push_back(static_cast<double>(i) * -1.25);
    r.since.assign(kSince, 7);
    p.record = r;
    p.likes = std::vector<i64>(kLikes, 1234567890123);
    (*p.likes)[3] = -4;
    p.skills = Skills{{{11, 0x100000002, 1, 5}, {12, ~u64{0}, 0, 6}}, {12, 11}};
    p.music = Bytes(kMusicBytes, 9);
    p.training = Bytes{1, 2, 3};
    p.presets = std::vector<Preset>{{{1, 2, 3, 65535}, 77, "Schnell \xC3\xBC"}, {}, {{}, 0, ""}};
    return p;
}

static void KeptWhole() {
    const Progress p = Full();
    const Bytes b = Encode(p, 10, 20, 3);
    const auto f = Decode(b, 10, 20);
    CHECK(f && f->order == 3 && f->progress == p);
    CHECK(!Decode(b, 11, 20) && !Decode(b, 10, 21));             // another player, another host's campaign
    const auto none = Decode(Encode({}, 1, 2, 9), 1, 2);
    CHECK(none && none->order == 9 && none->progress == Progress{});
    // Whatever half of it was written, and whatever byte is another one: it is not taken.
    for (std::size_t n = 0; n < b.size(); n += n < 200 ? 1 : 97) CHECK(!Decode(Bytes(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(n)), 10, 20));
    for (std::size_t n = 0; n < b.size(); n += n < 200 ? 1 : 97) { Bytes c = b; c[n] ^= 0x10; CHECK(!Decode(c, 10, 20)); }
    Bytes longer = b;
    longer.push_back(0);
    CHECK(!Decode(longer, 10, 20));
}
// A whole file with one part that is not as it has to be: the others are used.
static void Parts() {
    Progress p = Full();
    p.record->counts.pop_back();
    p.likes->push_back(1);
    p.music->pop_back();
    p.training->clear();
    const auto f = Decode(Encode(p, 1, 1, 1), 1, 1);
    CHECK(f && !f->progress.record && !f->progress.likes && !f->progress.music && !f->progress.training);
    CHECK(f && f->progress.skills == p.skills && f->progress.presets == p.presets);
    p = Full();
    p.record->sums[4] = std::numeric_limits<double>::quiet_NaN();
    const auto g = Decode(Encode(p, 1, 1, 1), 1, 1);
    CHECK(g && !g->progress.record && g->progress.likes);
}
static void Shared() {
    int n = 0;
    for (std::size_t i = 0; i < kCounts; ++i) n += SharedCount(i);
    CHECK(n == 9 && SharedCount(0x17) && SharedCount(0x1E) && SharedCount(0x76) && !SharedCount(0x16) && !SharedCount(0x1F) && !SharedCount(0));
    CHECK(SharedPoints(7) && !SharedPoints(0) && !SharedPoints(4) && !SharedPoints(8));
}
static Skills Has(std::initializer_list<u32> owned, std::vector<u32> active) {
    Skills s;
    for (const u32 m : owned) s.owned.push_back({m, m, 0, 0});
    s.active = std::move(active);
    return s;
}
static void Board() {
    CHECK(PlanSkills(Has({1, 2}, {1, 2}), Has({1, 2}, {1, 2})) == SkillPlan{});
    // The host has 3, the player 4: he keeps both, and only what he had on is on.
    const SkillPlan p = PlanSkills(Has({1, 2, 3}, {1, 3, 2}), Has({1, 2, 4}, {1, 2, 4}));
    CHECK(p.unlock.size() == 1 && p.unlock[0].mark == 4);
    CHECK((p.off == std::vector<u32>{2, 3}) && (p.on == std::vector<u32>{2, 4}));
    const SkillPlan none = PlanSkills(Has({1, 2}, {2, 1}), Has({}, {}));
    CHECK(none.unlock.empty() && (none.off == std::vector<u32>{1, 2}) && none.on.empty());
    const SkillPlan more = PlanSkills(Has({1, 2}, {2}), Has({1, 2}, {2, 1}));
    CHECK(more.off.empty() && more.on == std::vector<u32>{1});
}
// The way the game looks a tag up in its map (0x140186ab0).
static const Entry* Find(const std::vector<Entry>& m, u32 tag) {
    const i32 mask = static_cast<i32>(m.size()) - 1, home = static_cast<i32>((Crc(tag) | 0x80000000) & static_cast<u32>(mask));
    i32 i = home;
    const auto want = [&](i32 at) { return static_cast<i32>(m[static_cast<std::size_t>(at)].hash & static_cast<u32>(mask)); };
    while (m[static_cast<std::size_t>(i)].hash && home < want(i)) if ((i = (i + 1) & mask) == home) return nullptr;
    while (m[static_cast<std::size_t>(i)].hash) {
        const Entry& e = m[static_cast<std::size_t>(i)];
        if (home < want(i)) return nullptr;
        if (e.hash == (Crc(tag) | 0x80000000) && e.tag == tag) return &e;
        if ((i = (i + 1) & mask) == home) return nullptr;
    }
    return nullptr;
}
static void Readers() {
    CHECK(Crc(0) == 0 && Crc(1) == 0xDD45AAB8);                 // CRC-32C, as the processor has it
    for (const Section& s : {kMusic, kTraining}) {
        const Bytes body(100, 5), b = Wrap(s, body);
        const std::vector<Entry> tags = Tags(s, body.size());
        CHECK(std::has_single_bit(tags.size()));
        const Entry *first = Find(tags, s.begin), *last = Find(tags, s.end);
        CHECK(first && first->at == u64{s.version} << 32 && last && last->at == 104);
        CHECK(!Find(tags, 0x12345));
        u32 m = 0;
        std::memcpy(&m, b.data(), 4);
        CHECK(m == Mark(s.begin));
        std::memcpy(&m, b.data() + 104, 4);
        CHECK(m == Mark(s.end) && b.size() == 124 && b[4] == 5 && b[103] == 5);
    }
}
static void Levels() {
    CHECK(Sane({0, 0}) && Sane({3, 1}) && Sane({5, 0}) && !Sane({6, 0}) && !Sane({3, 2}));
}

int main() {
    KeptWhole();
    Parts();
    Shared();
    Board();
    Readers();
    Levels();
    std::puts("ok");
    return 0;
}
