// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The files of session_save.hpp on the disk, for the mod and the launcher. `saves`: the folder <ST2_DIR>\saves.
#include <windows.h>

#include <filesystem>

#include "../core/crypto.hpp"
#include "session_save.hpp"

namespace st2::kept {

namespace fs = std::filesystem;
using Body = std::vector<std::uint8_t>;

// The account's mark. One cannot see the account in it, and nothing else than files is named by it.
inline u64 Owner(u64 steam_id) {
    if (!steam_id) return 0;
    const std::string text = "Stranded Together 2 saves " + std::to_string(steam_id);
    std::uint8_t out[kSha256Size];
    Sha256Digest(text.data(), text.size(), out);
    u64 v = 0;
    std::memcpy(&v, out, sizeof v);
    return v ? v : 1;
}
inline fs::path FolderOf(const fs::path& saves, u64 owner) { wchar_t b[20]; swprintf_s(b, L"%016llx", static_cast<unsigned long long>(owner)); return saves / b; }
inline fs::path PathOf(const fs::path& saves, u64 owner, int n, bool old) { return (old ? saves : FolderOf(saves, owner)) / (L"session" + std::to_wstring(n) + L".st2"); }

struct Handle {
    HANDLE h;
    explicit Handle(HANDLE x) : h(x) {}
    Handle(const Handle&) = delete;
    ~Handle() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    explicit operator bool() const { return h != INVALID_HANDLE_VALUE; }
};
// What is there. body: gets what follows the head. Without `whole` only the head is looked at.
inline File Look(const fs::path& saves, u64 owner, int n, bool old, Body* body = nullptr, bool whole = true) {
    File f;
    f.n = n;
    f.old = old;
    const Handle in(CreateFileW(PathOf(saves, owner, n, old).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!in) {
        const DWORD why = GetLastError();
        f.is = why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND ? Is::none : Is::busy;
        return f;
    }
    f.is = Is::busy;
    LARGE_INTEGER size{};
    FILETIME time{};
    DWORD have = 0;
    if (!GetFileSizeEx(in.h, &size) || !GetFileTime(in.h, nullptr, nullptr, &time) || !::ReadFile(in.h, &f.head, sizeof f.head, &have, nullptr)) return f;
    f.size = static_cast<u64>(size.QuadPart);
    f.time = static_cast<u64>(time.dwHighDateTime) << 32 | time.dwLowDateTime;
    f.is = Judge(f.head, have, f.size, old, owner);
    if (old) { Head h; std::memcpy(static_cast<void*>(&h), &f.head, kOldHead); f.head = h; }
    if (f.is != Is::good || !whole) return f;
    if (f.head.bytes > 64u << 20) { f.is = Is::damaged; return f; }
    Body data(static_cast<std::size_t>(f.head.bytes));
    LARGE_INTEGER at{};
    at.QuadPart = static_cast<LONGLONG>(old ? kOldHead : sizeof(Head));
    if (!SetFilePointerEx(in.h, at, nullptr, FILE_BEGIN) || !::ReadFile(in.h, data.data(), static_cast<DWORD>(data.size()), &have, nullptr)) { f.is = Is::busy; return f; }
    if (have != data.size() || (!old && Sum(f.head, data.data(), data.size()) != f.head.sum)) f.is = Is::damaged;
    if (body) *body = std::move(data);
    return f;
}
// All files of an account, and those of 0.1.0. seen: the last answer; what did not change since then is not read again.
inline std::vector<File> List(const fs::path& saves, u64 owner, bool whole = true, const std::vector<File>* seen = nullptr) {
    std::vector<File> all;
    const auto add = [&](int n, bool old) {
        File f = Look(saves, owner, n, old, nullptr, false);
        if (f.is == Is::none) return;
        if (f.is == Is::good && whole) {
            const File* same = nullptr;
            if (seen) for (const File& s : *seen) if (s.n == n && s.old == old && s.size == f.size && s.time == f.time && s.is != Is::busy && !std::memcmp(&s.head, &f.head, sizeof f.head)) same = &s;
            f = same ? *same : Look(saves, owner, n, old);
        }
        if (f.is != Is::none) all.push_back(f);
    };
    if (owner) for (int n = 0; n < kNumbers; ++n) add(n, false);
    for (int n = 0; n < kOldFiles; ++n) add(n, true);
    return all;
}

// All of it to another name, down to the disk, and only then into its place: whatever ends in between, a whole file is there.
inline bool WriteWhole(const fs::path& path, std::initializer_list<std::string_view> parts) {
    const fs::path tmp = path.native() + L".tmp";
    const bool written = [&] {
        const Handle out(CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!out) return false;
        for (const std::string_view p : parts) {
            DWORD done = 0;
            if (!::WriteFile(out.h, p.data(), static_cast<DWORD>(p.size()), &done, nullptr) || done != p.size()) return false;
        }
        return FlushFileBuffers(out.h) != 0;
    }();
    if (written && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(tmp.c_str());
    return false;
}
// Writes a state: over the file it goes on from, else into a new one. head: bytes, sum and owner are filled in here. The number of the
// file, or -1.
inline int Store(const fs::path& saves, u64 owner, const Now& now, Head& head, std::string_view body) {
    if (!owner || now.spot) return -1;
    std::error_code ec;
    fs::create_directories(FolderOf(saves, owner), ec);
    head.owner = owner;
    head.line = now.line;
    head.bytes = body.size();
    std::vector<File> files = List(saves, owner, false);
    for (const File& f : files) if (Fine(f)) head.order = std::max(head.order, f.head.order + 1);      // another PC with the same folder
    head.sum = Sum(head, body.data(), body.size());
    const auto write = [&](int n) { return WriteWhole(PathOf(saves, owner, n, false), {{reinterpret_cast<const char*>(&head), sizeof head}, body}); };
    const int over = Place(files, now);
    int n = -1;
    if (over >= 0 && write(files[static_cast<std::size_t>(over)].n)) n = files[static_cast<std::size_t>(over)].n;
    // Nothing to go over, or somebody holds that file just now.
    for (int i = 0; n < 0 && i < kNumbers; ++i) {
        if (std::ranges::any_of(files, [i](const File& f) { return !f.old && f.n == i; })) continue;
        if (!write(i)) return -1;
        n = i;
    }
    if (n < 0) return -1;
    files = List(saves, owner);
    if (const int drop = TooMany(files); drop >= 0) fs::remove(PathOf(saves, owner, files[static_cast<std::size_t>(drop)].n, false), ec);
    return n;
}

inline Journal ReadJournal(const fs::path& saves, u64 owner) {
    const Handle in(CreateFileW((FolderOf(saves, owner) / L"game.txt").c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
    std::string text(1u << 18, '\0');
    DWORD have = 0;
    if (!in || !::ReadFile(in.h, text.data(), static_cast<DWORD>(text.size()), &have, nullptr)) return {};
    text.resize(have);
    return Journal::Parse(text);
}
inline bool WriteJournal(const fs::path& saves, u64 owner, const Journal& j) {
    std::error_code ec;
    fs::create_directories(FolderOf(saves, owner), ec);
    return WriteWhole(FolderOf(saves, owner) / L"game.txt", {j.Text()});
}

} // namespace st2::kept
