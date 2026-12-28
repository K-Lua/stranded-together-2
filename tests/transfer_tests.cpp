// The mod's own saves of the host's sessions: which file a state goes to, which are left alone, what counts as newest
// (native/mod/session_save.hpp, session_file.hpp), and when a save is due and done (native/mod/transfer_rules.hpp).
#include <random>

#include "check.hpp"
#include "core/delta.hpp"
#include "mod/session_file.hpp"
#include "mod/transfer_rules.hpp"

using namespace st2;
using namespace st2::transfer;
using kept::Is;

static kept::Id IdOf(u64 n) { kept::Id id{}; std::memcpy(id.data(), &n, sizeof n); return id; }

// A folder, a host who plays in it, and the mod's rules between them, without a game.
struct Pc {
    std::filesystem::path saves;
    u64 owner, order = 1000, saves_made = 0;
    Played now;
    kept::Journal game;
    static inline u64 lines = 0;
    explicit Pc(const char* name, u64 account = 1) : saves(std::filesystem::temp_directory_path() / (std::string("st2_kept_") + std::to_string(GetCurrentProcessId()) + name)), owner(kept::Owner(account)) {}
    void Clear() { std::error_code ec; std::filesystem::remove_all(saves, ec); }
    kept::Id NextId() { return IdOf(owner * 1000 + ++saves_made); }
    void NewGame() { now.Fresh(++lines); }
    void Load(const kept::Id& id) { if (now.Loaded(id, game, lines + 1)) game.Add({id, ++lines, 0, 0, 0, 0}); }
    kept::Id GameSaves(u32 play = 0) { const kept::Id id = NextId(); now.id = id; game.Add({id, now.line, now.base, ++order, play, 0}); return id; }
    kept::Id last{};
    int Save(u32 play = 100, const char* body = "a world") {
        const kept::Id id = last = NextId();
        now.Made(id);
        kept::Head h;
        h.order = ++order;
        h.play_s = play;
        h.unix_ms = static_cast<i64>(order);
        const int n = kept::Store(saves, owner, now, h, body);
        if (n >= 0) { now.Stored(id, {h.line, h.order}); order = std::max(order, h.order); }
        return n;
    }
    kept::File File(int n, kept::Body* body = nullptr) const { return kept::Look(saves, owner, n, false, body); }
    std::size_t Files() const { return kept::List(saves, owner).size(); }
    // A new run of the game: what was learnt is on the disk only.
    void Restart() { kept::WriteJournal(saves, owner, game); game = kept::ReadJournal(saves, owner); now = {}; }
    void PlayFile(int n) { const kept::File f = File(n); const kept::Id id = NextId(); now.own[id] = {f.head.line, f.head.order}; Load(id); }
    void Write(const std::filesystem::path& p, const std::string& what) const { std::filesystem::create_directories(p.parent_path()); FILE* f = _wfopen(p.c_str(), L"wb"); CHECK(f); std::fwrite(what.data(), 1, what.size(), f); std::fclose(f); }
};

