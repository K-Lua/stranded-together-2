// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Copies of the player's own saves, made before he hosts: <game>\stranded_together_2\backups\<date time>. The saves are only read.
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "util.hpp"

namespace st2 {

inline constexpr std::size_t kBackupsKept = 5, kBackupDays = 7;
// Which copies may go, from their names ("2026-12-26 14.05.33"), oldest first. The newest kBackupsKept stay, the last one of each of the newest
// kBackupDays days that have one, and the oldest of all: many starts on one day must not push out the days before.
std::vector<bool> BackupsToDrop(const std::vector<std::wstring>& names);

struct Backup {
    fs::path dir;                   // the newest complete copy; empty: there is none
    std::int64_t made_ms = 0;       // unix ms
};
Backup NewestBackup(const fs::path& backups);

// What the window sees of a copy that is being made, and how it stops it.
struct BackupWatch {
    std::atomic<int> done = 0, total = 0;       // files
    std::atomic<bool> stop = false;             // looked at between two files
};

// Copies the account folders of `saves` when a save in them differs from the newest copy, then deletes the copies of ours that may go. True: the newest copy is as the saves are (also when there are none). False: `error` has a sentence for the player,
// or is empty: `watch` said stop, and nothing of the unfinished copy is left.
bool BackUp(const fs::path& saves, const fs::path& backups, std::string& error, BackupWatch* watch = nullptr);

} // namespace st2
