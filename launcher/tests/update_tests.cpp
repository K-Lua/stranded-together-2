// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The updater, on folders made for the test and with a server on 127.0.0.1. Usage: launcher_update_tests <group> <folder of the programs>
#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include "../../native/core/crypto.hpp"
#include "../logic/launcher.hpp"
#include "../logic/report.hpp"

#pragma comment(lib, "user32")

using namespace st2;

namespace {
std::atomic<int> g_bad = 0, g_checks = 0;
#define CHECK(x) (++g_checks, (x) ? void() : (++g_bad, void(std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x))))

const std::string kOld = ST2_LAUNCHER_VERSION, kNew = "99.0.0", kSecret = "7QK2MX9RT4PB8WZ3HCNA";
const std::string kReadme = "stranded_together_2/README.txt", kLicense = "stranded_together_2/LICENSE.txt", kThird = "stranded_together_2/THIRD-PARTY.txt";
fs::path g_programs;

struct Temp {
    fs::path dir;
    Temp() {
        static std::atomic<int> n = 0;
        dir = fs::temp_directory_path() / (L"st2-update-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(n++));
        fs::create_directories(dir);
    }
    // Programs that have just ended are held for a moment.
    ~Temp() { std::error_code ec; for (int i = 0; i < 100; ++i) { fs::remove_all(dir, ec); if (!ec) return; Sleep(50); } std::printf("left behind: %s\n", PathText(dir).c_str()); }
};

std::string FromHex(std::string_view h) {
    std::string s;
    for (std::size_t i = 0; i + 1 < h.size(); i += 2) s += static_cast<char>(std::stoi(std::string(h.substr(i, 2)), nullptr, 16));
    return s;
}
std::string Hash(const std::string& data) {
    std::uint8_t d[kSha256Size];
    Sha256Digest(data.data(), data.size(), d);
    std::string s;
    char b[3];
    for (const std::uint8_t x : d) { snprintf(b, sizeof b, "%02x", x); s += b; }
    return s;
}
std::string Program(const wchar_t* name) { return ReadFile(g_programs / name).value(); }

using Files = std::vector<std::pair<std::string, std::string>>;
Files NewFiles() {
    static const Files files{{"StrandedTogether2.exe", Program(L"launcher_next_exe.exe")}, {"stranded_together_2/LICENSE.txt", "licence 99"}, {kReadme, "readme 99"}, {kThird, "third 99"}, {"winhttp.dll", Program(L"launcher_next_dll.exe")}};
    return files;
}

// ---------------------------------------------------------------- zip
void TestZip() {
    std::string out, text;
    for (int i = 0; i < 90; ++i) text += std::to_string(i * i) + (i % 3 ? " porter " : "\n");
    const std::string dynamic = FromHex(
    "4d52396e044108cc79c53e819be6411bdb5af9ff321b4c17193d823a87495ebf3f9fbff7e7e5cfd024f9cc1acf6449decf23eff21112e6e7257ae1c47d70ee853430354803cf73974c9d2c"
    "a108c0ee427e2e6be8bd894a4ac8ccbac0a54d859be317b899a9c123ac8ef98c7f813c51808b7692d872e58ecbd0c922571879405139711c5f791812e06f22b25257be8b6aeca4ce824a40"
    "a1c9425aec08735db62419af0a059c137593198a34875a1b17648532edc0a7753639a34f5f09b9c5fc278e4a3d91ad574e8b0df9c1e824261d0a5bc53aaa8c6998a2d687c662f25c0e8de0"
    "ef0445c6706641441e882b1eb5b5e497c156c5f8ac82f16a04f20f");
    CHECK(Inflate(dynamic, text.size(), out) && out == text);
    CHECK(!Inflate(dynamic, text.size() - 1, out));                                         // more than was said
    for (std::size_t n = 0; n < dynamic.size(); ++n) CHECK(!Inflate(std::string_view(dynamic).substr(0, n), 1 << 20, out));
    const std::string fixed = "Sam Sam Sam Sam Porter Bridges, Bridges, Bridges";
    CHECK(Inflate(FromHex("0b4ecc550846c201f94525a9450a4e459929e9a9c53a180c00"), 1000, out) && out == fixed);
    CHECK(Inflate(FromHex("010f00f0ff73746f726564206173206974206973"), 1000, out) && out == "stored as it is");
    CHECK(!Inflate(FromHex("010f00f1ff73746f726564206173206974206973"), 1000, out) && !Inflate(FromHex("07"), 1000, out) && !Inflate("", 10, out));
    // Whatever is in it: an answer, and never more than allowed.
    std::uint32_t seed = 7;
    for (int i = 0; i < 20000; ++i) {
        std::string junk = dynamic;
        for (int k = 0; k < 3; ++k) { seed = seed * 1103515245 + 12345; junk[(seed >> 8) % junk.size()] = static_cast<char>(seed >> 20); }
        Inflate(junk, 5000, out);
        if (out.size() > 5000) CHECK(!"too much");
    }

    ZipReader z;
    const std::string good = MakeZip({{"a.txt", "one"}, {"b/c.txt", "two"}});
    CHECK(z.Open(good).empty() && z.entries().size() == 2 && z.entries()[1].name == "b/c.txt" && z.Extract(z.entries()[1], out) && out == "two");
    const auto changed = [&](std::size_t at, char value, bool from_end = false) { std::string s = good; s[from_end ? s.size() - at : at] = value; return s; };
    CHECK(z.Open(changed(35, 'X')).empty() && !z.Extract(z.entries()[0], out));              // its data: the checksum says so
    // One deflated file, put together by hand.
    std::string packed = MakeZip({{"d.txt", std::string(dynamic.size(), 'x')}});
    packed.replace(35, dynamic.size(), dynamic);
    const auto put4 = [&](std::size_t at, std::uint32_t v) { for (int i = 0; i < 4; ++i) packed[at + static_cast<std::size_t>(i)] = static_cast<char>(v >> 8 * i); };
    const std::size_t directory = 35 + dynamic.size();
    packed[8] = packed[directory + 10] = 8;
    put4(directory + 16, Crc32(text));
    put4(directory + 24, static_cast<std::uint32_t>(text.size()));
    CHECK(z.Open(packed).empty() && z.Extract(z.entries()[0], out) && out == text);
    put4(directory + 24, static_cast<std::uint32_t>(text.size() - 1));
    CHECK(z.Open(packed).empty() && !z.Extract(z.entries()[0], out));
    for (const std::size_t cut : {std::size_t{1}, std::size_t{30}, good.size() - 1, good.size()}) CHECK(!z.Open(good.substr(0, good.size() - cut)).empty());
    for (const char* bad : {"../a", "a/../b", "/a", "C:/a", "C:a", "a\\b", "a//b", "a/", "a.", "a ", "nul", "x/COM1.txt", "a\n", "a*", ""}) CHECK(z.Open(MakeZip({{bad, "x"}})) == "unsafe name");
    CHECK(z.Open(MakeZip({{"a.txt", "1"}, {"A.TXT", "2"}})) == "a name twice");
    CHECK(z.Open(changed(good.find("PK\1\2") + 8, 1)) == "encrypted" && z.Open(changed(good.find("PK\1\2") + 10, 12)) == "unknown packing");
    CHECK(z.Open(changed(good.find("PK\1\2") + 27, 0x7F)) == "too big");                      // it says 2 GB
    CHECK(z.Open(changed(3, '\xFF', true)) == "damaged directory" && !z.Open(changed(6, '\x7F', true)).empty());
    Files many;
    for (int i = 0; i < 33; ++i) many.emplace_back("f" + std::to_string(i), "");
    CHECK(z.Open(MakeZip(many)) == "too many files");
    for (int i = 0; i < 20000; ++i) {
        std::string junk = good;
        for (int k = 0; k < 2; ++k) { seed = seed * 1103515245 + 12345; junk[(seed >> 8) % junk.size()] = static_cast<char>(seed >> 20); }
        if (z.Open(junk).empty()) for (const ZipEntry& e : z.entries()) z.Extract(e, out);
    }

    // What has to be in a zip of ours.
    const auto check = [&](Files f) { CHECK(z.Open(MakeZip(f)).empty()); return CheckContents(z); };
    CHECK(check(NewFiles()).empty());
    for (const char* extra : {"DS2.exe", "launcher.ini", "stranded_together_2/st2.ini", "stranded_together_2/saves/x.txt", "steam_api64.dll", "README.txt", "strandedtogether2.dll", "stranded_together_2/.txt"}) {
        Files f = NewFiles();
        f.emplace_back(extra, "x");
        CHECK(!check(f).empty());
    }
    Files f = NewFiles();
    f.pop_back();
    CHECK(check(f) == "no winhttp.dll");
    f = NewFiles();
    f.erase(f.begin());
    CHECK(check(f) == "no launcher");
    CHECK(Program64(Program(L"launcher_next_exe.exe")) && !Program64("MZ") && !Program64(std::string(100, 'x')) && !Program64("MZ" + std::string(58, 'x') + "\xFF\xFF\xFF\x7F"));
}

// ---------------------------------------------------------------- the list of releases
std::string FeedAsset(const std::string& version, std::uint64_t size, const std::string& sha, const Source& from) {
    return R"({"name":"StrandedTogether2-)" + version + R"(.zip","size":)" + std::to_string(size) + R"(,"state":"uploaded","digest":"sha256:)" + sha + R"(","browser_download_url":")" + ZipAddress(from, version) + "\"}";
}
std::string FeedRelease(const std::string& tag, const std::string& assets, const std::string& flags = R"("draft":false,"prerelease":false)") {
    return R"({"url":"x","tag_name":")" + tag + "\"," + flags + R"(,"assets":[)" + assets + R"(],"body":"text \"v9.9.9\""})";
}
void TestFeed() {
    const Source hub = GitHub();
    const std::string sha(64, 'a');
    const auto one = [&](const std::string& release) { const auto f = ReadFeed("[" + release + "]", hub); CHECK(f.has_value()); return f ? f->all.size() + (f->usable ? 0 : 100) : 1000; };
    const auto asset = [&](const std::string& v) { return FeedAsset(v, 1759674, sha, hub); };
    // As GitHub answered on 2026-12-26, without its texts.
    CHECK(asset("0.2.1").find("https://github.com/TrollTaylor/stranded-together-2/releases/download/v0.2.1/StrandedTogether2-0.2.1.zip") != std::string::npos);
    CHECK(one(FeedRelease("v0.2.1", asset("0.2.1"))) == 1);
    CHECK(one(FeedRelease("v0.2.1", asset("0.2.1") + R"(,{"name":"notes.txt"})")) == 1);
    // None of these is one we could take: then the list is not "nothing newer" but of no use.
    const auto replaced = [&](const char* what, const std::string& with) { std::string a = asset("0.2.1"); a.replace(a.find(what), strlen(what), with); return FeedRelease("v0.2.1", a); };
    for (const char* flags : {R"("draft":true,"prerelease":false)", R"("draft":false,"prerelease":true)", R"("prerelease":false)", R"("draft":false)", R"("draft":"false","prerelease":false)", R"("draft":0,"prerelease":0)"})
        CHECK(one(FeedRelease("v0.2.1", asset("0.2.1"), flags)) == 100);
    for (const char* tag : {"0.2.1", "v0.2", "v0.02.1", "v0.2.1-rc1", "v0.2.1.0", "v+0.2.1", "v0.2.123456", "v", ""}) CHECK(one(FeedRelease(tag, asset("0.2.1"))) == 100);
    CHECK(one(FeedRelease("v0.2.2", asset("0.2.1"))) == 100);
    CHECK(one(FeedRelease("v0.2.1", asset("0.2.1") + "," + asset("0.2.1"))) == 100 && one(FeedRelease("v0.2.1", "")) == 100);
    CHECK(one(replaced("TrollTaylor", "Somebody")) == 100 && one(replaced("stranded-together-2/", "renamed/")) == 100 && one(replaced("https:", "http:")) == 100 && one(replaced(".zip\"}", ".zip?x\"}")) == 100);
    CHECK(one(replaced("uploaded", "new")) == 100 && one(replaced("sha256:aa", "sha256:a")) == 100 && one(replaced("sha256:aa", "sha256:aG")) == 100 && one(replaced("\"sha256:" , "null,\"x\":\"")) == 100);
    CHECK(one(replaced("1759674", "\"1759674\"")) == 100 && one(replaced("1759674", "0")) == 100 && one(replaced("1759674", "99999999")) == 100 && one(replaced("1759674", "-5")) == 100);
    // A newer one that we cannot take is not kept secret, and the older good one is there all the same.
    const auto mixed = ReadFeed("[" + FeedRelease("v0.4.0", "") + "," + FeedRelease("v0.3.9", replaced("uploaded", "new")) + "," + FeedRelease("v0.2.1", asset("0.2.1")) + "," + FeedRelease("v0.5.0", asset("0.5.0"), R"("draft":true,"prerelease":false)") + "]", hub);
    CHECK(mixed && mixed->usable && mixed->all.size() == 1 && mixed->refused == "0.4.0");
    CHECK(ReadFeed("[]", hub)->usable && ReadFeed("[1,null,\"x\"]", hub)->all.empty());
    for (const char* bad : {"", "{}", "{\"message\":\"API rate limit exceeded\"}", "<html>", "[", "null"}) CHECK(!ReadFeed(bad, hub));

    CHECK(ValidVersion("0.2.1") && ValidVersion("10.20.30") && !ValidVersion("1.2") && !ValidVersion("1.2.3.4") && !ValidVersion("1..2") && !ValidVersion("1.2.") && !ValidVersion("-1.2.3") && !ValidVersion("01.2.3") && !ValidVersion("a.b.c"));
    const std::vector<Release> all{{"0.2.1", sha, 1}, {"0.10.0", sha, 1}, {"0.9.0", sha, 1}, {"0.2.0", sha, 1}};
    const auto pick = [&](const char* own, const char* wanted) { const Release* r = Pick(all, own, wanted); return r ? r->version : "-"; };
    CHECK(pick("0.2.0", "") == "0.10.0" && pick("0.9.0", "") == "0.10.0" && pick("0.10.0", "") == "-" && pick("1.0.0", "") == "-");
    CHECK(pick("0.2.0", "0.9.0") == "0.9.0" && pick("0.2.1", "0.2.1") == "-" && pick("0.2.1", "0.2.0") == "-" && pick("0.2.0", "0.3.0") == "-" && pick("0.2.0", "../x") == "-");
    CHECK(PageAddress("0.3.0") == "https://github.com/TrollTaylor/stranded-together-2/releases/tag/v0.3.0" && PageAddress("") == kReleases);
    CHECK(Decide(false, "a", "b", "a") == Rest::none && Decide(true, "a", "b", "b") == Rest::finish && Decide(true, "a", "b", "a") == Rest::undo && Decide(true, "a", "b", "c") == Rest::foreign);
}

