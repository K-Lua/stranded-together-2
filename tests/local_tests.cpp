// Two windows on one PC: the rules that need no game.
#include "../native/mod/local_rules.hpp"
#include "check.hpp"

using namespace st2::local;
using Do = MouseLock::Do;

int main() {
    CHECK(Problem("left", "host", true).empty());
    CHECK(Problem("right", "guest", true).empty());
    CHECK(Problem("left", "host", false).find("redirect=1") != std::string::npos);
    CHECK(!Problem("middle", "host", true).empty());
    CHECK(!Problem("left", "pad", true).empty());

    // The two halves lie side by side and inside the work area, wherever the taskbar is and however odd the size.
    for (const RECT work : {RECT{0, 0, 2560, 1392}, RECT{62, 0, 1921, 1080}, RECT{-1366, 31, 0, 768}}) {
        const RECT l = Half(work, false), r = Half(work, true);
        CHECK(l.left == work.left && r.right == work.right && l.right <= r.left && r.left - l.right <= 3);
        CHECK(l.top == work.top && l.bottom <= work.bottom && work.bottom - l.bottom <= 1);
        CHECK(l.right - l.left == r.right - r.left && (l.right - l.left) % 2 == 0 && (l.bottom - l.top) % 2 == 0);
    }

    const RECT all{0, 0, 2560, 1440}, a{0, 0, 1280, 1392}, b{1280, 0, 2560, 1392};
    {   // In front the game's wish goes through; behind it is only remembered, and holds when the window comes to the front.
        MouseLock m;
        CHECK(m.Asked(&a, false) == Do::nothing);
        CHECK(m.Look(false, all) == Do::nothing);
        CHECK(m.Look(true, all) == Do::lock && Same(m.wish(), a));
        CHECK(m.Look(true, a) == Do::nothing);
        CHECK(m.Asked(nullptr, true) == Do::free);
        CHECK(m.Look(true, all) == Do::nothing);
    }
    {   // The front is lost: the mouse is free, once.
        MouseLock m;
        CHECK(m.Asked(&a, true) == Do::lock);
        CHECK(m.Look(false, a) == Do::free);
        CHECK(m.Look(false, all) == Do::nothing);
        CHECK(m.Look(true, all) == Do::lock);
    }
    {   // The other game was quicker: its lock stays. The same if this one asks for something new while it is behind.
        MouseLock m;
        CHECK(m.Asked(&a, true) == Do::lock);
        CHECK(m.Asked(&b, false) == Do::nothing);
        CHECK(m.Look(false, b) == Do::nothing);
        CHECK(m.Asked(nullptr, false) == Do::nothing);
        CHECK(m.Look(true, b) == Do::nothing);
    }
    std::puts("ok");
    return 0;
}
