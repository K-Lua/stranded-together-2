// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "backup.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <set>

namespace st2 {
namespace {
constexpr wchar_t kNote[] = L"backup.txt", kUnfinished[] = L".unfinished";
constexpr char kFirstLine[] = "A copy of your own saves, made by Stranded Together 2 before you hosted.";

// "2026-12-26 14.05.33": sorts by time.
bool IsStamp(std::wstring_view s) {
    constexpr std::wstring_view form = L"0000-00-00 00.00.00";
    return s.size() == form.size() && std::equal(s.begin(), s.end(), form.begin(), [](wchar_t c, wchar_t f) { return f == L'0' ? c >= L'0' && c <= L'9' : c == f; });
}
std::wstring Stamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t b[32];
    swprintf_s(b, L"%04d-%02d-%02d %02d.%02d.%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    return b;
}
bool Ours(const fs::path& dir) {
    std::error_code ec;
    return IsStamp(dir.filename().native()) && fs::is_directory(fs::symlink_status(dir, ec)) && ReadFile(dir / kNote, 64u << 10).value_or("").starts_with(kFirstLine);
}
std::vector<fs::path> All(const fs::path& backups) {
    std::vector<fs::path> out;
    for (const fs::path& p : FilesIn(backups)) if (Ours(p)) out.push_back(p);
    std::ranges::sort(out);
    return out;
}

struct Entry {
    std::uintmax_t size;
    fs::file_time_type time;
    bool operator==(const Entry& o) const { return size == o.size && std::chrono::abs(time - o.time) < std::chrono::seconds(3); }      // some disks round
};
using Tree = std::map<fs::path, Entry>;        // by the path below the folder
// What is in the account folders (17 digits). The game's log lies beside them and changes with every start.
bool Read(const fs::path& dir, Tree& tree) {
    std::error_code ec;
    for (const fs::path& account : FilesIn(dir)) {
        const std::wstring name = account.filename().native();
        if (name.size() != 17 || name.find_first_not_of(L"0123456789") != name.npos) continue;
        fs::recursive_directory_iterator it(account, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec) || ec) { if (ec) return false; continue; }
            const auto size = it->file_size(ec);
            if (ec) return false;
            const auto time = it->last_write_time(ec);
            if (ec) return false;
            tree[fs::path(name) / it->path().lexically_relative(account)] = {size, time};
        }
        if (ec) return false;
    }
    return true;
}
// The game writes its profile and options in every run, Steam its own note: a copy is made for the saves. All other files count, whatever a game update calls them.
Tree Saves(Tree t) {
    std::erase_if(t, [](const auto& f) {
        const std::string name = Lower(PathText(f.first.filename()));
        return name == "profile.dat" || name == "steam_autocloud.vdf" || name.ends_with(".cfg");
    });
    return t;
}
}  // namespace

std::vector<bool> BackupsToDrop(const std::vector<std::wstring>& names) {
    std::vector<bool> drop(names.size());
    std::set<std::wstring> days;
    for (std::size_t i = names.size(); i-- > 1;) {
        const bool last_of_day = days.insert(names[i].substr(0, 10)).second;
        drop[i] = names.size() - i > kBackupsKept && !(last_of_day && days.size() <= kBackupDays);
    }
    return drop;
}

Backup NewestBackup(const fs::path& backups) {
    const auto all = All(LongPath(backups));
    if (all.empty()) return {};
    Backup b{backups / all.back().filename(), 0};
    std::error_code ec;
    const auto t = fs::last_write_time(all.back() / kNote, ec);
    if (!ec) b.made_ms = UnixMs(t);
    return b;
}

bool BackUp(const fs::path& saves_folder, const fs::path& backups_folder, std::string& error, BackupWatch* watch) {
    const fs::path saves = LongPath(saves_folder), backups = LongPath(backups_folder);
    std::error_code ec;
    Tree now, before;
    if (!Read(saves, now)) { error = "Your save folder could not be read. " + LastErrorText(); return false; }
    if (now.empty()) return true;
    const auto all = All(backups);
    if (!all.empty() && Read(all.back(), before) && Saves(before) == Saves(now)) return true;

    for (const fs::path& p : FilesIn(backups))      // left by a start that was cut off
        if (p.extension() == kUnfinished && IsStamp(p.stem().native())) fs::remove_all(p, ec);
    const fs::path done = backups / Stamp(), work = done.native() + kUnfinished;
    ec.clear();
    const auto give_up = [&](const std::string& what) {
        if (ec) SetLastError(static_cast<DWORD>(ec.value()));
        error = what + " " + LastErrorText();
        fs::remove_all(work, ec);
        return false;
    };
    fs::create_directories(work, ec);
    if (ec) return give_up("The folder for the copy could not be made.");
    if (watch) watch->total = static_cast<int>(now.size());
    for (const auto& [path, entry] : now) {
        if (watch && watch->stop) {
            error.clear();
            fs::remove_all(work, ec);
            return false;
        }
        fs::create_directories((work / path).parent_path(), ec);
        if (!ec) fs::copy_file(saves / path, work / path, ec);
        if (!ec) fs::last_write_time(work / path, entry.time, ec);
        if (ec) return give_up("\"" + PathText(path.filename()) + "\" could not be copied.");
        if (watch) ++watch->done;
    }
    if (!WriteFile(work / kNote, std::string(kFirstLine) + "\r\n\r\nTo go back to it:\r\n1. Close the game.\r\n2. Open this folder: " + PathText(saves_folder) +
                                 "\r\n3. Move the folder with the long number out of it, for example to the desktop. Do not copy over it: newer saves would stay in between.\r\n"
                                 "4. Copy the folder with the long number from here to there. If there are several, each belongs to another Steam account: move and copy only yours.\r\n"
                                 "5. When you host again, choose \"Its main menu\" in the launcher and take Continue or Load Game there, not \"Continue the session\": that is the mod's own, newer save.\r\n"
                                 "If Steam asks which saves to keep, choose the ones on this PC.\r\n")) return give_up("The copy could not be finished.");
    fs::rename(work, done, ec);
    if (ec) return give_up("The copy could not be finished.");
    const auto have = All(backups);
    std::vector<std::wstring> names;
    for (const fs::path& p : have) names.push_back(p.filename().native());
    const auto drop = BackupsToDrop(names);
    for (std::size_t i = 0; i < have.size(); ++i) if (drop[i] && have[i] != done) fs::remove_all(have[i], ec);      // `done` is not the last one after the clock was put back
    return true;
}

} // namespace st2
