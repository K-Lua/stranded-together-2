// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// status.json (docs/architecture.md) turned into what the player sees while playing. Unknown and missing keys are fine.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "session.hpp"

namespace st2 {

enum class Tone { quiet, good, busy, warn, bad };

struct PlayerRow {
    std::string name;
    std::string doing;          // "In the world", "Loading"...
    Tone tone = Tone::good;
    int ping = -1;              // ms; -1: not known
    bool sync_known = false, synced = false;
    int behind = 0, objects = 0;
    std::string missing;        // "12 cargo, 3 vehicles"
    bool self = false;
};

struct Problem { Tone tone = Tone::warn; std::string title, advice; bool look = false; };      // look: a newer version of the mod may help

struct LiveView {
    bool valid = false;         // there is a status of this run
    std::string state;          // as the mod says it
    std::uint32_t pid = 0;
    std::int64_t time = 0;      // when it was written, unix ms
    Role role = Role::host;
    Tone tone = Tone::busy;
    std::string title, text;    // the big line and the one below it
    std::vector<PlayerRow> players;
    int max_players = 0;
    std::string host_version;   // only when the host refused because of it
    std::vector<Problem> problems;
};
// `now`: unix ms.
LiveView ReadStatus(std::string_view json, const std::string& own_name, std::int64_t now);

} // namespace st2
