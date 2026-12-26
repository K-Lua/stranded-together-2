// winhttp.dll in the game's folder. The game loads it instead of Windows' own; every call goes on to the real one. It loads the mod
// only when the launcher (or a test run) started the game, or Steam did for an accepted invitation: a normal start is untouched.
#include <windows.h>

#include <cstdio>
#include <cwchar>

#pragma comment(linker, "/ignore:4104")
#include "forwards.inc"

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    wchar_t exe[MAX_PATH * 2]{};
    GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe) - 1);
    const wchar_t* name = wcsrchr(exe, L'\\');
    if (!name || _wcsicmp(name + 1, L"DS2.exe") != 0) return TRUE;
    wchar_t dir[MAX_PATH * 2]{}, dll[MAX_PATH * 2]{};
    DWORD n = GetEnvironmentVariableW(L"ST2_DIR", dir, ARRAYSIZE(dir));
    if ((!n || n >= ARRAYSIZE(dir)) && wcsstr(GetCommandLineW(), L"+st2_join")) {
        n = ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\StrandedTogether2", dir, ARRAYSIZE(dir));
        SetEnvironmentVariableW(L"ST2_DIR", dir);
    }
    if (!n || n >= ARRAYSIZE(dir)) return TRUE;
    n = GetEnvironmentVariableW(L"ST2_DLL", dll, ARRAYSIZE(dll));
    if (!n || n >= ARRAYSIZE(dll)) {
        if (wcslen(dir) + 9 > ARRAYSIZE(dll)) return TRUE;
        wcscpy_s(dll, dir);
        wcscat_s(dll, L"\\st2.dll");
    }
    if (!LoadLibraryExW(dll, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) {
        wchar_t text[MAX_PATH * 3];
        swprintf_s(text, L"Stranded Together 2 could not be loaded (error %lu):\n%s\n\nThe game would start without it.", GetLastError(), dll);
        OutputDebugStringW(text);
        // Not a message box: a hidden run has nobody to press OK.
        if (!GetEnvironmentVariableW(L"ST2_QUIET", nullptr, 0)) MessageBoxW(nullptr, text, L"Stranded Together 2", MB_ICONWARNING);
    }
    return TRUE;
}