static void OwnLine() {
    Pc p("line");
    p.Clear();
    const kept::Id by_hand = IdOf(7);
    p.Load(by_hand);
    const int a = p.Save(100);
    CHECK(a >= 0 && p.Save(200) == a && p.Save(300) == a);
    const kept::Id third = p.last, autosave = p.GameSaves(310);
    CHECK_EQ(p.Save(400), a);
    p.Load(p.last);                                            // a death: the mod's own save again
    CHECK_EQ(p.Save(410), a);
    const u64 best = p.File(a).head.order;
    // Everything older than what is in the file: what is there stays.
    p.Load(autosave);
    const int b = p.Save(320);
    CHECK(b != a && p.File(a).head.order == best && p.File(a).head.play_s == 410);
    CHECK_EQ(p.File(b).head.line, p.File(a).head.line);       // but it is the same line of play
    p.Load(third);
    const int c = p.Save(305);
    CHECK(c != a && c != b && p.File(b).head.play_s == 320);
    CHECK_EQ(p.Save(306), c);
    p.Clear();
}
static void ShortTries() {
    Pc p("tries");
    p.Clear();
    p.Load(IdOf(7));
    const int main = p.Save(100000, "41 hours");
    for (int i = 0; i < 40; ++i) {                             // an old save, or a new game, for a few minutes each
        p.Restart();
        if (i % 2) p.NewGame(); else p.Load(IdOf(8));
        CHECK(p.Save(60) != main);
    }
    CHECK_EQ(p.File(main).head.play_s, 100000u);
    CHECK_EQ(p.Files(), static_cast<std::size_t>(kept::kFiles));       // the tries of one line went first, though newer
    p.Restart();
    p.PlayFile(main);
    CHECK_EQ(p.Save(100100), main);                            // and back: goes on in its file
    p.Restart();
    p.Load(IdOf(8));                                           // the journal knows it: no line of its own again
    p.Save(61);
    const kept::Id again = p.last;
    p.Load(again);
    CHECK(p.Save(62) != main);
    p.Clear();
}
static void AcrossRuns() {
    Pc p("runs");
    p.Clear();
    p.Load(IdOf(7));
    const int a = p.Save(100);
    const kept::Id sleep = p.GameSaves(120);
    p.Restart();
    p.Load(sleep);                                             // "Continue": the game's save comes from what is in the file
    CHECK_EQ(p.Save(130), a);
    p.Restart();
    p.Load(sleep);                                             // again, but now the file is ahead of it
    CHECK(p.Save(125) != a && p.File(a).head.play_s == 130);
    // The journal is lost: nothing is known, nothing is written over.
    p.game = {};
    p.now = {};
    p.Load(sleep);
    const std::size_t before = p.Files();
    p.Save(126);
    CHECK(p.Files() == before + 1 && p.File(a).head.play_s == 130);
    p.Clear();
}
static void TwoPcs() {
    Pc a("cloud"), b("cloud");
    a.Clear();
    b.saves_made = 500;
    b.order = 5;                                               // its clock is years behind
    a.Load(IdOf(7));
    const int n = a.Save(100);
    b.PlayFile(n);
    CHECK_EQ(b.Save(200), n);
    CHECK_EQ(kept::Newest(kept::List(b.saves, b.owner)), 0);
    CHECK(b.File(n).head.order > a.order);                     // later than what it comes from, whatever the clock says
    const int own = a.Save(110);                               // the first PC still runs: it does not go over the other's
    CHECK(own != n && a.File(n).head.play_s == 200);
    a.Clear();
}
static void Accounts() {
    CHECK(kept::Owner(76561190000000001ull) != kept::Owner(76561190000000002ull) && !kept::Owner(0));
    Pc a("two", 1), b("two", 2);
    a.Clear();
    a.Load(IdOf(7));
    b.Load(IdOf(7));
    const int n = a.Save(100);
    b.Save(200);
    CHECK(a.File(n).head.play_s == 100 && a.Files() == 1 && b.Files() == 1);
    // A folder copied by hand to another account's name is not his.
    std::filesystem::copy_file(kept::PathOf(a.saves, a.owner, n, false), kept::PathOf(b.saves, b.owner, 40, false));
    CHECK(kept::Look(b.saves, b.owner, 40, false).is == Is::other);
    a.Clear();
}
static void Broken() {
    Pc p("broken");
    p.Clear();
    p.Load(IdOf(7));
    const int a = p.Save(100, "a long world, long enough to be spoiled");
    CHECK(p.File(a).is == Is::good);
    const auto path = kept::PathOf(p.saves, p.owner, a, false);
    {                                                          // one byte in the middle
        FILE* f = _wfopen(path.c_str(), L"r+b");
        CHECK(f);
        std::fseek(f, sizeof(kept::Head) + 10, SEEK_SET);
        std::fputc('?', f);
        std::fclose(f);
    }
    CHECK(p.File(a).is == Is::damaged);
    p.now = {};
    p.Load(IdOf(9));
    const int b = p.Save(110);
    CHECK(b != a && p.File(a).is == Is::damaged);
    p.Write(kept::PathOf(p.saves, p.owner, 20, false), "");    // nothing in it
    CHECK(p.File(20).is == Is::damaged);
    kept::Head later;
    later.version = 3;
    p.Write(kept::PathOf(p.saves, p.owner, 21, false), std::string(reinterpret_cast<const char*>(&later), sizeof later) + "x");
    CHECK(p.File(21).is == Is::other);
    p.Write(path.native() + L".tmp", "half of a wor");         // the PC went off while it was written
    CHECK(p.File(b).is == Is::good && p.Files() == 4);
    {
        const kept::Handle held(CreateFileW(kept::PathOf(p.saves, p.owner, b, false).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(held && p.File(b).is == Is::busy);
        const int c = p.Save(120);                             // somebody holds the file: another one, nothing is lost
        CHECK(c >= 0 && c != b);
    }
    CHECK(p.File(b).is == Is::good && p.File(b).head.play_s == 110);
    // None of the bad ones is ever dropped or written over.
    for (int i = 0; i < 30; ++i) { p.NewGame(); p.Save(1); }
    CHECK(p.File(a).is == Is::damaged && p.File(20).is == Is::damaged && p.File(21).is == Is::other);
    CHECK(kept::Look(p.saves, p.owner, 90, false).is == Is::none);
    p.Clear();
}
static void OldFiles() {
    Pc p("old");
    p.Clear();
    kept::Head h;
    h.version = 1;
    h.order = 3;
    h.unix_ms = 1700000000000;
    h.bytes = 5;
    p.Write(kept::PathOf(p.saves, 0, 1, true), std::string(reinterpret_cast<const char*>(&h), kept::kOldHead) + "world");
    kept::Body body;
    const kept::File f = kept::Look(p.saves, p.owner, 1, true, &body);
    CHECK(f.is == Is::good && f.head.unix_ms == h.unix_ms && !f.head.line && body.size() == 5);
    CHECK_EQ(kept::Look(p.saves, p.owner, 0, true).is == Is::none, true);
    for (int i = 0; i < 30; ++i) { p.NewGame(); p.Save(1); }
    CHECK(kept::Look(p.saves, p.owner, 1, true).is == Is::good);
    CHECK_EQ(p.Files(), static_cast<std::size_t>(kept::kFiles) + 1);
    int n = 0;
    bool old = false;
    CHECK(kept::ParseRef("old1", n, old) && n == 1 && old && kept::ParseRef("11", n, old) && n == 11 && !old);
    CHECK(!kept::ParseRef("", n, old) && !kept::ParseRef("old", n, old) && !kept::ParseRef("old2", n, old) && !kept::ParseRef("99", n, old) && !kept::ParseRef("-1", n, old) && !kept::ParseRef("1x", n, old));
    p.Clear();
}
static void WhichIsAhead() {
    kept::Head h;
    h.order = 50;
    h.unix_ms = 1000;
    h.play_s = 400;
    kept::GameNewest g;
    CHECK(kept::Ahead(h, g));                                  // no save of the game's at all
    g.there = true;
    g.order = 60;
    g.unix_ms = 1;                                             // the clock went wrong: the numbers decide
    CHECK(!kept::Ahead(h, g));
    g.order = 40;
    g.unix_ms = 99999;
    CHECK(kept::Ahead(h, g));
    g.order = 0;                                               // made without the mod
    CHECK(!kept::Ahead(h, g));
    g.play_s = 300;
    CHECK(!kept::Ahead(h, g));
    g.same_campaign = true;
    CHECK(kept::Ahead(h, g));
    g.play_s = 500;
    CHECK(!kept::Ahead(h, g));
    g.unix_ms = 500;
    CHECK(kept::Ahead(h, g));
}
static void LessPlayTime() {
    std::vector<kept::File> files(3);
    for (int i = 0; i < 3; ++i) { files[i].n = i; files[i].is = Is::good; files[i].head.order = 10u + i; files[i].head.line = 1u + i; }
    files[0].head.play_s = 40000;
    files[1].head.play_s = 50000;
    files[2].head.play_s = 700;
    files[1].head.campaign = IdOf(3);                          // another campaign says nothing
    CHECK_EQ(kept::Newest(files), 2);
    CHECK_EQ(kept::Longer(files, 2), 0);
    CHECK_EQ(kept::Longer(files, 0), -1);
    files[0].head.play_s = 900;                                // a few minutes are not worth a word
    CHECK_EQ(kept::Longer(files, 2), -1);
}
static void JournalText() {
    kept::Journal j;
    j.Add({IdOf(0xFF01), 5, 6, 7, 8, 1700000000000});
    j.Add({IdOf(2), 1, 0, 0, 0, 0});
    const kept::Journal k = kept::Journal::Parse(j.Text() + "0123 rubbish\n");
    const kept::GameSave* g = k.Find(IdOf(0xFF01));
    CHECK(g && g->line == 5 && g->base == 6 && g->order == 7 && g->play_s == 8 && k.Highest() == 7);
    CHECK(k.Find(IdOf(2)) && !k.Find(IdOf(3)));
    CHECK(k.At(1700000002000) == g && !k.At(1700000900000) && !k.At(0));
    CHECK(!kept::Journal::Parse("2\n" + j.Text().substr(2)).Find(IdOf(2)));           // a later version's
    for (u64 i = 0; i < 2000; ++i) j.Add({IdOf(100 + i), 1, 1, i + 1, 0, 0});
    CHECK(!j.Find(IdOf(2)) && j.Find(IdOf(2099)));
    CHECK(kept::Journal::Parse(j.Text()).Find(IdOf(2099)) && j.Text().size() < 1u << 18);
}
static void LoadedWhileWriting() {
    Played p;
    kept::Journal none;
    p.Fresh(1);
    p.Made(IdOf(1));
    p.Loaded(IdOf(50), none, 2);                               // something else is played before the file was there
    p.Stored(IdOf(1), {1, 77});
    CHECK(p.line == 2 && !p.base);
    p.Loaded(IdOf(1), none, 3);
    CHECK(p.line == 1 && p.base == 77);
}
static void Moments() {
    CHECK(GoodForGuests(0, 0) && GoodForGuests(kNoReason, 0) && GoodForGuests(Reasons({2, 3, 34}), 0));      // none, the firing range; an enemy's area, a drive
    for (const int b : {1, 5, 6, 8, 22, 25, 36}) CHECK(!GoodForGuests(Reasons({b}), 19999) && GoodForGuests(Reasons({b}), 20000));
    for (const bool together : {false, true}) {
        CHECK(GoodForOwn(kNoReason, together) && GoodForOwn(Reasons({0, 3}), together) == together && GoodForOwn(Reasons({2, 34}), together) == together);
        for (int b = 0; b < 44; ++b) if (kBadMoment >> b & 1) CHECK(!GoodForOwn(Reasons({3, b}), together));
    }
}
// What is new in one world for somebody who has another: always the same bytes in the end, and nonsense is refused without a crash.
static void Deltas() {
    std::mt19937 rng(5);
    const auto random = [&](std::size_t n) { Bytes b(n); for (u8& x : b) x = static_cast<u8>(rng() % 7 ? rng() : 0); return b; };
    const auto same = [](const Bytes& old, const Bytes& now) {
        const Bytes d = MakeDelta(old, now);
        Bytes back;
        CHECK(ApplyDelta(old, d, now.size(), back) && back == now);
        return d.size();
    };
    const Bytes old = random(200000);
    CHECK(same(old, old) < 20 && same(old, {}) < 20 && same({}, old) < old.size() + 20 && same(random(23), random(24)) < 40 && same({}, {}) == 4);
    for (int i = 0; i < 60; ++i) {
        Bytes now = old;
        for (unsigned k = rng() % 200; k--;) now[rng() % now.size()] ^= 1;
        for (unsigned k = rng() % 20; k--;) {
            const std::size_t at = rng() % now.size(), n = std::min<std::size_t>(rng() % 3000, now.size() - at);
            const Bytes more = random(rng() % 500);
            if (k & 1) now.erase(now.begin() + static_cast<std::ptrdiff_t>(at), now.begin() + static_cast<std::ptrdiff_t>(at + n));
            else now.insert(now.begin() + static_cast<std::ptrdiff_t>(at), more.begin(), more.end());
        }
        CHECK(same(old, now) < 20000);
        Bytes d = MakeDelta(old, now), back;
        for (unsigned k = 1 + rng() % 4; k--;) d[rng() % d.size()] = static_cast<u8>(rng());
        if (rng() & 1) d.resize(rng() % d.size());
        if (ApplyDelta(old, d, now.size(), back)) CHECK(back.size() == now.size());       // the sum over it tells
    }
}
static void GameOver() {
    CHECK(FromLastSave(true, true, 5000, 0) && !FromLastSave(false, true, 5000, 0) && !FromLastSave(true, false, 5000, 0));
    CHECK(!FromLastSave(true, true, 304999, 5000) && FromLastSave(true, true, 305000, 5000));
}
static void Useless() {
    Pause p{10000};
    CHECK(!p.on(0) && !p.on(5));
    u64 now = 1000, last = 0;
    for (unsigned n = 0; n < 100; ++n) {
        const u64 ms = p.Failed(now);
        CHECK(ms == (n < 4 ? 10000ull << n : 120000) && ms >= last && p.on(now) && p.on(now + ms - 1) && !p.on(now + ms));
        now += last = ms;
    }
    p.Failed(now);
    p.Now();                               // back in the session, or the host plays another world: one try at once, and then as long again
    CHECK(!p.on(now) && p.Failed(now) == 120000);
    p.Well();
    CHECK(!p.on(now) && p.Failed(now) == 10000);
}
// A guest's game never writes to a file, whatever is asked for. A flag of the mod's that stood after a fault could once let it through.
static void WhereSavesGo() {
    for (int asked = -128; asked < 128; ++asked) {
        const auto slot = static_cast<std::int8_t>(asked);
        CHECK(SlotFor(true, false, slot) == kMemory && SlotFor(true, true, slot) == kMemory && SlotFor(false, true, slot) == kMemory);
        CHECK(SlotFor(false, false, slot) == slot);        // the host's go where the game wants them
    }
}
static void FlagsEnd() {
    bool flag = false;
    { const Raised r(flag); CHECK(flag); }
    CHECK(!flag);
    try { const Raised r(flag); throw 1; } catch (int) {}
    CHECK(!flag);
}
static void Refused() {
    Disk d;
    d.now = {1};
    d.Loaded(1000);
    CHECK(!d.unsaved());
    d.now = {2};
    CHECK(d.unsaved() && !d.due(180999) && d.due(181000));
    d.Begin(181000, d.now);
    CHECK(!d.End(181500, 0) && d.unsaved());                   // the game dropped it without a word
    CHECK(!d.due(211499) && d.due(211500));
    d.Begin(211500, d.now);
    CHECK(!d.End(212000, 2) && d.unsaved());
    d.Begin(242000, d.now);
    d.now = {3};                                               // something more while it was written
    CHECK(d.End(243000, 1) && !d.unsaved() && d.saved_ms == 243000);
    d.now = {3};                                               // the next look finds it
    CHECK(d.unsaved() && !d.due(421999) && d.due(422000));
    d.Begin(422000, d.now, kSaveTogether);
    CHECK(d.End(422100, 1));
    d.now = {4};
    CHECK(!d.due(481999) && d.due(482000));
}
// What is played from a spot never reaches a file, whatever is loaded in between, and the sessions stay as they are.
static void Spots() {
    Pc p("spots");
    p.Clear();
    p.Load(IdOf(7));
    const int a = p.Save(100);
    const kept::Id spot = p.last;                              // `save keep`: its number is that of a save of the session
    const u64 best = p.File(a).head.order;
    for (int i = 0; i < 2; ++i) {                              // the same one twice
        p.now.Spot(spot);
        CHECK(p.now.spot && !p.now.line && !p.now.base);
        p.Load(spot);                                          // "load the last save", and what the mod sees in the buffer after the load
        CHECK(p.now.spot && p.Save(500) == -1);
        const kept::Id later = p.last;
        CHECK(p.Save(600) == -1);
        p.Load(later);
        CHECK(p.now.spot && p.Save(700) == -1);
    }
    for (int i = 0; i < 30; ++i) p.Save(1);
    CHECK(p.Files() == 1 && p.File(a).head.order == best && p.File(a).head.play_s == 100 && !p.game.Find(spot));
    CHECK_EQ(kept::Newest(kept::List(p.saves, p.owner)), 0);
    p.PlayFile(a);                                             // his session again: it goes on in its file
    CHECK(!p.now.spot && p.Save(110) == a);
    p.now.Spot(spot);
    p.Load(IdOf(7));                                           // a save of the game's
    CHECK(!p.now.spot && p.now.line);
    p.now.Spot(spot);
    p.Load(IdOf(70));                                          // one nobody knows
    CHECK(!p.now.spot && p.now.line);
    p.now.Spot(spot);
    p.NewGame();
    CHECK(!p.now.spot && p.Save(1) >= 0);
    p.now.Spot(spot);
    p.now.Stored(p.last, {5, 6});                              // the save before was still on its way to its file
    CHECK(p.now.spot && !p.now.base && p.now.own[p.last].base == 6);
    p.Clear();
}
static void SpotMoments() {
    CHECK(!NotKept({true, false, true, true}));
    CHECK(NotKept({false, false, true, true}) && NotKept({true, true, true, true}) && NotKept({true, false, false, false}) && NotKept({true, false, true, false}));
    const Starting good{.host = true, .there = true};
    CHECK(!NotFrom(good));
    const auto no = [&](auto change) { Starting s = good; change(s); return NotFrom(s) != nullptr; };
    CHECK(no([](Starting& s) { s.host = false; }) && no([](Starting& s) { s.there = false; }) && no([](Starting& s) { s.making = true; }) && no([](Starting& s) { s.busy = true; }));
    CHECK(no([](Starting& s) { s.coming = true; }) && no([](Starting& s) { s.save_waits = true; }) && !no([](Starting& s) { s.save_waits = s.spot = true; }));
    CHECK(no([](Starting& s) { s.making = s.spot = true; }));
    CHECK(After("save keep C:\\a b\\my  spot.st2", 2) == "C:\\a b\\my  spot.st2" && After("  save \t from   D:/x y  ", 2) == "D:/x y");
    CHECK(After("save keep", 2).empty() && After("save keep  ", 2).empty() && After("", 2).empty() && After("a b", 0) == "a b");
}
// Another process writes one state after the other over the same file, and is ended in the middle of it, again and again.
static int WriteOn(const wchar_t* folder) {
    Pc p("killed");
    p.saves = folder;
    p.order = 0;
    const kept::File last = p.File(0);
    p.now.line = 1;
    p.now.base = last.is == Is::good ? last.head.order : 0;
    const std::string body(3u << 20, 'w');
    for (;;) p.Save(100, body.c_str());
}
static void Killed() {
    Pc p("killed");
    p.Clear();
    wchar_t exe[1024]{};
    GetModuleFileNameW(nullptr, exe, 1023);
    u64 before = 0;
    int halves = 0;
    for (int i = 0; i < 25; ++i) {
        std::wstring line = L"\"" + std::wstring(exe) + L"\" writer \"" + p.saves.native() + L"\"";
        STARTUPINFOW si{sizeof si};
        PROCESS_INFORMATION pi{};
        CHECK(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));
        Sleep(60 + 7 * i);
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        halves += std::filesystem::exists(kept::PathOf(p.saves, p.owner, 0, false).native() + L".tmp");
        const kept::File f = p.File(0);
        CHECK(f.is == Is::good || (f.is == Is::none && !before));
        CHECK(f.head.order >= before && p.Files() <= 1);
        before = f.head.order;
    }
    CHECK(before && halves);                                   // it was hit while it wrote
    p.Clear();
}
int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && !wcscmp(argv[1], L"writer")) return WriteOn(argv[2]);
    OwnLine(); ShortTries(); AcrossRuns(); TwoPcs(); Accounts(); Broken(); OldFiles(); WhichIsAhead(); LessPlayTime(); JournalText(); LoadedWhileWriting(); Killed(); Refused(); Moments(); Useless(); WhereSavesGo(); FlagsEnd(); Deltas(); GameOver(); Spots(); SpotMoments();
    std::printf("ok\n");
}
