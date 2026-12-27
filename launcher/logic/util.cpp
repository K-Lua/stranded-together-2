// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "util.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>

namespace st2 {

std::string Utf8(std::wstring_view w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Wide(std::string_view s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string Trim(std::string_view s) {
    const auto blank = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && blank(s.front())) s.remove_prefix(1);
    while (!s.empty() && blank(s.back())) s.remove_suffix(1);
    return std::string(s);
}

std::string Lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return r;
}

bool SameText(std::string_view a, std::string_view b) { return a.size() == b.size() && Lower(a) == Lower(b); }

static std::optional<std::string> ReadFrom(const fs::path& p, std::uint64_t max_bytes, bool tail) {
    const HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return std::nullopt;
    LARGE_INTEGER size{};
    std::optional<std::string> out;
    if (GetFileSizeEx(h, &size) && (tail || static_cast<std::uint64_t>(size.QuadPart) <= max_bytes)) {
        const std::uint64_t n = std::min<std::uint64_t>(size.QuadPart, max_bytes);
        LARGE_INTEGER from{};
        from.QuadPart = size.QuadPart - static_cast<LONGLONG>(n);
        SetFilePointerEx(h, from, nullptr, FILE_BEGIN);
        out.emplace(static_cast<std::size_t>(n), '\0');
        DWORD got = 0;
        if (!::ReadFile(h, out->data(), static_cast<DWORD>(n), &got, nullptr)) out.reset();
        else {
            out->resize(got);
            if (from.QuadPart > 0) out->erase(0, out->find('\n') + 1);     // no half line, and no half join code in it
        }
    }
    CloseHandle(h);
    return out;
}

std::optional<std::string> ReadFile(const fs::path& p, std::uint64_t max_bytes) { return ReadFrom(p, max_bytes, false); }
std::optional<std::string> ReadTail(const fs::path& p, std::uint64_t bytes) { return ReadFrom(p, bytes, true); }

bool WriteFile(const fs::path& p, std::string_view data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    const fs::path tmp = p.native() + L".new";
    const HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool written = ::WriteFile(h, data.data(), static_cast<DWORD>(data.size()), &put, nullptr) && put == data.size();
    CloseHandle(h);
    if (written && MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    const DWORD why = GetLastError();
    DeleteFileW(tmp.c_str());
    SetLastError(why);
    return false;
}

// Not a range-for over the iterator: that throws when a folder goes away in the middle.
std::vector<fs::path> FilesIn(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) out.push_back(it->path());
    return out;
}

fs::path LongPath(const fs::path& p) {
    if (p.empty() || !p.is_absolute() || p.native().starts_with(L"\\\\")) return p;
    return L"\\\\?\\" + fs::path(p).make_preferred().native();
}

std::int64_t UnixMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
std::int64_t UnixMs(fs::file_time_type t) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::clock_cast<std::chrono::system_clock>(t).time_since_epoch()).count();
}

std::string LastErrorText() {
    wchar_t text[512]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, GetLastError(), 0, text, 512, nullptr);
    return "Windows says: " + Trim(Utf8(text));
}

} // namespace st2