// ---------------------------------------------------------------- the files
struct Stopped {};                                                  // the program ends here: nothing after it happens

struct Place {
    Temp t;
    fs::path game = t.dir / L"Spiele \u00f6\u5cf6" / L"ga me", instance = game / L"stranded_together_2", update = instance / L"update";
    Files old{{"StrandedTogether2.exe", "the old launcher"}, {kLicense, "licence"}, {kReadme, "readme"}, {"winhttp.dll", Program(L"launcher_fake_game.exe")}};
    const Files mine{{"DS2.exe", "x"}, {"stranded_together_2/launcher.ini", "[launcher]\nname=Sam\n"}, {"stranded_together_2/st2.ini", "[session]\n"}, {"stranded_together_2/saves/session0.st2", "a world"}, {"stranded_together_2/backups/a/autosave1.dat", "save"}, {"stranded_together_2/notes.txt", "mine"}};

    Place() { Put(old); Put(mine); }
    void Put(const Files& files) const { for (const auto& [name, data] : files) { fs::create_directories((game / Wide(name)).parent_path()); if (!WriteFile(game / Wide(name), data)) CHECK(!"cannot write"); } }
    bool Is(const Files& files) const { return std::ranges::all_of(files, [&](const auto& f) { return ReadFile(game / Wide(f.first)) == f.second; }); }
    // All files of one version, those of the player untouched, and nothing left over.
    bool IsOld() const { return Is(old) && Is(mine) && !fs::exists(game / Wide(kThird)); }
    bool IsNew() const { return Is(NewFiles()) && Is(mine); }
    bool Clean() const { return !fs::exists(update); }
};
ZipReader NewZip(const Files& files = NewFiles()) { ZipReader z; CHECK(z.Open(MakeZip(files)).empty()); return z; }
const AskGame kNoGame = [] { return GameCheck::closed; };

