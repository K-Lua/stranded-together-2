// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Reads a zip that is in memory: the download of a new version. Small on purpose: what our own zips do not have is refused.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace st2 {

inline constexpr std::size_t kZipEntries = 32, kZipPacked = 32u << 20, kZipUnpacked = 64u << 20;

std::uint32_t Crc32(std::string_view data);
// Raw deflate. False: damaged, or more than `max` bytes would come out.
bool Inflate(std::string_view packed, std::size_t max, std::string& out);

struct ZipEntry {
    std::string name;                   // with '/', and safe to make below a folder
    std::uint16_t method = 0;           // 0 stored, 8 deflated
    std::uint32_t crc = 0, packed = 0, size = 0, at = 0;
};
class ZipReader {
public:
    // Empty: fine, else what is wrong with it (for the log). Refuses unsafe names, two names that differ only in case, encryption and zip64.
    std::string Open(std::string zip);
    const std::vector<ZipEntry>& entries() const { return entries_; }
    bool Extract(const ZipEntry& e, std::string& out) const;      // size and checksum have to be right

private:
    std::string zip_;
    std::size_t directory_ = 0;
    std::vector<ZipEntry> entries_;
};

} // namespace st2
