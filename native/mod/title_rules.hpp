// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What the title menu says: a guest's first line, and the host's entries. Rules only, no game: tests/title_tests.cpp.
#include "name_text.hpp"
#include "types.hpp"

namespace st2::title {

enum class Coming : u8 { none, asked, unpacking, loading, there };   // the host's world, on its way to this game

struct Situation {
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
    bool left = false;                            // this player went back to the menu himself
};

// Short: the menu has one line for it. `press`: choosing it does something.
inline std::string FirstLine(const Situation& s, bool& press) {
    press = false;
    const std::string known = text::Clean(s.host), name = known.empty() ? "the host" : known, Name = known.empty() ? "The host" : known;
    if (s.failed) return "Cannot join: " + s.why;
    if (s.steam) return "Waiting for Steam";
    switch (s.refused) {
        case RejectReason::bad_code: return "Wrong join code";
        case RejectReason::version: return "The host has another version of the mod";
        case RejectReason::full: return "The session is full";
        case RejectReason::banned: return Name + " has removed you";
        default: break;
    }
    if (!s.up) {
        if (s.closed) return Name + " has left the session";
        if (s.host.empty()) return s.down_ms < 20000 ? "Waiting for the host" : "The host does not answer";
        return "No connection to " + name;
    }
    if (s.left) { press = true; return "Join " + name + " again"; }
    switch (s.coming) {
        case Coming::unpacking: return "Getting the world 100%";
        case Coming::loading: case Coming::there: return "Loading";
        default: break;
    }
    if (s.percent >= 0) return "Getting the world " + std::to_string(s.percent) + "%";
    switch (s.phase) {
        case Phase::boot: case Phase::title: return "Waiting for " + name + " to choose a save";
        case Phase::world: case Phase::room: return "Getting the world";
        case Phase::loading: return "Waiting for " + name + ": loading";
        default: return "Waiting for " + name + ": a scene is playing";
    }
}

// The host's menu (title.cpp). offer: 0 the game's own menu, 1 the session comes first and the game's entries moved down by one, 2 it comes
// first and there is no save of the game's.
inline constexpr const char* kSessionLine = "Continue the session";
enum class Press : u8 { session, resume, new_game, load, recap, wait };
// What the entry at a place starts. searching: whether a session is ahead is not known yet, and Continue might lead hours back.
inline Press PressOf(int place, int offer, bool searching) {
    if (offer && !place) return Press::session;
    const int own = offer == 1 ? place - 1 : place;
    if (!own) return searching ? Press::wait : Press::resume;
    return own == 1 ? Press::new_game : own == 2 ? Press::load : Press::recap;
}

} // namespace st2::title
