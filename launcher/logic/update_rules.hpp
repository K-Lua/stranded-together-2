// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What the launcher believes of the list of releases and of a zip. Only rules: no network, no files.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "zip.hpp"

namespace st2 {

inline constexpr char kExeName[] = "StrandedTogether2.exe", kDllName[] = "winhttp.dll", kTexts[] = "stranded_together_2/";
inline constexpr char kReleases[] = "https://github.com/TrollTaylor/stranded-together-2/releases";

struct Source { std::string feed, download; };                          // where the list is, and what the address of a zip begins with
Source GitHub();
std::string ZipAddress(const Source& from, const std::string& version);
std::string PageAddress(const std::string& version);                    // for people; empty: all releases

struct Release { std::string version, sha256; std::uint64_t size = 0; };
struct Feed {
    std::vector<Release> all;
    bool usable = true;                                                 // false: there are releases, but none that we could take
    std::string refused;                                                // the highest version that is published, but not in a way that we take
};
bool ValidVersion(std::string_view v);                                  // "0.2.1": three plain numbers of up to 5 digits
// Takes only releases that are exactly as we publish them. nullopt: this is not a list of releases.
std::optional<Feed> ReadFeed(std::string_view json, const Source& from);
// The highest version, or exactly the wanted one. Never our own or an older one.
const Release* Pick(const std::vector<Release>& all, std::string_view own, std::string_view wanted = {});

bool OurFile(std::string_view name);                                    // the exe, the dll, or stranded_together_2/<one name>.txt
std::string CheckContents(const ZipReader& zip);                        // empty: fine
bool Program64(std::string_view file);                                  // an exe or dll for 64 bit

// What an update that did not end itself needs, by its journal.
enum class Rest { none, finish, undo, foreign };
Rest Decide(bool journal, std::string_view from, std::string_view to, std::string_view own);

} // namespace st2
