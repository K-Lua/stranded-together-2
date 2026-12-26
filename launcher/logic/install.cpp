#include "install.hpp"

#include <windows.h>

namespace st2 {
namespace {
constexpr wchar_t kDll[] = L"winhttp.dll";
constexpr std::uint64_t kMaxDll = 256u << 20;

// winhttp.dll.before-st2, or -2, -3... The newest kept one has the highest number.
fs::path Kept(const fs::path& game_dir, int n) {
    return game_dir / (std::wstring(kDll) + L".before-st2" + (n > 1 ? L"-" + std::to_wstring(n) : L""));
}
int KeptCount(const fs::path& game_dir) {
    int n = 0;
    std::error_code ec;
    while (fs::exists(Kept(game_dir, n + 1), ec)) ++n;
    return n;
}
std::string CannotWrite(const char* what) {
    const std::string why = LastErrorText();
    return std::string(what) + " Close the game if it is still running, then try again. " + why;
}
}  // namespace

bool IsOurs(const fs::path& dll) {
    const auto data = ReadFile(dll, kMaxDll);
    static constexpr std::string_view kWideName("S\0T\0" "2\0_\0D\0I\0R\0", 14);
    return data && data->find(kWideName) != data->npos;
}

ModFile CheckModFile(const fs::path& shipped, const fs::path& game_dir) {
    const fs::path there = game_dir / kDll;
    std::error_code ec;
    if (!fs::exists(there, ec)) return ModFile::missing;
    const auto a = ReadFile(shipped, kMaxDll), b = ReadFile(there, kMaxDll);
    if (a && b && *a == *b) return ModFile::current;
    return IsOurs(there) ? ModFile::old : ModFile::foreign;
}

bool CopyIfDifferent(const fs::path& from, const fs::path& to) {
    const auto a = ReadFile(from, kMaxDll);
    if (!a) return false;
    const auto b = ReadFile(to, kMaxDll);
    return (b && *a == *b) || WriteFile(to, *a);
}

bool Install(const fs::path& shipped, const fs::path& game_dir, bool replace_foreign, std::string& error) {
    const fs::path there = game_dir / kDll;
    const ModFile now = CheckModFile(shipped, game_dir);
    if (now == ModFile::current) return true;
    if (now == ModFile::foreign) {
        if (!replace_foreign) { error = "Another winhttp.dll is in the game folder."; return false; }
        if (!MoveFileExW(there.c_str(), Kept(game_dir, KeptCount(game_dir) + 1).c_str(), 0)) {
            error = CannotWrite("The other winhttp.dll could not be moved aside.");
            return false;
        }
    }
    if (CopyIfDifferent(shipped, there)) return true;
    error = CannotWrite("The mod's winhttp.dll could not be copied into the game folder.");
    if (now == ModFile::foreign) MoveFileExW(Kept(game_dir, KeptCount(game_dir)).c_str(), there.c_str(), 0);
    return false;
}

bool Uninstall(const fs::path& game_dir, std::string& error) {
    const fs::path there = game_dir / kDll;
    std::error_code ec;
    if (fs::exists(there, ec)) {
        if (!ReadFile(there, kMaxDll)) { error = CannotWrite("winhttp.dll in the game folder could not be read."); return false; }
        if (!IsOurs(there)) return true;
        if (!DeleteFileW(there.c_str())) { error = CannotWrite("winhttp.dll could not be removed from the game folder."); return false; }
    }
    if (const int n = KeptCount(game_dir); n && !MoveFileExW(Kept(game_dir, n).c_str(), there.c_str(), 0)) {
        error = CannotWrite("The winhttp.dll that was there before could not be put back.");
        return false;
    }
    return true;
}

} // namespace st2