// Steps of the disk are counted; at `stop` the program is gone, at `fail` one does not work.
struct Steps {
    int stop = -1, fail = -1, n = 0;
    std::vector<std::string> seen;
    std::function<bool(const std::string&)> Hook() {
        return [this](const std::string& what) {
            seen.push_back(what);
            if (n == stop) throw Stopped();
            return n++ != fail;
        };
    }
};

// What the player's next start does, stopped as well at `stop`. Without a launcher he takes the old one from update\old, as README says.
bool NextStart(const Place& p, int stop, bool copies) {
    const fs::path exe = p.game / L"StrandedTogether2.exe", kept = p.update / L"old" / L"StrandedTogether2.exe";
    if (!fs::exists(exe)) {
        if (!fs::exists(kept)) { CHECK(!"no launcher at all"); return false; }
        if (copies) fs::copy_file(kept, exe);
        else fs::rename(kept, exe);
    }
    const std::string version = ReadFile(exe) == NewFiles()[0].second ? kNew : kOld;
    Steps steps{stop};
    try {
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 0;
        f.before = steps.Hook();
        const Recovered r = f.Recover(version);
        CHECK(r != Recovered::stuck && r != Recovered::foreign);
        // From here on he plays: the files have to fit together.
        CHECK(version == kNew ? p.IsNew() : p.IsOld());
        CHECK(f.CleanUp(version));
    } catch (const Stopped&) { return false; }
    CHECK(p.Clean() && (version == kNew ? p.IsNew() : p.IsOld()));
    return true;
}

// Stops everywhere: while laying ready, while moving, while undoing (`fail` made that necessary), and in the starts after it.
void StopAnywhere(int fail, std::atomic<int>& runs) {
    const ZipReader zip = NewZip();
    for (int stop = std::max(fail, 0);; ++stop) {                      // what comes before `fail` was stopped already
        bool ended = false;
        for (int again = 0; ; ++again) {
            Place p;
            Steps steps{stop, fail};
            {
                UpdateFolder f(p.game, p.instance);
                f.patience_ms = 0;
                f.before = steps.Hook();
                try {
                    CHECK(f.Lock(0));
                    if (f.Stage(zip, kOld, kNew).empty()) f.Swap(kNoGame);
                    ended = true;
                } catch (const Stopped&) {}
            }
            ++runs;
            const bool twice = !NextStart(p, again, again % 2);
            if (twice) CHECK(NextStart(p, -1, again % 2 == 0));
            if (!twice) break;                                          // that start had fewer steps
        }
        if (ended) return;
    }
}

