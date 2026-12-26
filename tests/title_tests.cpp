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
static void HostMenu() {
    CHECK(PressOf(0, 0, false) == Press::resume && PressOf(0, 0, true) == Press::wait);
    CHECK(PressOf(1, 0, true) == Press::new_game && PressOf(2, 0, true) == Press::load && PressOf(3, 0, true) == Press::recap);
    CHECK(PressOf(0, 1, false) == Press::session && PressOf(1, 1, false) == Press::resume && PressOf(2, 1, false) == Press::new_game && PressOf(3, 1, false) == Press::load);
    CHECK(PressOf(0, 2, false) == Press::session && PressOf(1, 2, false) == Press::new_game && PressOf(2, 2, false) == Press::load);
}
int main() { Joining(); World(); Back(); Names(); HostMenu(); std::printf("ok\n"); }
