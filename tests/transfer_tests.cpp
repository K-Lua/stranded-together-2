// The mod's own save of a session: which of its two files it goes to (native/mod/session_save.hpp), and when a save is due and done
// (native/mod/transfer_rules.hpp).
#include "check.hpp"
#include "mod/session_save.hpp"
#include "mod/transfer_rules.hpp"

using namespace st2;
using namespace st2::transfer;

static void TwoFiles() {
    kept::Heads disk;
    CHECK_EQ(kept::Newest(disk), -1);
    for (u64 session = 1; session <= 20; ++session) {
        const int before = kept::Newest(disk);
        const u64 stays = before < 0 ? 0 : disk[before].session;
        const int place = kept::PlaceFor(disk);
        CHECK(place != before);
        for (int save = 0; save < 5; ++save) disk[place].session = session;      // all of one session over the same file
        CHECK_EQ(kept::Newest(disk), place);
        if (before >= 0) CHECK_EQ(disk[before].session, stays);                  // the last one of the session before is still there
    }
    disk[1].session = 0;                                       // damaged: that one is taken, whatever the other's age
    CHECK_EQ(kept::PlaceFor(disk), 1);
    CHECK_EQ(kept::Newest(disk), 0);
}
static void Whole() {
    kept::Head h;
    CHECK(!kept::Good(h, sizeof h));
    h.session = 3;
    h.bytes = 1000;
    CHECK(kept::Good(h, sizeof h + 1000));
    CHECK(!kept::Good(h, sizeof h + 999) && !kept::Good(h, sizeof h));           // cut off
    h.version = 2;
    CHECK(!kept::Good(h, sizeof h + 1000));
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
}
// One run of the game: what the host loads, and which file the mod's next save goes to.
static void OtherLines() {
    kept::Heads disk;
    disk[0].session = 5;                                       // the run before
    Line line;
    int place = -1;
    u64 session = 0;
    const auto save = [&] {
        if (place < 0) { place = kept::PlaceFor(disk); session = disk[kept::Newest(disk)].session + 1; }
        disk[place].session = session;
        line.Kept();
        return place;
    };
    const auto load = [&](int type, int slot) { if (!line.GoesOn(type, slot)) { place = -1; line = {}; } };
    load(4, 3);
    CHECK(save() == 1 && save() == 1);
    line.Saved(4, -1);                                         // the game's own autosave, then a death: "load the last save"
    load(4, -1);
    CHECK_EQ(save(), 1);
    line.Saved(0x10, -1);                                      // a retry point is asked for by another slot number than it was made with
    load(0x10, 0);
    CHECK_EQ(save(), 1);
    CHECK(!line.GoesOn(4, -1) && !line.GoesOn(0x10, 0));       // both are older than the mod's save now
    load(1, 4);                                                // an old save by hand: hours are in file 1 only
    CHECK(save() == 0 && disk[1].session == 6 && disk[0].session == 7);
    line.Saved(1, 4);                                          // he saves over it: from now on it is this line's
    load(1, 4);
    CHECK_EQ(save(), 0);
    load(1, 5);
    CHECK_EQ(save(), 1);                                       // the third line in one run takes the oldest
}
int main() { TwoFiles(); Whole(); Refused(); OtherLines(); std::printf("ok\n"); }
