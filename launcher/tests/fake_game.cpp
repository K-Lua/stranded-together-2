// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// Stands in for the game: writes down how it was started, reports a status like the mod does, waits, and ends.
//   ST2_FAKE_MS: how long it runs.  The role in the status is the one of st2.ini.
#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

int wmain() {
    const wchar_t* dir = _wgetenv(L"ST2_DIR");
    if (!dir) return 1;
    const std::filesystem::path d(dir);
    std::wofstream(d / L"started.txt", std::ios::binary) << GetCommandLineW() << L'\n' << dir << L'\n' << _wgetenv(L"SteamAppId") << L'\n'
                                       << _wgetenv(L"SteamGameId") << L'\n' << std::filesystem::current_path().native() << L'\n';
    Sleep(300);
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    std::string ini;
    std::getline(std::ifstream(d / L"st2.ini"), ini, '\0');
    std::ofstream(d / L"status.json") << "{\"v\":1,\"pid\":" << GetCurrentProcessId() << ",\"t\":" << now << ",\"role\":\"" << (ini.find("role=host") != ini.npos ? "host" : "guest") << "\",\"state\":\"joining\",\"players\":[]}";
    const wchar_t* ms = _wgetenv(L"ST2_FAKE_MS");
    Sleep(ms ? _wtoi(ms) : 1000);
    return 0;
}
