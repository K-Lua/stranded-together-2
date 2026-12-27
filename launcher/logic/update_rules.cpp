// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "update_rules.hpp"

#include <algorithm>
#include <cstring>

#include "json.hpp"
#include "session.hpp"

namespace st2 {
namespace {
bool Digits(std::string_view s) { return !s.empty() && std::ranges::all_of(s, [](char c) { return c >= '0' && c <= '9'; }); }
bool Hex(std::string_view s) { return std::ranges::all_of(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }); }
}  // namespace

Source GitHub() {
    return {"https://api.github.com/repos/TrollTaylor/stranded-together-2/releases?per_page=20", std::string(kReleases) + "/download/"};
}
std::string ZipAddress(const Source& from, const std::string& version) { return from.download + "v" + version + "/StrandedTogether2-" + version + ".zip"; }
std::string PageAddress(const std::string& version) { return version.empty() ? kReleases : std::string(kReleases) + "/tag/v" + version; }

bool ValidVersion(std::string_view v) {
    for (int part = 0; part < 3; ++part) {
        const std::size_t end = part < 2 ? v.find('.') : v.size();
        if (end == v.npos) return false;
        const std::string_view n = v.substr(0, end);
        if (!Digits(n) || n.size() > 5 || (n.size() > 1 && n[0] == '0')) return false;
        v.remove_prefix(std::min(end + 1, v.size()));
    }
    return true;
}

std::optional<Feed> ReadFeed(std::string_view json, const Source& from) {
    const auto list = ParseJson(json);
    if (!list || !list->Is(Json::Type::array)) return std::nullopt;
    Feed feed;
    for (const Json& r : list->items) {
        const Json &draft = r["draft"], &pre = r["prerelease"];
        const std::string tag = r["tag_name"].Str();
        if (!draft.Is(Json::Type::boolean) || draft.boolean || !pre.Is(Json::Type::boolean) || pre.boolean) continue;
        if (!tag.starts_with('v') || !ValidVersion(std::string_view(tag).substr(1))) continue;
        Release release{tag.substr(1), "", 0};
        const auto refuse = [&] { if (feed.refused.empty() || CompareVersions(release.version, feed.refused) > 0) feed.refused = release.version; };
        const std::string address = ZipAddress(from, release.version), name = address.substr(address.rfind('/') + 1);
        const Json* zip = nullptr;
        int named = 0;
        for (const Json& a : r["assets"].items) if (a["name"].Str() == name) { zip = &a; ++named; }
        if (named != 1 || (*zip)["state"].Str() != "uploaded" || (*zip)["browser_download_url"].Str() != address) { refuse(); continue; }
        const std::string digest = (*zip)["digest"].Str();
        const double size = (*zip)["size"].Num();
        if (digest.size() != 7 + 64 || !digest.starts_with("sha256:") || !Hex(std::string_view(digest).substr(7))) { refuse(); continue; }
        if (!(size >= 1 && size <= static_cast<double>(kZipPacked))) { refuse(); continue; }
        release.sha256 = digest.substr(7);
        release.size = static_cast<std::uint64_t>(size);
        feed.all.push_back(std::move(release));
    }
    feed.usable = list->items.empty() || !feed.all.empty();
    return feed;
}

const Release* Pick(const std::vector<Release>& all, std::string_view own, std::string_view wanted) {
    const Release* best = nullptr;
    for (const Release& r : all) {
        if (CompareVersions(r.version, own) <= 0 || (!wanted.empty() && r.version != wanted)) continue;
        if (!best || CompareVersions(r.version, best->version) > 0) best = &r;
    }
    return best;
}

bool OurFile(std::string_view name) {
    if (name == kExeName || name == kDllName) return true;
    if (!name.starts_with(kTexts) || !name.ends_with(".txt")) return false;
    name.remove_prefix(sizeof kTexts - 1);
    return name.size() > 4 && std::ranges::all_of(name, [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'; });
}

std::string CheckContents(const ZipReader& zip) {
    bool exe = false, dll = false;
    for (const ZipEntry& e : zip.entries()) {
        if (!OurFile(e.name)) return "a file that does not belong there";
        exe |= e.name == kExeName;
        dll |= e.name == kDllName;
    }
    return !exe ? "no launcher" : !dll ? "no winhttp.dll" : "";
}

bool Program64(std::string_view f) {
    std::uint32_t at = 0;
    if (f.size() < 64 || !f.starts_with("MZ")) return false;
    std::memcpy(&at, f.data() + 60, 4);
    return at < f.size() - 6 && f.substr(at, 6) == std::string_view("PE\0\0\x64\x86", 6);
}

Rest Decide(bool journal, std::string_view from, std::string_view to, std::string_view own) {
    if (!journal) return Rest::none;
    return own == to ? Rest::finish : own == from ? Rest::undo : Rest::foreign;     // the launcher moves last: when it is the new one, all is in
}

} // namespace st2
