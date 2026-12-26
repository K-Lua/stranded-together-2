#pragma once
// The one file we put into the game's folder: winhttp.dll.
#include <string>

#include "util.hpp"

namespace st2 {

enum class ModFile {
    missing,    // the game is untouched
    current,    // ours, the same as the one we bring
    old,        // ours, from another version
    foreign,    // somebody else's: never replaced without asking
};
bool IsOurs(const fs::path& dll);                                    // it reads the ST2_DIR variable: only ours does
ModFile CheckModFile(const fs::path& shipped, const fs::path& game_dir);

// Copies `shipped` into the game's folder when it is missing or different. A foreign file is only replaced with `replace_foreign`,
// and kept beside it as winhttp.dll.before-st2. False: `error` has a sentence for the player.
bool Install(const fs::path& shipped, const fs::path& game_dir, bool replace_foreign, std::string& error);
// Deletes our file and puts a kept foreign one back. A foreign winhttp.dll that is there now is left alone.
bool Uninstall(const fs::path& game_dir, std::string& error);

// Copies a file when the target is missing or different.
bool CopyIfDifferent(const fs::path& from, const fs::path& to);

} // namespace st2
