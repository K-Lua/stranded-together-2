// Finding the game's functions by their signatures after a game update (native/mod/bind_search.hpp).
#include "check.hpp"
#include "mod/bind_search.hpp"

using namespace st2::bind;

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
    std::printf("ok\n");
}
