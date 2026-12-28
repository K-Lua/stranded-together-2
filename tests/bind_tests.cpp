// Finding the game's functions by their signatures after a game update (native/mod/bind_search.hpp).
#include <fstream>

#include "check.hpp"
#include "mod/bind_search.hpp"

using namespace st2::bind;

const Known kKnown[] = {
#include "mod/bindings.gen.inc"
    {}};
constexpr std::uint32_t kStamp = 1782427206u;      // the build bindings.gen.inc was made from (bind.cpp)

// What the fast search has to agree with.
static void Slow(Wanted& w, const std::vector<std::uint8_t>& text) {
    for (std::size_t i = 0; i + w.sig.bytes.size() <= text.size() && w.hits < 2; ++i) if (w.sig.Match(&text[i]) && ++w.hits == 1) w.at = &text[i];
}
static std::string Text(const std::uint8_t* p, std::size_t n, unsigned& seed, unsigned wild) {      // a signature of what is there
    std::string s;
    for (std::size_t i = 0; i < n; ++i) {
        char b[4];
        std::snprintf(b, sizeof b, "%02X", p[i]);
        seed = seed * 1103515245u + 12345u;
        s += (s.empty() ? "" : " ") + std::string(wild && i && (seed >> 16) % wild == 0 ? "??" : b);
    }
    return s;
}

// The real game's file, read only, laid out as Windows does it. Empty: it is not on this PC.
static std::vector<std::uint8_t> Game(std::uint32_t& stamp, std::uint32_t& text, std::uint32_t& size) {
    const char* named = std::getenv("ST2_GAME_EXE");
    std::ifstream in(named ? named : R"(C:\Program Files (x86)\Steam\steamapps\common\DEATH STRANDING 2 - ON THE BEACH\DS2.exe)", std::ios::binary);
    const std::vector<char> raw((std::istreambuf_iterator<char>(in)), {});
    const auto at = [&](std::size_t o) { std::uint32_t v = 0; if (o + 4 <= raw.size()) std::memcpy(&v, &raw[o], 4); return v; };
    const std::size_t nt = at(0x3C);
    if (raw.size() < 4096 || at(nt) != 0x4550) return {};
    stamp = at(nt + 8);
    std::vector<std::uint8_t> image(at(nt + 0x50) + 64u);
    const std::size_t sections = nt + 24 + (at(nt + 20) & 0xFFFF);
    for (std::size_t s = sections, i = 0; i < (at(nt + 6) & 0xFFFF); ++i, s += 40) {
        const std::uint32_t va = at(s + 12), n = std::min(at(s + 8), at(s + 16)), from = at(s + 20);
        if (std::size_t{from} + n <= raw.size() && std::size_t{va} + n <= image.size()) std::copy_n(raw.begin() + from, n, image.begin() + va);
    }
    text = at(sections + 12);
    size = at(sections + 8);
    return image;
}
// Every binding, looked for in the game as if its address were not known.
static void InTheGame() {
    std::uint32_t stamp = 0, text = 0, size = 0;
    const std::vector<std::uint8_t> image = Game(stamp, text, size);
    if (image.empty()) { std::printf("no DS2.exe here (ST2_GAME_EXE names one): the bindings were not looked for\n"); return; }
    std::vector<Wanted> wanted;
    for (const Known* k = kKnown; k->name; ++k) wanted.push_back({Sig(k->sig)});
    SearchAll(wanted, &image[text], size);
    // The game is loaded at a multiple of 64 KB. In this vector it is not, so what is rounded down is worked out from the start of the image.
    const std::uint8_t* base = image.data();
    unsigned found = 0;
    for (std::size_t i = 0; i < wanted.size(); ++i) {
        const Known& k = kKnown[i];
        Known plain = k;
        plain.align = 0;
        const auto rva = wanted[i].hits == 1 ? static_cast<std::uint32_t>(Target(plain, wanted[i].at) - base) & (k.align ? ~(k.align - 1) : ~0u) : 0;
        if (wanted[i].hits == 1 && (stamp != kStamp || rva == k.rva)) ++found;
        else std::printf("%s: %u places, %X instead of %X\n", k.name, wanted[i].hits, rva, k.rva);
    }
    std::printf("%u of %zu bindings found without their address (%s build)\n", found, wanted.size(), stamp == kStamp ? "known" : "another");
    if (stamp == kStamp) CHECK(found == wanted.size());
}

int main() {
    unsigned seed = 1;
    std::vector<std::uint8_t> text(400000);
    for (auto& b : text) { seed = seed * 1103515245u + 12345u; b = static_cast<std::uint8_t>((seed >> 16) % 23 * 11); }       // few different bytes: many near misses
    std::copy_n(text.begin() + 1000, 40, text.begin() + 300000);                                                            // this piece is there twice
    std::vector<Wanted> fast;
    const auto want = [&](const std::string& s) { fast.push_back({Sig(s.c_str())}); };
    for (std::size_t at : {std::size_t{0}, std::size_t{1000}, std::size_t{77777}, text.size() - 24}) for (unsigned wild : {0u, 6u, 3u, 2u}) want(Text(&text[at], 24, seed, wild));
    for (int i = 0; i < 200; ++i) { seed = seed * 1103515245u + 12345u; want(Text(&text[(seed >> 8) % (text.size() - 40)], 12 + i % 20, seed, i % 5)); }
    want("01 02 03 04 05 06");                    // not there
    want(Text(&text[text.size() - 3], 3, seed, 0));
    std::vector<Wanted> slow = fast;
    SearchAll(fast, text.data(), text.size());
    unsigned once = 0, twice = 0, never = 0;
    for (std::size_t i = 0; i < fast.size(); ++i) {
        Slow(slow[i], text);
        CHECK(fast[i].hits == slow[i].hits && (slow[i].hits != 1 || fast[i].at == slow[i].at));
        ++(slow[i].hits == 0 ? never : slow[i].hits == 1 ? once : twice);
    }

    CHECK(once > 100 && twice > 3 && never == 1);
    CHECK(fast[4].hits == 2 && fast[0].hits == 1 && fast[0].at == text.data() && fast[12].at == &text[text.size() - 24]);
    SearchAll(fast, text.data(), 0);              // nothing to look at

    // What a signature leads to: itself, what its instruction names, and that rounded down to where the game's own aligned thing begins.
    alignas(64) std::uint8_t code[256]{};
    const std::int32_t to = 128 + 15 + 64 - 7;
    std::memcpy(code + 3, &to, 4);
    CHECK(Target({"a", 0, ""}, code) == code);
    CHECK(Target({"a", 0, "", 3, 7}, code) == code + 128 + 79);
    CHECK(Target({"a", 0, "", 3, 7, 64}, code) == code + 192);
    InTheGame();
    std::printf("ok\n");
}
