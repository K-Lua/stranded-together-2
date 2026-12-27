// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The mod itself is one file beside the launcher, winhttp.dll. The player puts it there; the launcher only reads what it is.
#include <string>

#include "util.hpp"

namespace st2 {

enum class ModFile {
    missing,
    ours,           // and of the launcher's version
    other_version,  // ours, from another version
    foreign,        // somebody else's: another mod uses the same name
    unreadable,     // it is there, but Windows or a scanner does not let us look at it
};
struct ModDll { ModFile what = ModFile::missing; std::string version; };
// The version information of a program of this mod. Empty: it is not one, or cannot be read.
struct OwnFile { std::string name, version; };
OwnFile ReadOwnFile(const fs::path& file);
ModDll ReadModDll(const fs::path& dll, const std::string& version);

} // namespace st2
