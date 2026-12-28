// The first line of a guest's title menu (native/mod/title_rules.hpp).
#include "check.hpp"
#include "mod/title_rules.hpp"

using namespace st2;
using namespace st2::title;

static bool Is(const Situation& s, const char* want, bool can_press = false) {
    bool press = false;
    const std::string got = FirstLine(s, press);
    if (got != want) std::printf("got: %s\n", got.c_str());
    return got == want && press == can_press;
}
static void Joining() {
    Situation s;
    s.steam = true;
    CHECK(Is(s, "Waiting for Steam"));
    s.steam = false;
    CHECK(Is(s, "Waiting for the host"));
    s.down_ms = 30000;
    CHECK(Is(s, "The host does not answer"));
    s.refused = RejectReason::bad_code;
    CHECK(Is(s, "Wrong join code"));
    s.refused = RejectReason::version;
    CHECK(Is(s, "The host has another version of the mod"));
    s.refused = RejectReason::game;
    CHECK(Is(s, "The host has another version of the game"));
    s.invitation = true;
    CHECK(Is(s, "Quit the game to accept the invitation"));
    s.invitation = false;
    s.refused = RejectReason::full;
    CHECK(Is(s, "The session is full"));
    s.failed = true;
    s.why = "no code";
    CHECK(Is(s, "Cannot join: no code"));
}
static void World() {
    Situation s;
    s.up = true;
    s.host = "Fragile";
    CHECK(Is(s, "Waiting for Fragile to choose a save"));
    s.new_game = true;                            // the questions, then the opening scenes
    s.phase = Phase::title;
    CHECK(Is(s, "Fragile is starting a new game"));
    s.phase = Phase::cutscene;
    CHECK(Is(s, "Fragile is starting a new game"));
    s.phase = Phase::world;
    CHECK(Is(s, "Getting the world"));
    s.new_game = false;
    s.coming = Coming::asked;
    s.phase = Phase::cutscene;
    CHECK(Is(s, "Waiting for Fragile: a scene is playing"));
    s.phase = Phase::world;
    CHECK(Is(s, "Getting the world"));
    s.percent = 45;
    CHECK(Is(s, "Getting the world 45%"));
    s.coming = Coming::unpacking;
    CHECK(Is(s, "Getting the world 100%"));
    s.coming = Coming::loading;
    CHECK(Is(s, "Loading"));
    s.percent = -1;
    s.coming = Coming::useless;                   // and the next one is not asked for yet
    CHECK(Is(s, "The host's world could not be used"));
}
static void Back() {
    Situation s;
    s.host = "Fragile";
    CHECK(Is(s, "No connection to Fragile"));
    s.closed = true;
    CHECK(Is(s, "Fragile has left the session"));
    s.up = s.left = true;
    CHECK(Is(s, "Join Fragile again", true));
    s.up = false;                                 // nothing to join: it must not look like it
    CHECK(Is(s, "Fragile has left the session"));
}
static void Names() {
    Situation s;
    s.up = true;
    s.host = "<b>A&B</b>";                        // no markup of the player's
    CHECK(Is(s, "Waiting for &lt;b&gt;A&amp;B&lt;/b&gt; to choose a save"));
    s.host = std::string(200, 'W');
    CHECK(Is(s, ("Waiting for " + std::string(24, 'W') + " to choose a save").c_str()));
    s.host = "\xF0\x9F\x98\x80\xFF";              // nothing any font has
    CHECK(Is(s, "Waiting for the host to choose a save"));
}
// Every language has every line, with a place for what the English one has a place for (a name may be left out), and names that stay whole.
static void Languages() {
    const auto places = [](const std::string& t) { int n = 0; for (std::size_t at = 0; (at = t.find("{}", at)) != t.npos; at += 2) ++n; return n; };
    for (const Words& w : kWords) for (int i = 0; i < static_cast<int>(Said::count); ++i) {
        CHECK(w.line[i] && *w.line[i]);
        const int want = places(kWords[0].line[i]), have = places(w.line[i]);
        const Said l = static_cast<Said>(i);
        if (!(have == want || (l == Said::removed && !have))) std::printf("language %d, line %d\n", w.language, i);
        CHECK(have == want || (l == Said::removed && !have));
        CHECK(text::Clean(w.line[i]).size() > 0);
    }
    Situation s;
    s.language = 4;
    CHECK(Is(s, "Warten auf den Host"));
    s.host = "Fragile";
    s.up = true;
    CHECK(Is(s, "Warten: Fragile wählt einen Spielstand"));
    s.percent = 45;
    CHECK(Is(s, "Die Welt wird übertragen: 45 %"));
    s.language = 19;
    CHECK(Is(s, "Dünya alınıyor: %45"));
    s.language = 27;                              // British English
    CHECK(Is(s, "Getting the world 45%"));
    CHECK(Text(26, Said::session) == Text(21, Said::session) && Text(0, Said::session) == "Continue the session");
    s = {};
    s.language = 2;
    s.closed = true;
    CHECK(Is(s, "L'hôte a quitté la session"));
}
static void HostMenu() {
    // As seen in the game, New Game and all the way back: the list, the note about saving, the difficulty, "start at it?", the birthday,
    // the difficulty again (step 4), the list.
    constexpr Cursor no = Cursor::elsewhere, list = Cursor::main_list, difficulty = Cursor::difficulty;
    CHECK(!AsksForNew(4, 0, list) && !AsksForNew(6, 8, no) && AsksForNew(5, 8, difficulty) && AsksForNew(6, 4, no) && AsksForNew(7, 4, no));
    CHECK(AsksForNew(4, 4, difficulty) && !AsksForNew(4, 4, list));
    CHECK(!AsksForNew(6, 4, list) && AsksForNew(6, 4, difficulty) && !AsksForNew(7, 8, no) && !AsksForNew(4, 4, no) && AsksForNew(5, 8, no));
    CHECK(PressOf(0, 0, false) == Press::resume && PressOf(0, 0, true) == Press::wait);
    CHECK(PressOf(1, 0, true) == Press::new_game && PressOf(2, 0, true) == Press::load && PressOf(3, 0, true) == Press::recap && PressOf(4, 0, true) == Press::updates);
    CHECK(PressOf(0, 1, false) == Press::session && PressOf(1, 1, false) == Press::resume && PressOf(2, 1, false) == Press::new_game && PressOf(3, 1, false) == Press::load && PressOf(4, 1, false) == Press::recap);
    CHECK(PressOf(0, 2, false) == Press::session && PressOf(1, 2, false) == Press::new_game && PressOf(2, 2, false) == Press::load && PressOf(4, 2, false) == Press::updates);
}
int main() { Joining(); World(); Back(); Names(); Languages(); HostMenu(); std::printf("ok\n"); }