void TestFiles() {
    const ZipReader zip = NewZip();
    std::vector<std::string> steps;
    {
        Place p;
        Steps all;
        UpdateFolder f(p.game, p.instance);
        f.before = all.Hook();
        CHECK(f.Lock(0));
        CHECK(f.Stage(zip, kOld, kNew).empty() && p.IsOld());
        CHECK(!fs::exists(p.update / L"journal.ini") && FilesIn(p.update / L"new").size() == 5);
        CHECK(f.Swap(kNoGame).empty() && p.IsNew() && f.moved());
        steps = all.seen;
        CHECK(steps.back() == "move to ga me StrandedTogether2.exe" && steps[steps.size() - 3] == "move to ga me winhttp.dll");       // the launcher last
        CHECK(ReadFile(p.update / L"old" / L"StrandedTogether2.exe") == p.old[0].second);
        CHECK(f.Undo() && p.IsOld() && !f.stuck());                                         // the new one gave no sign
        CHECK(f.CleanUp(kOld));
        f.Unlock();
        CHECK(p.Clean());
    }
    // Every step that does not work, and every stop on the way there and back.
    std::atomic<int> runs = 0;
    std::vector<std::thread> threads;
    std::atomic<int> next = -1;
    for (int i = 0; i < 6; ++i) threads.emplace_back([&] { for (int fail; (fail = next++) < static_cast<int>(steps.size());) if (fail < 0 || fail > 5) StopAnywhere(fail, runs); });
    for (std::thread& t : threads) t.join();
    std::printf("%d steps, stopped %d times\n", static_cast<int>(steps.size()), runs.load());
    for (std::size_t i = 0; i < steps.size(); ++i) {
        Place p;
        Steps s{-1, static_cast<int>(i)};
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 0;
        f.before = s.Hook();
        CHECK(f.Lock(0));
        std::string why = f.Stage(zip, kOld, kNew);
        if (why.empty()) why = f.Swap(kNoGame);
        CHECK(!why.empty() && !f.stuck() && p.IsOld() && !f.file.empty() && (i < 7 || why.find(f.file) != std::string::npos));
        CHECK(f.CleanUp(kOld));
    }

    // Putting back does not work either: everything stays until it does, at the next start.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 0;
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty());
        bool held = true;
        const auto before = [&](const std::string& what) { return !held || what != "move to new winhttp.dll"; };
        f.before = before;
        CHECK(!f.Undo() && f.stuck() && f.file == "winhttp.dll" && !f.CleanUp(kOld));
        CHECK(fs::exists(p.update / L"journal.ini") && fs::exists(p.update / L"old" / L"winhttp.dll"));
        CHECK(f.Stage(zip, kOld, kNew).find("winhttp.dll of an earlier update") == 0);        // and no new update before that
        f.Unlock();
        UpdateFolder later(p.game, p.instance);
        later.patience_ms = 0;
        later.before = before;
        CHECK(later.Recover(kOld) == Recovered::stuck);
        held = false;
        CHECK(later.Recover(kOld) == Recovered::undone && p.IsOld() && later.CleanUp(kOld) && p.Clean());
    }
    // The launcher itself does not go back. Somebody holds the new one: it stays, whole, until he lets go.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 0;
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty());
        const HANDLE h = CreateFileW((p.game / L"StrandedTogether2.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(!f.Undo() && f.stuck() && f.file == "StrandedTogether2.exe" && p.IsNew() && !f.CleanUp(kOld));
        CloseHandle(h);
        CHECK(f.Undo() && p.IsOld() && f.CleanUp(kOld));
    }
    // Somebody holds the old one, but it can be read: a copy takes its place, so there is always one that works.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 0;
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty());
        const HANDLE h = CreateFileW((p.update / L"old" / L"StrandedTogether2.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(f.Undo() && !f.stuck() && p.IsOld() && !f.CleanUp(kOld));
        CloseHandle(h);
        CHECK(f.CleanUp(kOld) && p.IsOld());
        f.Unlock();
        CHECK(p.Clean());
    }
    // The player has copied the old one back over the new one, as the text says, and started it: it stays where it is.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 0;
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty());
        fs::copy_file(p.update / L"old" / L"StrandedTogether2.exe", p.game / L"StrandedTogether2.exe", fs::copy_options::overwrite_existing);
        CHECK(f.Recover(kOld) == Recovered::undone && p.IsOld() && !fs::exists(p.update / L"new" / L"StrandedTogether2.exe"));
        CHECK(f.CleanUp(kOld) && p.IsOld());
    }
    // A file in old\ that stays held after a good update does not leave a journal: it would tell the version before to undo.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 0;
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty());
        const HANDLE h = CreateFileW((p.update / L"old" / L"winhttp.dll").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(f.Recover(kNew) == Recovered::finished && !f.CleanUp(kNew));
        CHECK(!fs::exists(p.update / L"journal.ini") && f.Recover(kNew) == Recovered::nothing);
        p.Put(p.old);                                                                       // back by hand
        CHECK(f.Recover(kOld) == Recovered::nothing);
        CloseHandle(h);
        CHECK(f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty() && p.IsNew());
    }
    // The dll is taken by a scanner after the move. And what is held only for a moment is waited for.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty());
        const HANDLE h = CreateFileW((p.game / L"winhttp.dll").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        std::thread lets_go([&] { Sleep(300); CloseHandle(h); });
        CHECK(f.Swap(kNoGame).empty() && p.IsNew());
        lets_go.join();
        fs::remove(p.game / L"winhttp.dll");
        CHECK(f.Undo() && p.IsOld());
    }
    // Held for good: the file is named, and all is as before. Read-only files are no obstacle.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 200;
        const HANDLE h = CreateFileW((p.game / Wide(kReadme)).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty());
        CHECK(f.Swap(kNoGame).find("README.txt could not be replaced. Windows says") == 0 && p.IsOld());
        CloseHandle(h);
        for (const auto& [name, data] : p.old) SetFileAttributesW((p.game / Wide(name)).c_str(), FILE_ATTRIBUTE_READONLY);
        CHECK(f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty() && p.IsNew() && f.CleanUp(kNew));
    }
    // What an earlier update left and cannot be deleted: no new one, so that undoing never brings that back.
    {
        Place p;
        fs::create_directories(p.update / L"old");
        CHECK(WriteFile(p.update / L"old" / L"winhttp.dll", "from an earlier version"));
        UpdateFolder f(p.game, p.instance);
        f.patience_ms = 0;
        CHECK(f.Lock(0));
        const HANDLE h = CreateFileW((p.update / L"old" / L"winhttp.dll").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(f.Stage(zip, kOld, kNew).find("cannot be deleted") != std::string::npos);
        CloseHandle(h);
        CHECK(WriteFile(p.update / L"old" / L"somebody's.dat", "?"));
        CHECK(!f.Stage(zip, kOld, kNew).empty() && fs::exists(p.update / L"old" / L"somebody's.dat"));     // not ours, so not deleted
        fs::remove(p.update / L"old" / L"somebody's.dat");
        CHECK(f.Stage(zip, kOld, kNew).empty());
        CHECK(!fs::exists(p.update / L"old" / L"winhttp.dll"));
    }
    // The game: at the first look, before the dll, before the launcher; and when Windows does not say.
    for (int at = 0; at < 3; ++at) for (const GameCheck answer : {GameCheck::runs, GameCheck::unknown}) {
        Place p;
        UpdateFolder f(p.game, p.instance);
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty());
        int n = 0;
        const std::string why = f.Swap([&] { return n++ == at ? answer : GameCheck::closed; });
        CHECK((why == "Close the game first.") == (answer == GameCheck::runs) && !why.empty() && p.IsOld() && f.moved() == (at > 0));
    }
    // The dll that is there: none is fine, somebody else's or one that cannot be read is not.
    {
        Place p;
        fs::remove(p.game / L"winhttp.dll");
        UpdateFolder f(p.game, p.instance);
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty() && p.IsNew());
        CHECK(f.Undo() && !fs::exists(p.game / L"winhttp.dll"));
        CHECK(WriteFile(p.game / L"winhttp.dll", "another mod's"));
        CHECK(f.Stage(zip, kOld, kNew).find("another mod's") != std::string::npos);
        const HANDLE h = CreateFileW((p.game / L"winhttp.dll").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        CHECK(f.Stage(zip, kOld, kNew).find("cannot be opened") != std::string::npos);
        CloseHandle(h);
    }
    // A zip with the right names and the wrong programs.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        CHECK(f.Lock(0));
        Files files = NewFiles();
        std::swap(files[0].second, files[4].second);
        CHECK(f.Stage(NewZip(files), kOld, kNew).find("is not that of version") != std::string::npos);
        CHECK(f.Stage(zip, kOld, "98.0.0").find("is not that of version") != std::string::npos);
        files = NewFiles();
        files[4].second = "MZ no program";
        CHECK(f.Stage(NewZip(files), kOld, kNew).find("winhttp.dll in the download") == 0 && p.IsOld());
    }
    // A third version was extracted by hand in between: no program is touched. A damaged journal is left alone.
    {
        Place p;
        UpdateFolder f(p.game, p.instance);
        CHECK(f.Lock(0) && f.Stage(zip, kOld, kNew).empty() && f.Swap(kNoGame).empty());
        CHECK(f.Recover("50.0.0") == Recovered::foreign && p.IsNew() && f.CleanUp("50.0.0"));
        // Names in a journal that are not ours are not followed.
        fs::create_directories(p.update / L"old");
        CHECK(WriteFile(p.update / L"old" / L"DS2.exe", "bad") && WriteFile(p.update / L"journal.ini", "[update]\nfrom=" + kOld + "\nto=" + kNew + "\nfiles=DS2.exe|..\\x.txt\nadded=stranded_together_2/notes.txt\n"));
        CHECK(f.Recover(kOld) == Recovered::undone && p.Is(p.mine));
    }
    // Another Windows user is at it.
    {
        Place p;
        UpdateFolder first(p.game, p.instance), second(p.game, p.instance);
        CHECK(first.Lock(0) && !second.Lock(100));
        first.Unlock();
        CHECK(second.Lock(0));
        // Who waits gets it, though the one before takes the folder away.
        std::thread done([&] { Sleep(200); second.Unlock(); });
        CHECK(first.Lock(3000) && fs::exists(p.update));
        done.join();
    }
    CHECK(UpdateFolder(fs::path(L"C:\\no such folder"), fs::path(L"C:\\no such folder\\x")).Recover(kOld) == Recovered::nothing);
}

// ---------------------------------------------------------------- the server
struct Answer { std::string status = "200 OK", body, headers; int say = -1; bool silent = false; };      // say: another length than it has
class Server {
public:
    std::map<std::string, Answer> pages;            // all others: 404
    int port = 0;

    Server() {
        WSADATA w;
        WSAStartup(MAKEWORD(2, 2), &w);
        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int n = sizeof a;
        CHECK(!bind(listener_, reinterpret_cast<sockaddr*>(&a), n) && !listen(listener_, 8) && !getsockname(listener_, reinterpret_cast<sockaddr*>(&a), &n));
        port = ntohs(a.sin_port);
        thread_ = std::thread([this] { Run(); });
    }
    ~Server() {
        over_ = true;
        closesocket(listener_);
        thread_.join();
        for (std::thread& t : each_) t.join();
    }
    std::string At(const std::string& path) const { return "http://127.0.0.1:" + std::to_string(port) + path; }
    std::vector<std::string> Seen() { const std::lock_guard l(m_); return seen_; }

private:
    void Run() { for (SOCKET c; (c = accept(listener_, nullptr, nullptr)) != INVALID_SOCKET;) each_.emplace_back([this, c] { One(c); }); }
    void One(SOCKET c) {
        std::string request;
        char piece[2048];
        for (int n; request.find("\r\n\r\n") == request.npos && (n = recv(c, piece, sizeof piece, 0)) > 0;) request.append(piece, static_cast<std::size_t>(n));
        const std::string path = request.substr(4, request.find(' ', 4) - 4);
        { const std::lock_guard l(m_); seen_.push_back(request); }
        const auto at = pages.find(path);
        const Answer a = at == pages.end() ? Answer{"404 Not Found", "no"} : at->second;
        while (a.silent && !over_) Sleep(20);
        const std::string all = "HTTP/1.1 " + a.status + "\r\n" + a.headers + "Set-Cookie: a=b\r\nContent-Length: " + std::to_string(a.say < 0 ? static_cast<int>(a.body.size()) : a.say) + "\r\nConnection: close\r\n\r\n" + a.body;
        for (std::size_t from = 0; from < all.size();) {
            const int n = send(c, all.data() + from, static_cast<int>(all.size() - from), 0);
            if (n <= 0) break;
            from += static_cast<std::size_t>(n);
        }
        shutdown(c, SD_SEND);
        while (recv(c, piece, sizeof piece, 0) > 0) {}
        closesocket(c);
    }
    SOCKET listener_;
    std::thread thread_;
    std::vector<std::thread> each_;
    std::mutex m_;
    std::vector<std::string> seen_;
    std::atomic<bool> over_ = false;
};

