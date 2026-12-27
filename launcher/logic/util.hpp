// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Small helpers: UTF-8 and paths, reading and replacing files.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace st2 {
namespace fs = std::filesystem;

std::string Utf8(std::wstring_view w);
std::wstring Wide(std::string_view s);
inline std::string PathText(const fs::path& p) { return Utf8(p.native()); }

std::string Trim(std::string_view s);
std::string Lower(std::string_view s);                        // ASCII only
bool SameText(std::string_view a, std::string_view b);        // without case, ASCII only

// The files we read may be open in the game: everything is shared.
std::optional<std::string> ReadFile(const fs::path& p, std::uint64_t max_bytes = 64u << 20);
// The last `bytes` of a file (a long log), from the start of a line.
std::optional<std::string> ReadTail(const fs::path& p, std::uint64_t bytes);
// Writes a new file and puts it in the place of the old one, so that nobody ever reads half a file.
bool WriteFile(const fs::path& p, std::string_view data);
// What is in a folder; empty when it cannot be read.
std::vector<fs::path> FilesIn(const fs::path& dir);
// The same place written so that Windows' limit of 260 letters does not count.
fs::path LongPath(const fs::path& p);
std::int64_t UnixMs();
std::int64_t UnixMs(fs::file_time_type t);
// "Windows says: access denied." for the last failed call.
std::string LastErrorText();

} // namespace st2
