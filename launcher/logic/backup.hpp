#pragma once
// Copies of the player's own saves, made before he hosts: <game>\stranded_together_2\backups\<date time>. The saves are only read.
#include <cstdint>
#include <string>

#include "util.hpp"

namespace st2 {

inline constexpr int kBackupsKept = 5;

struct Backup {
    fs::path dir;                   // the newest complete copy; empty: there is none
    std::int64_t made_ms = 0;       // unix ms
};
Backup NewestBackup(const fs::path& backups);

// Copies the account folders of `saves` when anything in them differs from the newest copy, then deletes copies of ours beyond the newest
// kBackupsKept. True: the newest copy is as the saves are (also when there are none). False: `error` has a sentence for the player.
bool BackUp(const fs::path& saves, const fs::path& backups, std::string& error);

} // namespace st2