bool FromSystem() {
    wchar_t system[MAX_PATH], loaded[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    const fs::path mine = HttpModule();
    const HMODULE m = GetModuleHandleW(L"winhttp.dll");
    return !mine.empty() && fs::equivalent(mine, fs::path(system) / L"winhttp.dll") && m && GetModuleFileNameW(m, loaded, MAX_PATH) && fs::equivalent(loaded, mine);
}

void TestHttp() {
    Server server;
    std::string big(300000, '\0'), body;
    for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<char>(i * 31 + 7);
    server.pages["/list?a=1"] = {.body = "[]"};
    server.pages["/big"] = {.body = big};
    server.pages["/moved"] = {.status = "302 Found", .headers = "Location: " + server.At("/big") + "\r\n"};
    server.pages["/cut"] = {.body = "half", .say = 10};
    server.pages["/403"] = {.status = "403 Forbidden"};
    server.pages["/429"] = {.status = "429 Too Many Requests"};
    server.pages["/500"] = {.status = "500 Oops"};
    server.pages["/silent"] = {.silent = true};
    const auto http = SystemHttp();
    Progress p;
    const auto get = [&](const std::string& path, std::uint64_t max = 1 << 20) { return http->Get(server.At(path), max, body, p).what; };
    CHECK(get("/list?a=1") == NetError::none && body == "[]");
    CHECK(get("/big") == NetError::none && body == big && p.bytes == big.size());
    CHECK(get("/moved") == NetError::none && body == big);
    CHECK(get("/big", big.size()) == NetError::none && get("/big", big.size() - 1) == NetError::too_big);
    CHECK(get("/cut") == NetError::offline && get("/none") == NetError::not_found && get("/403") == NetError::limited && get("/429") == NetError::limited && get("/500") == NetError::server);
    CHECK(http->Get("http://127.0.0.1:1/x", 10, body, p).what == NetError::offline);
    CHECK(http->Get("http://example.invalid/x", 10, body, p).what == NetError::system && http->Get("no address", 10, body, p).what == NetError::system);     // only https goes out
    p.cancel = true;
    CHECK(get("/big") == NetError::cancelled);
    for (const std::string& r : server.Seen()) CHECK(r.find("User-Agent: StrandedTogether2\r\n") != r.npos && r.find("ookie") == r.npos && r.find("Accept-Language") == r.npos && r.find(kOld) == r.npos);
    // A server that never answers does not hold up the end.
    {
        const ULONGLONG t0 = GetTickCount64();
        {
            Temp t;
            Updater u(SystemHttp(), {server.At("/silent"), server.At("/")}, kOld, t.dir);
            u.Look();
            Sleep(200);
            CHECK(u.View().step == UpdateStep::looking);
        }
        CHECK(GetTickCount64() - t0 < 1000);
    }
    CHECK(FromSystem());
    // With the mod's file beside the program and in the current folder, as for a player.
    Temp t;
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    fs::copy_file(self, t.dir / L"beside.exe");
    fs::copy_file(g_programs / L"launcher_fake_game.exe", t.dir / L"winhttp.dll");
    void* child = nullptr;
    CHECK(StartProgram(t.dir / L"beside.exe", L"module x", {}, &child) != 0);
    DWORD code = 99;
    WaitForSingleObject(child, 20000);
    GetExitCodeProcess(child, &code);
    CloseHandle(child);
    CHECK(code == 0);
}

// ---------------------------------------------------------------- the whole way, with a network that is made up
struct FakeHttp final : Http {
    std::map<std::string, std::pair<NetResult, std::string>> answers;
    std::atomic<int> asked = 0;
    std::atomic<bool> wait = false;
    std::function<void(const std::string&)> then;
    std::mutex m;
    NetResult Get(const std::string& url, std::uint64_t max, std::string& body, Progress& p) override {
        ++asked;
        while (wait && !p.cancel) Sleep(5);
        if (p.cancel) return {NetError::cancelled};
        const std::lock_guard l(m);
        const auto at = answers.find(url);
        const auto r = at == answers.end() ? std::pair{NetResult{NetError::not_found, 404}, std::string()} : at->second;
        body = r.second;
        p.bytes = body.size();
        if (then) then(url);
        return body.size() > max ? NetResult{NetError::too_big} : r.first;
    }
};

struct Way {
    Place p;
    Source from{"feed", "zips/"};
    std::shared_ptr<FakeHttp> http = std::make_shared<FakeHttp>();
    std::string zip = MakeZip(NewFiles());
    std::unique_ptr<Launcher> l;
    std::string Feed(const std::string& data) const { return "[" + FeedRelease("v" + kNew, FeedAsset(kNew, data.size(), Hash(data), from)) + "," + FeedRelease("v98.0.0", FeedAsset("98.0.0", 5, Hash("x"), from)) + "]"; }
    explicit Way(const char* settings = "update_check=1\n") {
        p.Put({{"stranded_together_2/launcher.ini", std::string("[launcher]\n") + settings + "name=Sam\nhost_secret=" + kSecret + "\n"}});
        http->answers["feed"] = {{}, Feed(zip)};
        http->answers[ZipAddress(from, kNew)] = {{}, zip};
        Again();
    }
    void Again() {
        l = std::make_unique<Launcher>(Folders{p.game, p.instance, p.t.dir / L"docs", p.t.dir / L"old"}, kOld, http, from);
        l->ask_game = kNoGame;
        l->sign_ms = 20000;
        l->LookAround();
    }
    // Rounds of the window until it is not at `now` any more.
    void Until(std::function<bool(const UpdateView&)> done, bool free = true) {
        for (int i = 0; i < 2000 && (l->ReadUpdate(free), !done(l->s.update)); ++i) Sleep(5);
        CHECK(done(l->s.update));
        if (!done(l->s.update)) std::printf("  step %d, error %s\n%s", static_cast<int>(l->s.update.step), l->s.update.error.c_str(), ReadFile(p.instance / L"update.log").value_or("").c_str());
    }
    void Idle() { Until([](const UpdateView& v) { return v.step == UpdateStep::idle; }); }
    void Look() { l->LookForUpdate(); Idle(); }
};

void TestWork() {
    SetEnvironmentVariableW(L"ST2_SUCCESSOR", L"sign");
    // Off: nothing is asked. On: once, at the start.
    {
        Way w("update_check=0\n");
        w.l->Begin(Recovered::nothing);
        Sleep(100);
        CHECK(w.http->asked == 0 && !w.l->s.set.update_check);
        w.l->LookForUpdate("98.0.0");                                                       // a press is another matter
        w.Idle();
        CHECK(w.http->asked == 1 && w.l->s.update.looked && w.l->s.update.wanted == "98.0.0" && Pick(w.l->s.update.all, kOld)->version == kNew);
    }
    Temp nowhere;
    {
        const auto http = std::make_shared<FakeHttp>();
        Launcher lost({nowhere.dir, nowhere.dir / L"stranded_together_2", nowhere.dir, nowhere.dir}, kOld, http, {"feed", "zips/"});
        lost.Begin(Recovered::nothing);
        lost.LookForUpdate();
        CHECK(http->asked == 0 && fs::is_empty(nowhere.dir));                               // not in the game's folder: nothing at all
    }
    // It goes through. Settings that were not saved yet are, and the game cannot be started from the press on.
    {
        Way w("");
        CHECK(w.l->s.set.update_check);
        w.l->Begin(Recovered::nothing);
        w.Idle();
        CHECK(w.http->asked == 1 && w.l->s.update.error.empty());
        w.l->s.set.name = "Porter";
        w.http->wait = true;
        w.l->Update(kNew);
        CHECK(w.l->s.Updating() && !w.l->s.Installing());
        const auto notices = Notices(w.l->s);
        std::string why;
        CHECK(notices.size() == 1 && notices[0].blocks && notices[0].fix == Fix::update && !w.l->Start(Role::host, {}, why) && !w.l->StartTest(why));
        w.http->wait = false;
        w.Until([](const UpdateView& v) { return v.step == UpdateStep::ready; }, false);     // a dialog is open
        Sleep(50);
        w.l->ReadUpdate(false);
        CHECK(w.l->s.update.step == UpdateStep::ready && w.p.Is(w.p.old));
        const ModFile dll = w.l->s.mod.what;
        w.Until([](const UpdateView& v) { return v.step == UpdateStep::installing || v.step == UpdateStep::restart; });
        CHECK(LoadSettings(w.p.instance / L"launcher.ini").name == "Porter");
        w.Until([](const UpdateView& v) { return v.step == UpdateStep::restart; });
        w.l->LookAround();
        CHECK(w.l->s.mod.what == dll);                                                      // not looked at while it moves
        CHECK(w.p.Is(NewFiles()) && UpdateFolder(w.p.game, w.p.instance).Lock(0));          // the lock is free for the new one
        const std::string log = ReadFile(w.p.instance / L"update.log").value_or("");
        CHECK(log.find("swap done, start ") != log.npos && log.find(" ms, wait ") != log.npos && log.find(PathText(w.p.t.dir)) == log.npos);
        CHECK(UpdateFolder(w.p.game, w.p.instance).Recover(kNew) == Recovered::finished);
        Launcher next({w.p.game, w.p.instance, w.p.t.dir / L"docs", w.p.t.dir / L"old"}, kNew, w.http, w.from);
        next.Begin(Recovered::finished);
        CHECK(next.s.update.updated_to == kNew);
        for (int i = 0; i < 200 && fs::exists(w.p.update); ++i) Sleep(20);
        CHECK(w.p.Clean());
        next.ReadUpdate(true);
        next.SeenUpdate();
        next.ReadUpdate(true);
        CHECK(next.s.update.updated_to.empty());
    }
    // An update that was stopped goes back at the next start. It says so only when the dll is that of this version.
    for (const bool gone : {false, true}) {
        Way w("update_check=0\n");
        {
            UpdateFolder f(w.p.game, w.p.instance);
            CHECK(f.Lock(0) && f.Stage(NewZip(), kOld, kNew).empty() && f.Swap(kNoGame).empty());
            if (gone) fs::remove(w.p.update / L"old" / L"winhttp.dll");
            CHECK(f.Recover(kOld) == Recovered::undone);
        }
        w.l->LookAround();
        w.l->Begin(Recovered::undone);
        const std::string& said = w.l->s.update.error;
        CHECK((said.find("Your version was put back.") == std::string::npos) == gone && (said.find("Extract the zip of version " + kOld) != std::string::npos) == gone);
    }
    // The new one ends at once, or hangs: all is as before, and the reason is there.
    for (const wchar_t* how : {L"", L"hang"}) {
        SetEnvironmentVariableW(L"ST2_SUCCESSOR", how);
        Way w;
        if (*how) w.l->sign_ms = 500;
        w.Look();
        w.l->Update(kNew);
        w.Idle();
        CHECK(w.p.Is(w.p.old) && w.l->s.update.error == std::string(*how ? "The new version did not answer." : "The new version ended at once.") + " Your version was put back.");
        CHECK(w.p.Clean());
        CHECK(ReadFile(w.p.instance / L"update.log").value_or("").find(*how ? "no sign" : "ended with 7") != std::string::npos);
        std::string why;
        CHECK(Notices(w.l->s).empty() || Notices(w.l->s)[0].fix != Fix::update);
    }
    SetEnvironmentVariableW(L"ST2_SUCCESSOR", L"sign");
    // What does not get as far as moving a file.
    const auto refused = [](Way& w, const char* why) {
        w.Look();
        w.l->Update(kNew);
        w.Idle();
        CHECK(w.l->s.update.error.find(why) != std::string::npos && w.l->s.update.error.ends_with("Nothing was changed.") && w.p.Is(w.p.old));
        if (w.l->s.update.error.find(why) == std::string::npos) std::printf("  it said: %s\n", w.l->s.update.error.c_str());
    };
    { Way w; w.http->answers[ZipAddress(w.from, kNew)] = {{NetError::offline, 12007}, ""}; refused(w, "could not be reached"); CHECK(w.p.Clean()); }
    { Way w; w.http->answers[ZipAddress(w.from, kNew)].second[100] ^= 1; refused(w, "damaged"); CHECK(w.http->asked == 4); }            // list, zip, list again, zip again
    { Way w; w.l->ask_game = [] { return GameCheck::runs; }; refused(w, "Close the game first"); }
    { Way w; w.l->ask_game = [] { return GameCheck::unknown; }; refused(w, "did not say"); }
    { Way w; w.p.Put({{"winhttp.dll", "another mod's"}}); w.p.old[3].second = "another mod's"; refused(w, "another mod's"); }
    { Way w; Files f = NewFiles(); f.emplace_back("DS2.exe", "x"); w.zip = MakeZip(f); w.http->answers["feed"].second = w.Feed(w.zip); w.http->answers[ZipAddress(w.from, kNew)].second = w.zip; refused(w, "by hand"); }
    // The mod's folder cannot be written to: it does not blame somebody else.
    {
        Way w;
        const std::wstring folder = L" \"" + w.p.instance.native() + L"\" ";
        CHECK(!_wsystem((L"icacls" + folder + L"/deny *S-1-1-0:(AD,WD) >nul").c_str()));
        refused(w, "cannot be written to. Windows says");
        CHECK(w.l->s.update.error.find("Another") == std::string::npos);
        CHECK(!_wsystem((L"icacls" + folder + L"/remove:d *S-1-1-0 >nul").c_str()));
    }
    // It goes back, but a scanner has taken the old dll in between. Then it does not say that all is as before.
    {
        Way w;
        int n = 0;
        w.l->ask_game = [&] {
            if (!fs::exists(w.p.update / L"old" / L"winhttp.dll")) return GameCheck::closed;
            if (!n++) fs::remove(w.p.update / L"old" / L"winhttp.dll");
            return GameCheck::runs;
        };
        w.Look();
        w.l->Update(kNew);
        w.Idle();
        CHECK(n == 1 && w.l->s.update.error == "Close the game first. winhttp.dll of your version is gone: a virus scanner may have taken it. Extract the zip of version " + kOld + " into the game's folder again.");
        CHECK(ReadFile(w.p.game / L"StrandedTogether2.exe") == w.p.old[0].second);
    }
    // The new one does not start and somebody holds it. The program that still runs says so, goes on trying, and puts it right.
    for (const bool leaves : {false, true}) {
        SetEnvironmentVariableW(L"ST2_SUCCESSOR", L"hang");
        Way w;
        w.l->sign_ms = 1000;
        w.l->back_ms = 100;
        HANDLE held = nullptr;
        std::thread holds([&] {
            const auto size = static_cast<LONGLONG>(NewFiles()[0].second.size());
            for (int i = 0; i < 20000 && !held; ++i, Sleep(1)) {
                const HANDLE h = CreateFileW((w.p.game / L"StrandedTogether2.exe").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
                LARGE_INTEGER n{};
                if (h == INVALID_HANDLE_VALUE) continue;
                GetFileSizeEx(h, &n);
                if (n.QuadPart == size) held = CreateFileW((w.p.game / L"StrandedTogether2.exe").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
                CloseHandle(h);
                if (held == INVALID_HANDLE_VALUE) held = nullptr;
            }
        });
        w.Look();
        w.l->Update(kNew);
        w.Until([](const UpdateView& v) { return v.step == UpdateStep::stuck; });
        holds.join();
        const State& s = w.l->s;
        CHECK(held && s.Updating() && !s.Installing() && s.update.error.find("goes on trying") != std::string::npos && s.update.error.find("stranded_together_2\\update\\old") != std::string::npos);
        CHECK(fs::exists(w.p.game / L"StrandedTogether2.exe") && ReadFile(w.p.update / L"old" / L"StrandedTogether2.exe") == w.p.old[0].second);
        std::string why;
        CHECK(Notices(s).size() == 1 && Notices(s)[0].blocks && Notices(s)[0].tone == Tone::bad && !w.l->Start(Role::host, {}, why));
        if (leaves) {                                                                       // closed all the same: the old one, started again, does the rest
            w.l = nullptr;
            UpdateFolder f(w.p.game, w.p.instance);
            CHECK(f.Lock(10000));                                                           // its thread is done
            CloseHandle(held);
            CHECK(f.Recover(kOld) == Recovered::undone && w.p.Is(w.p.old));
            continue;
        }
        CloseHandle(held);
        w.Idle();
        CHECK(w.p.Is(w.p.old) && w.p.Clean() && s.update.error == "The new version did not answer. Your version was put back.");
    }
    SetEnvironmentVariableW(L"ST2_SUCCESSOR", L"sign");
    // Update while it looks once more: the press counts, and the look does not come back later.
    {
        Way w;
        w.Look();
        w.http->wait = true;
        w.l->LookForUpdate();
        CHECK(w.l->s.update.step == UpdateStep::looking);
        w.l->Update(kNew);
        CHECK(w.l->s.update.step == UpdateStep::loading && w.l->s.update.version == kNew);
        w.http->wait = false;
        w.Until([](const UpdateView& v) { return v.step == UpdateStep::restart; });
    }
    // One could not be installed, then there is a newer one: that is what counts from then on.
    {
        Way w;
        w.http->answers[ZipAddress(w.from, kNew)] = {{NetError::offline}, ""};
        refused(w, "could not be reached");
        w.Look();
        CHECK(!w.l->s.update.error.empty() && w.l->s.update.version == kNew);                // nothing newer than that: it stays
        w.http->answers["feed"].second = "[" + FeedRelease("v99.0.1", FeedAsset("99.0.1", 5, Hash("x"), w.from)) + "," + w.http->answers["feed"].second.substr(1);
        w.Look();
        CHECK(w.l->s.update.error.empty() && w.l->s.update.version.empty() && Pick(w.l->s.update.all, kOld)->version == "99.0.1");
    }
    // The zip was published again after the look: the list is asked again, then it fits.
    {
        Way w;
        w.http->answers["feed"].second = w.Feed(w.zip + "an older one");
        w.http->then = [&](const std::string& url) { if (url != "feed") w.http->answers["feed"].second = w.Feed(w.zip); };
        w.Look();
        w.l->Update(kNew);
        w.Until([](const UpdateView& v) { return v.step == UpdateStep::restart; });
        CHECK(w.http->asked == 4 && w.p.Is(NewFiles()));
    }
    // Cancelled while loading, then again right away.
    {
        Way w;
        w.Look();
        w.http->wait = true;
        w.l->Update(kNew);
        w.l->CancelUpdate();
        w.l->ReadUpdate(true);
        CHECK(w.l->s.update.step == UpdateStep::idle && w.l->s.update.error.empty() && w.p.Clean() && w.p.Is(w.p.old));
        w.http->wait = false;
        w.l->Update(kNew);
        w.Until([](const UpdateView& v) { return v.step == UpdateStep::ready; }, false);
        w.l->CancelUpdate();
        for (int i = 0; i < 200 && fs::exists(w.p.update); ++i) Sleep(20);
        CHECK(w.p.Clean() && w.p.Is(w.p.old));
        w.l->Update(kNew);
        w.Until([](const UpdateView& v) { return v.step == UpdateStep::restart; });
    }
    // Looks that fail or bring nothing.
    {
        Way w;
        const auto look = [&](NetResult r, const std::string& body) { w.http->answers["feed"] = {r, body}; w.Look(); return w.l->s.update; };
        CHECK(look({NetError::limited, 403}, "").look_error.find("in an hour") != std::string::npos && look({NetError::clock_or_certificate, 12175}, "").look_error.find("date and time") != std::string::npos);
        CHECK(!look({}, "{\"message\":1}").look_error.empty() && !w.l->s.update.looked);
        CHECK(look({}, "[" + FeedRelease("v99.0.0", "") + "]").look_error.empty() && w.l->s.update.looked && !w.l->s.update.usable);
        CHECK(look({}, "[" + FeedRelease("v0.0.1", FeedAsset("0.0.1", 5, Hash("x"), w.from)) + "]").usable && !Pick(w.l->s.update.all, kOld));
        const std::string good = FeedRelease("v0.0.1", FeedAsset("0.0.1", 5, Hash("x"), w.from));
        CHECK(!look({}, "[" + FeedRelease("v99.0.0", "") + "," + good + "]").usable && look({}, "[" + FeedRelease("v" + kOld, "") + "," + good + "]").usable);
        w.l->Update("0.0.1");
        CHECK(!w.l->s.Updating());                                                          // never back
    }

    // The sign between the two programs, and the place that only one can have.
    CHECK(!OpenHandover({}) && !OpenHandover({L"--updated"}) && !OpenHandover({L"--updated", L"xyz"}) && !OpenHandover({L"--updated", L"0123456789abcdef"}));
    std::string log;
    CHECK(StartSuccessor(g_programs / L"no such program.exe", 100, log).find("could not be started. Windows says") != std::string::npos && log.find("error 2") != log.npos);
    const std::wstring name = L"Local\\st2-launcher-test-" + std::to_wstring(GetCurrentProcessId());
    HANDLE one = OnlyLauncher(name.c_str(), 0);
    CHECK(one && !OnlyLauncher(name.c_str(), 0) && !OnlyLauncher(name.c_str(), 200));
    std::thread later([&] { Sleep(300); CloseHandle(one); });
    const HANDLE two = OnlyLauncher(name.c_str(), 5000);
    later.join();
    CHECK(two != nullptr);
    CloseHandle(two);
    // The log stays small.
    Temp t;
    for (int i = 0; i < 1500; ++i) UpdateLog(t.dir, std::string(80, 'x'));
    CHECK(fs::file_size(t.dir / L"update.log") <= (61u << 10));
}

// ---------------------------------------------------------------- signatures
void TestSigned() {
    // Windows' own check, on programs that are there: ours are not signed, Windows' kernel is, and no longer after one byte is changed.
    wchar_t windows[MAX_PATH];
    GetSystemDirectoryW(windows, MAX_PATH);
    const fs::path signed_file = fs::path(windows) / L"ntoskrnl.exe";
    CHECK(Signer(g_programs / L"launcher_next_exe.exe").empty() && Signer(g_programs / L"no such program.exe").empty());
    CHECK(Signer(signed_file).find("Microsoft") != std::string::npos);
    Temp t;
    std::string data = ReadFile(signed_file).value_or("");
    CHECK(data.size() > 100000);
    if (data.size() > 100000) data[data.size() / 2] ^= 1;
    CHECK(WriteFile(t.dir / L"changed.exe", data) && Signer(t.dir / L"changed.exe").empty());

    // What the updater makes of it. The names are of the running launcher, the new one and the new dll.
    const auto stage = [](const char* running, const char* exe, const char* dll) {
        Place p;
        UpdateFolder f(p.game, p.instance);
        f.signer = [&](const fs::path& file) -> std::string {
            if (file.parent_path().filename() != L"new") return running;
            return file.filename() == L"winhttp.dll" ? dll : exe;
        };
        CHECK(f.Lock(0));
        const std::string why = f.Stage(NewZip(), kOld, kNew);
        CHECK(p.Is(p.old) && p.Is(p.mine));
        return why;
    };
    CHECK(stage("", "", "").empty() && stage("", "CN=Other", "CN=Other").empty());          // not signed ourselves: nothing to compare with
    CHECK(stage("CN=Us", "CN=Us", "CN=Us").empty());
    CHECK(stage("CN=Us", "", "CN=Us") == "StrandedTogether2.exe in the download is not signed by the maker of this launcher.");
    CHECK(stage("CN=Us", "CN=Other", "CN=Us").find("StrandedTogether2.exe") == 0);
    CHECK(stage("CN=Us", "CN=Us", "CN=Other").find("winhttp.dll") == 0 && stage("CN=Us", "CN=Us", "").find("winhttp.dll") == 0);
}

// ---------------------------------------------------------------- from end to end
struct Windows { std::vector<HWND> all; };
void CloseLaunchers(HDESK desk) {
    Windows w;
    EnumDesktopWindows(desk, [](HWND h, LPARAM p) -> BOOL {
        wchar_t c[64]{};
        GetClassNameW(h, c, 64);
        if (!wcscmp(c, L"StrandedTogether2Launcher") && IsWindowVisible(h)) reinterpret_cast<Windows*>(p)->all.push_back(h);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&w));
    for (const HWND h : w.all) PostMessageW(h, WM_CLOSE, 0, 0);
}
// Two real launchers on a desktop that nobody sees: the first one updates itself to the second one, or to one that ends at once.
void EndToEnd(bool good) {
    Place p;
    p.old[0].second = Program(L"launcher_feedtest.exe");
    p.Put(p.old);
    const std::string settings = std::string("[launcher]\nextra=kept\nname=Sam\nupdate_check=1\nhost_secret=") + kSecret + "\n";
    p.Put({{"stranded_together_2/launcher.ini", settings}});
    Files files = NewFiles();
    if (good) files[0].second = Program(L"launcher_feedtest_next.exe");
    const std::string zip = MakeZip(files);
    Server server;
    const Source from{server.At("/feed"), server.At("/download/")};
    server.pages["/feed"] = {.body = "[" + FeedRelease("v" + kNew, FeedAsset(kNew, zip.size(), Hash(zip), from)) + "]"};
    server.pages["/download/v" + kNew + "/StrandedTogether2-" + kNew + ".zip"] = {.body = zip};
    SetEnvironmentVariableW(L"ST2_FEED", Wide(server.At("/")).c_str());
    SetEnvironmentVariableW(L"ST2_SUCCESSOR", L"");

    std::wstring name = L"st2-update-test-" + std::to_wstring(GetCurrentProcessId());
    const HDESK desk = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    CHECK(desk != nullptr);
    if (!desk) return;
    // Everything that starts is in this job, so nothing can stay behind.
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof limit);
    STARTUPINFOW si{sizeof si};
    si.lpDesktop = name.data();
    PROCESS_INFORMATION pi{};
    const fs::path exe = p.game / L"StrandedTogether2.exe";
    std::wstring line = L"\"" + exe.native() + L"\" --update-now";
    CHECK(CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, p.game.c_str(), &si, &pi));
    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);

    const auto log = [&] { return ReadFile(p.instance / L"update.log").value_or(""); };
    const auto running = [&] { JOBOBJECT_BASIC_ACCOUNTING_INFORMATION a{}; QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &a, sizeof a, nullptr); return a.ActiveProcesses; };
    const auto until = [&](const char* text) { for (int i = 0; i < 600 && log().find(text) == std::string::npos; ++i) Sleep(50); return log().find(text) != std::string::npos; };
    if (good) {
        CHECK(until("nothing newer than 99.0.0"));                                          // the new one runs, and has looked itself
        CHECK(WaitForSingleObject(pi.hProcess, 5000) == WAIT_OBJECT_0);
        DWORD code = 9;
        GetExitCodeProcess(pi.hProcess, &code);
        CHECK(code == 0 && log().find("starts: the last update is done") != std::string::npos);
        for (int i = 0; i < 200 && fs::exists(p.update); ++i) Sleep(50);
        CHECK(p.Is(files) && ReadModDll(p.game / L"winhttp.dll", kNew).what == ModFile::ours);
    } else {
        CHECK(until("ended with 7"));
        for (int i = 0; i < 200 && fs::exists(p.update); ++i) Sleep(50);
        CHECK(WaitForSingleObject(pi.hProcess, 300) == WAIT_TIMEOUT && p.Is(p.old) && !fs::exists(p.game / Wide(kThird)));     // the old one is still there
    }
    CHECK(p.Clean() && running() == 1);
    for (const auto& [file, data] : p.mine) if (file.find("launcher.ini") == file.npos) CHECK(ReadFile(p.game / Wide(file)) == data);
    CHECK(server.Seen().size() == (good ? 3u : 2u));
    CloseLaunchers(desk);
    for (int i = 0; i < 100 && running(); ++i) Sleep(50);
    CHECK(running() == 0);                                                                  // and it closes like any window
    const std::string after = ReadFile(p.instance / L"launcher.ini").value_or("");
    CHECK(after.find("extra=kept\nname=Sam\nupdate_check=1\nhost_secret=" + kSecret) != after.npos);
    std::printf("%s", log().c_str());
    CloseHandle(pi.hProcess);
    CloseHandle(job);
    CloseDesktop(desk);
}

