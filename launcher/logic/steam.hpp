// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What Steam's own files say: where the game is, which build it is, who is logged in. Nothing here writes.
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util.hpp"

namespace st2 {

inline constexpr char kAppId[] = "3280350";
inline constexpr char kKnownBuild[] = "23923251";         // the game build the mod was made for
inline constexpr wchar_t kGameExe[] = L"DS2.exe";
inline constexpr std::uint64_t kSteamIdBase = 76561197960265728ull;

// Valve's text format: "key" "value" and "key" { ... }.
struct Vdf {
    std::string value;
    std::vector<std::pair<std::string, Vdf>> children;
    const Vdf* Find(std::string_view key) const;           // without case
    std::string Get(std::string_view key) const;
};
Vdf ParseVdf(std::string_view text);

struct Game {
    fs::path dir;                // empty: not found
    fs::path exe;
    std::string build;           // empty: Steam's file about the game could not be read
    bool updating = false;       // Steam has an update for it, or is in the middle of one
};
// Every library is asked for the game's manifest. The list of apps inside libraryfolders.vdf is not used: it can be out of date.
std::vector<fs::path> SteamLibraries(const fs::path& steam);
Game FindGame(const fs::path& steam);
Game GameAt(const fs::path& dir);                         // the game in this very folder; empty dir: none

// Starts the game with the mod: only a game that is given `instance` as ST2_DIR has it. As StartProgram.
std::uint32_t StartGame(const fs::path& exe, const fs::path& instance, void** keep = nullptr);

struct Account { std::uint64_t id = 0; std::string name; };
// The account that is logged in: `active` (the low half of a SteamID64, from the registry) if Steam knows it, else the latest login.
Account FindAccount(const fs::path& steam, std::uint32_t active);

struct Steam {
    fs::path dir;
    bool running = false, logged_in = false;
    Account account;
};
Steam ReadSteam();

} // namespace st2
