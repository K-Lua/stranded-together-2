// Whose lines are heard, seen and told, without a game (native/mod/features/players_voice_rules.hpp).
#include "check.hpp"
#include "mod/features/players_voice_rules.hpp"

using namespace st2;
using namespace st2::voice;

static void Characters() {
    CHECK(WithoutSam("tomorrow") && WithoutSam("tomorrow_dress") && WithoutSam("tomorrow_jacket"));
    int silent = 0;
    for (const Character& c : kCharacters) silent += c.no_sam_voice;
    CHECK_EQ(silent, 3);
    CHECK(!WithoutSam("sam") && !WithoutSam("fragile") && !WithoutSam("sam_home"));
    CHECK(!WithoutSam("") && !WithoutSam("tomorro") && !WithoutSam("a character of a later version"));
}
static void Who_() {
    const Moment sam{false, false, true}, her{true, false, true};
    // Sam sounds at home, and everybody hears what he has with him everywhere. The story each game plays by itself.
    CHECK(Judge(sam, Who::own, true, Kind::comment) == (Verdict{false, false, true}));
    CHECK(Judge(sam, Who::own, true, Kind::story) == Verdict{});
    // She has neither the sound nor the words of a comment, tells nobody, and still can read the story.
    CHECK(Judge(her, Who::own, true, Kind::comment) == (Verdict{true, true, false}));
    CHECK(Judge(her, Who::own, true, Kind::story) == (Verdict{true, false, false}));
    // Her harmonica is heard by all, and in the menus it is only his own.
    for (const Moment& m : {sam, her}) {
        CHECK(Judge(m, Who::own, true, Kind::harmonica) == (Verdict{false, false, true}));
        CHECK(Judge(m, Who::menu, true, Kind::harmonica) == Verdict{});
    }
    CHECK(Judge({true, true, true}, Who::own, true, Kind::harmonica) == Verdict{});
    CHECK(Judge({true, false, false}, Who::own, true, Kind::harmonica) == Verdict{});
    // Nobody else is touched: another voice from the same mouth, Sam's from another one.
    for (const Moment& m : {sam, her}) for (Kind line : {Kind::story, Kind::comment, Kind::harmonica}) {
        CHECK(Judge(m, Who::own, false, line) == Verdict{});
        CHECK(Judge(m, Who::menu, false, line) == Verdict{});
        CHECK(Judge(m, Who::other, true, line) == Verdict{});
        CHECK(Judge(m, Who::other, false, line) == Verdict{});
    }
}
static void Moments() {
    // Scenes and private rooms show Sam: he sounds there, and nobody else sees him.
    for (bool silent : {false, true}) CHECK(Judge({silent, true, true}, Who::own, true, Kind::comment) == Verdict{});
    // The figure in the menus is the player's character everywhere, and nobody else's business.
    CHECK(Judge({true, true, true}, Who::menu, true, Kind::comment) == (Verdict{true, true, false}));
    CHECK(Judge({false, false, true}, Who::menu, true, Kind::comment) == Verdict{});
    // Alone, or not in the session's world: she stays silent, he is told to nobody.
    CHECK(Judge({true, false, false}, Who::own, true, Kind::comment) == (Verdict{true, true, false}));
    CHECK(Judge({false, false, false}, Who::own, true, Kind::comment) == Verdict{});
}
static void Times() {
    CHECK(When(1000, 1050, 100) == Due::wait);          // his body is not there yet
    CHECK(When(1000, 1100, 100) == Due::now);
    CHECK(When(1000, 2100, 100) == Due::now);
    CHECK(When(1000, 2101, 100) == Due::never);
    CHECK(When(1000, 1500, 400) == Due::now);           // late as he is drawn is not too late
    CHECK(When(5000, 1000, 100) == Due::never);         // a clock that is wrong must not keep a line for ever
    CHECK_EQ(sizeof(Wire), 24u);
    CHECK_EQ(sizeof(Move), 25u);
}
static void Levels() {
    // A friend's line is as loud as Sam's own of the same kind, whatever event it is played with.
    const auto close = [](float a, float b) { return std::fabs(a - b) < 0.001f; };
    CHECK(close(LevelOf(0x5daad607), 1.0593f) && close(LevelOf(0xa7f4dcaf), 0.6310f) && close(LevelOf(0xe62e7e61), 0.2985f));
    CHECK(LevelOf(0x12345678) == 1 && LevelOf(0) == 1);
    for (const auto& e : kSamsEvents) {
        CHECK(e.event != kFriendsEvent && LevelOf(e.event) > 0.2f && LevelOf(e.event) < 2);
        int n = 0;
        for (const auto& o : kSamsEvents) n += o.event == e.event;
        CHECK_EQ(n, 1);
    }
}
int main() {
    Characters();
    Who_();
    Moments();
    Times();
    Levels();
    std::printf("voice ok\n");
}