// ---------------------------------------------------------------- what the player's program imports
void TestImports(const fs::path& exe) {
    const std::string data = ReadFile(exe).value_or("");
    const auto at = [&]<class T>(std::size_t offset, T) { T v{}; if (offset + sizeof v <= data.size()) memcpy(&v, data.data() + offset, sizeof v); return v; };
    const auto nt_at = static_cast<std::size_t>(at(0, IMAGE_DOS_HEADER{}).e_lfanew);
    const auto nt = at(nt_at, IMAGE_NT_HEADERS64{});
    CHECK(Program64(data));
    const auto offset = [&](DWORD rva) -> std::size_t {
        for (WORD i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
            const auto s = at(nt_at + sizeof nt + i * sizeof(IMAGE_SECTION_HEADER), IMAGE_SECTION_HEADER{});
            if (rva >= s.VirtualAddress && rva < s.VirtualAddress + std::max(s.Misc.VirtualSize, s.SizeOfRawData)) return rva - s.VirtualAddress + s.PointerToRawData;
        }
        return data.size();
    };
    const auto directory = [&](int which) { return nt.OptionalHeader.DataDirectory[which].VirtualAddress; };
    std::set<std::string> dlls;
    for (std::size_t o = offset(directory(IMAGE_DIRECTORY_ENTRY_IMPORT));; o += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        const auto d = at(o, IMAGE_IMPORT_DESCRIPTOR{});
        if (!d.Name) break;
        dlls.insert(Lower(data.c_str() + offset(d.Name)));
    }
    std::printf("imports:");
    for (const std::string& d : dlls) std::printf(" %s", d.c_str());
    std::printf("\n");
    CHECK(dlls.count("kernel32.dll") && !dlls.count("winhttp.dll") && !dlls.count("wininet.dll") && !directory(IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT));
    CHECK(at(offset(directory(IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG)), IMAGE_LOAD_CONFIG_DIRECTORY64{}).DependentLoadFlags == LOAD_LIBRARY_SEARCH_SYSTEM32);
    // No switches of the tests in it, and the one address it knows.
    for (const char* never : {"--feed", "--update-now", "ST2_FEED"}) {
        std::string wide;
        for (const char* c = never; *c; ++c) { wide += *c; wide += '\0'; }
        CHECK(data.find(never) == data.npos && data.find(wide) == data.npos);
    }
    CHECK(data.find(GitHub().feed) != data.npos);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::string group = argc > 1 ? Utf8(argv[1]) : "";
    g_programs = argc > 2 ? argv[2] : L"";
    if (group == "module") return FromSystem() ? 0 : 1;
    if (group == "zip") TestZip();
    else if (group == "feed") TestFeed();
    else if (group == "files") { TestFiles(); TestSigned(); }
    else if (group == "http") TestHttp();
    else if (group == "work") TestWork();
    else if (group == "end_to_end") { EndToEnd(true); EndToEnd(false); }
    else if (group == "imports") TestImports(g_programs);
    else { std::printf("no such group\n"); return 2; }
    std::printf("%s: %d checks, %d failed\n", group.c_str(), g_checks.load(), g_bad.load());
    return g_bad ? 1 : 0;
}
