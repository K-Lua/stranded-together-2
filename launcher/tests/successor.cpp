// Stands in for the launcher of the next version. ST2_SUCCESSOR says what it does: "sign" like a good one, "hang", else it ends at once.
#include <windows.h>

#include <cwchar>
#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR line, int) {
    wchar_t what[16]{};
    GetEnvironmentVariableW(L"ST2_SUCCESSOR", what, 16);
    if (!wcscmp(what, L"hang")) { Sleep(60000); return 0; }
    if (wcscmp(what, L"sign") || wcsncmp(line, L"--updated ", 10)) return 7;
    const HANDLE sign = OpenEventW(EVENT_MODIFY_STATE, FALSE, (std::wstring(L"Local\\st2-launcher-updated-") + (line + 10)).c_str());
    if (!sign) return 8;
    SetEvent(sign);
    return 0;
}
