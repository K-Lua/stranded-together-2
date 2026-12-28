// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What the title menu says: a guest's first line, and the host's entries. Rules only, no game: tests/title_tests.cpp.
#include "name_text.hpp"
#include "title_text.hpp"
#include "types.hpp"

namespace st2::title {

enum class Coming : u8 { none, asked, unpacking, loading, there, useless };   // the host's world, on its way to this game. useless: it cannot be loaded here

struct Situation {
    int language = 1;                             // of the game's texts (title_text.hpp)
    bool failed = false;                          // this side cannot even begin: `why`
    std::string why;
    bool steam = false;                           // Steam is not there yet
    RejectReason refused = RejectReason::none;
    bool up = false;
    u64 down_ms = 0;                              // how long there has been no session
    bool closed = false;                          // the host said goodbye
    std::string host;                             // his name; empty: never met
    Phase phase = Phase::boot;                    // what he does
    Coming coming = Coming::none;
    int percent = -1;                             // of his world that arrived
    bool new_game = false;                        // he answers the questions of a new game
    bool left = false;                            // this player went back to the menu himself
    bool invitation = false;                      // he accepted one that leads out of this session: the game cannot follow it
};

// Short: the menu has one line for it. `press`: choosing it does something.
inline std::string FirstLine(const Situation& s, bool& press) {
    press = false;
    const auto say = [&](Said l, const std::string& what = {}) { return Text(s.language, l, what); };
    const std::string known = text::Clean(s.host), name = known.empty() ? say(Said::host) : known, Name = known.empty() ? say(Said::host_first) : known;
    const auto about = [&](Said l) { return Text(s.language, l, Text(s.language, l, "\1").starts_with('\1') ? Name : name); };
    if (s.failed) return say(Said::failed, s.why);
    if (s.steam) return say(Said::steam);
    if (s.invitation) return say(Said::invitation);
    switch (s.refused) {
        case RejectReason::bad_code: return say(Said::code);
        case RejectReason::version: return say(Said::mod);
        case RejectReason::game: return say(Said::game);
        case RejectReason::full: return say(Said::full);
        case RejectReason::banned: return about(Said::removed);
        default: break;
    }
    if (!s.up) {
        if (s.closed) return about(Said::gone);
        if (s.host.empty()) return say(s.down_ms < 20000 ? Said::waiting : Said::silent);
        return about(Said::no_line);
    }
    if (s.left) { press = true; return about(Said::again); }
    switch (s.coming) {
        case Coming::unpacking: return say(Said::percent, "100");
        case Coming::loading: case Coming::there: return say(Said::loading);
        case Coming::useless: return say(Said::useless);
        default: break;
    }
    if (s.percent >= 0) return say(Said::percent, std::to_string(s.percent));
    if (s.new_game && s.phase != Phase::world && s.phase != Phase::room) return about(Said::new_game);
    switch (s.phase) {
        case Phase::boot: case Phase::title: return about(Said::choosing);
        case Phase::world: case Phase::room: return say(Said::getting);
        case Phase::loading: return about(Said::host_loading);
        default: return about(Said::scene);
    }
}

// The steps the game's menu goes through, and what was chosen last. A new game asks for the difficulty and then for the birthday.
constexpr u8 kMainList = 4, kDifficulty = 5, kOnTheWay = 6, kBirthday = 7;
constexpr i32 kChoseDifficulty = 4;
enum class Cursor : u8 { elsewhere, main_list, difficulty };
// After "back" the step is that of a page before: 4 though the difficulty is asked for, 6 though the list is there. The list that has the cursor is right.
constexpr bool AsksForNew(u8 step, i32 chosen, Cursor at) {
    if (at != Cursor::elsewhere) return at == Cursor::difficulty;
    return step == kDifficulty || ((step == kOnTheWay || step == kBirthday) && chosen == kChoseDifficulty);
}

// The host's menu (title.cpp). offer: 0 the game's own menu, 1 the session comes first and the game's entries moved down by one, 2 it comes
// first and there is no save of the game's.
enum class Press : u8 { session, resume, new_game, load, recap, updates, wait };
// Options (4) stay where they are; the recap has the place after them then, and what the game tells about its updates is not there meanwhile.
// What the entry at a place starts. searching: whether a session is ahead is not known yet, and Continue might lead hours back.
inline Press PressOf(int place, int offer, bool searching) {
    if (offer && !place) return Press::session;
    const int own = offer == 1 ? place - 1 : place;
    if (!own) return searching ? Press::wait : Press::resume;
    return own == 1 ? Press::new_game : own == 2 ? Press::load : own == 3 ? Press::recap : Press::updates;
}

} // namespace st2::title
