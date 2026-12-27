// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "modfile.hpp"

#include <windows.h>

#include <vector>

namespace st2 {
namespace {
std::string VersionText(const std::vector<std::uint8_t>& info, const wchar_t* name) {
    void* text = nullptr;
    UINT n = 0;
    if (!VerQueryValueW(info.data(), (std::wstring(L"\\StringFileInfo\\040904b0\\") + name).c_str(), &text, &n) || !n) return "";
    return Utf8(static_cast<const wchar_t*>(text));
}
// 0.1.0 had no version information. It reads the ST2_DIR variable, which nobody else's file does.
bool IsFirstVersion(const std::string& data) {
    static constexpr std::string_view kName("S\0T\0" "2\0_\0D\0I\0R\0", 14);
    return data.find(kName) != data.npos;
}
}  // namespace

OwnFile ReadOwnFile(const fs::path& file) {
    DWORD unused;
    std::vector<std::uint8_t> info(GetFileVersionInfoSizeW(file.c_str(), &unused));
    if (info.empty() || !GetFileVersionInfoW(file.c_str(), 0, static_cast<DWORD>(info.size()), info.data()) || VersionText(info, L"ProductName") != "Stranded Together 2") return {};
    return {VersionText(info, L"OriginalFilename"), VersionText(info, L"ProductVersion")};
}

ModDll ReadModDll(const fs::path& dll, const std::string& version) {
    std::error_code ec;
    if (!fs::exists(dll, ec) && !ec) return {};
    if (const std::string theirs = ReadOwnFile(dll).version; !theirs.empty()) return {theirs == version ? ModFile::ours : ModFile::other_version, theirs};
    const auto data = ReadFile(dll);
    if (!data) return {ModFile::unreadable, ""};
    return IsFirstVersion(*data) ? ModDll{ModFile::other_version, "0.1.0"} : ModDll{ModFile::foreign, ""};
}

} // namespace st2
