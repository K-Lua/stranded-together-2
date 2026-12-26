#include "platform.hpp"

#include <shlobj.h>
#include <xinput.h>

#include "hook.hpp"

namespace st2::platform {
namespace {

bind::Var<void*> g_xinput_get{"platform", "XInputGetStatePtr"};
bind::Var<u8*> g_input{"platform", "InputPtr"};
bind::Fn<bool(void* window)> WindowIsActive{"platform", "GameWindowIsActive"};
bind::Fn<int(u64 output, float volume)> SetOutputVolume{"platform", "WwiseSetOutputVolume"};
bind::Fn<bool()> WwiseReady{"platform", "WwiseIsInitialized"};
bind::Var<u8*> g_profile{"platform", "PlayerProfilePtr"};
bind::Var<u8> g_first_chance{"platform", "ReportFirstChanceFlag"};
bind::Var<u8> g_quit{"platform", "AppQuitFlag"};

constexpr char kKey[] = "Software\\KOJIMA PRODUCTIONS\\DEATH STRANDING 2 - ON THE BEACH";
constexpr wchar_t kGameFolder[] = L"\\DEATH STRANDING 2 - ON THE BEACH";
std::string g_key;             // the private settings key of a test game
std::wstring g_documents, g_appdata, g_local;

// ---------------------------------------------------------------- folders
decltype(&SHGetFolderPathW) o_folder;
HRESULT WINAPI Folder(HWND w, int csidl, HANDLE token, DWORD flags, LPWSTR path) {
    const int id = csidl & 0xFF;
    const std::wstring& to = id == CSIDL_PERSONAL ? g_documents : id == CSIDL_APPDATA ? g_appdata : g_local;
    if (id != CSIDL_PERSONAL && id != CSIDL_APPDATA && id != CSIDL_LOCAL_APPDATA) return o_folder(w, csidl, token, flags, path);
    wcscpy_s(path, MAX_PATH, to.c_str());
    Log("folder %d -> sandbox", id);
    return S_OK;
}
decltype(&SHGetKnownFolderPath) o_known;
HRESULT WINAPI KnownFolder(REFKNOWNFOLDERID id, DWORD flags, HANDLE token, PWSTR* path) {
    const std::wstring* to = id == FOLDERID_Documents ? &g_documents : id == FOLDERID_RoamingAppData ? &g_appdata : id == FOLDERID_LocalAppData ? &g_local : nullptr;
    if (!to) return o_known(id, flags, token, path);
    *path = static_cast<PWSTR>(CoTaskMemAlloc((to->size() + 1) * 2));
    if (!*path) return E_OUTOFMEMORY;
    std::memcpy(*path, to->c_str(), (to->size() + 1) * 2);
    return S_OK;
}
// Nothing the game writes may land in the user's own folders, by whatever way it found them.
decltype(&CreateFileW) o_create;
std::wstring g_real_docs, g_real_appdata;
HANDLE WINAPI CreateFileGuard(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD how, DWORD flags, HANDLE t) {
    if ((access & (GENERIC_WRITE | GENERIC_ALL | DELETE | FILE_WRITE_DATA | FILE_APPEND_DATA)) && name) {
        for (const std::wstring* r : {&g_real_docs, &g_real_appdata})
            if (!r->empty() && _wcsnicmp(name, r->c_str(), r->size()) == 0) {
                LogError("write outside the sandbox refused: %s", Utf8(name).c_str());
                SetLastError(ERROR_ACCESS_DENIED);
                return INVALID_HANDLE_VALUE;
            }
    }
    return o_create(name, access, share, sa, how, flags, t);
}

// ---------------------------------------------------------------- registry
std::string MapKey(const char* sub) {
    const std::size_t n = sizeof kKey - 1;
    if (!sub || _strnicmp(sub, kKey, n) != 0) return sub ? sub : "";
    return g_key + (sub + n);
}
decltype(&RegOpenKeyExA) o_open;
LSTATUS WINAPI RegOpen(HKEY k, LPCSTR sub, DWORD opt, REGSAM sam, PHKEY out) { return o_open(k, MapKey(sub).c_str(), opt, sam, out); }
decltype(&RegCreateKeyExA) o_createkey;
LSTATUS WINAPI RegCreate(HKEY k, LPCSTR sub, DWORD r, LPSTR cls, DWORD opt, REGSAM sam, const LPSECURITY_ATTRIBUTES sa, PHKEY out, LPDWORD disp) {
    return o_createkey(k, MapKey(sub).c_str(), r, cls, opt, sam, sa, out, disp);
}
void LowGraphics() {
    // A copy of the user's settings with the graphics turned down, under a key of this instance.
    u32 h = 2166136261u;
    for (wchar_t c : Dir()) h = (h ^ static_cast<u32>(towlower(c))) * 16777619u;
    g_key = Fmt("Software\\StrandedTogether2\\test-%08x", h);
    RegDeleteTreeA(HKEY_CURRENT_USER, g_key.c_str());
    HKEY to = nullptr;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, g_key.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &to, nullptr) != ERROR_SUCCESS) { LogError("test settings key could not be made"); g_key.clear(); return; }
    RegCopyTreeA(HKEY_CURRENT_USER, kKey, to);
    const auto put = [&](const char* sub, const char* name, DWORD v) {
        HKEY k;
        if (RegCreateKeyExA(to, sub, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
        RegSetValueExA(k, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), 4);
        RegCloseKey(k);
    };
    const DWORD w = static_cast<DWORD>(g_set.width), hgt = static_cast<DWORD>(g_set.height);
    const struct { const char* n; DWORD v; } g[] = {
        {"Version", 6}, {"Fullscreen", 0}, {"ExclusiveFullscreen", 0}, {"WindowLeft", 0}, {"WindowTop", 0}, {"WindowWidth", w}, {"WindowHeight", hgt},
        {"UserWindowWidth", w}, {"UserWindowHeight", hgt}, {"WindowMaximized", 0}, {"VSync", 0}, {"DynamicResolutionTargetFPS", 0},
        {"LatencyReductionMode", 0}, {"FrameGen", 0}, {"TextureQuality", 0}, {"TextureFiltering", 0}, {"ShadowQuality", 0}, {"ShadowResolution", 0},
        {"DOFQuality", 0}, {"MotionBlurScale", 0}, {"AmbientOcclusionQuality", 0}, {"LevelOfDetail", 0}, {"ScreenSpaceReflections", 0}, {"AA", 0},
        {"ScreenSpaceShadows", 0}, {"Lighting", 0}, {"TranslucencyQuality", 0}, {"TerrainQuality", 0}, {"CloudsQuality", 0}, {"UpscaleMethod", 0},
        {"HDR", 0}, {"IncreasedMemoryStreamingCache", 0}};
    for (const auto& e : g) put("Graphics", e.n, e.v);
    put("", "ShowLauncher", 0);
    put("", "FirstRun", 0);
    RegCloseKey(to);
    o_open = hook::Import(nullptr, "RegOpenKeyExA", &RegOpen);
    o_createkey = hook::Import(nullptr, "RegCreateKeyExA", &RegCreate);
    if (!o_open || !o_createkey) LogError("the game's registry calls were not found: test settings are not used");
}

// ---------------------------------------------------------------- servers, crash reports, the user's cloud
void* WINAPI NoConnect(void*, LPCWSTR host, WORD port, DWORD) {
    Log("offline: %s:%u refused", host ? Utf8(host).c_str() : "?", port);
    SetLastError(12029);  // ERROR_WINHTTP_CANNOT_CONNECT
    return nullptr;
}
u64 NoCrashReporter() { return 0; }

using FindInterface = void* (*)(int user, const char* version);
FindInterface o_find;
bool CloudWrite(void*, const char* name, const void*, i32) { Log("cloud write of %s dropped", name ? name : "?"); return true; }
bool CloudDelete(void*, const char*) { return true; }
void* Find(int user, const char* version) {
    void* p = o_find(user, version);
    if (p && version && std::strstr(version, "STEAMREMOTESTORAGE")) {
        // The user's Steam cloud belongs to the user's own saves: this game reads it, but changes nothing.
        static void* table[80];
        void**& vt = *static_cast<void***>(p);
        if (vt != table) {
            std::memcpy(table, vt, sizeof table);
            table[0] = reinterpret_cast<void*>(&CloudWrite);   // FileWrite
            table[5] = reinterpret_cast<void*>(&CloudDelete);  // FileForget
            table[6] = reinterpret_cast<void*>(&CloudDelete);  // FileDelete
            vt = table;
            Log("steam cloud: read only");
        }
    }
    return p;
}

// ---------------------------------------------------------------- a game nobody looks at
bool Active(void*) { return true; }
bool (*o_active)(void*);
// Windows has one mouse for all desktops: a hidden game that believes it is in front would lock the user's into its own window.
BOOL WINAPI NoClip(const RECT*) { return TRUE; }
BOOL WINAPI NoCursorPos(int, int) { return TRUE; }
UINT WINAPI NoInput(UINT n, INPUT*, int) { return n; }
BOOL WINAPI NoForeground(HWND) { return TRUE; }
void LeaveTheMouse() {
    if (!hook::Import(nullptr, "ClipCursor", &NoClip) || !hook::Import(nullptr, "SetCursorPos", &NoCursorPos) || !hook::Import(nullptr, "SetPhysicalCursorPos", &NoCursorPos) ||
        !hook::Import(nullptr, "SendInput", &NoInput) || !hook::Import(nullptr, "SetForegroundWindow", &NoForeground)) LogError("this hidden game can still take the user's mouse");
}

std::mutex g_pad_mutex;
Pad g_pad;
u64 g_pad_until = 0;
DWORD g_pad_packet = 1;
DWORD WINAPI PadState(DWORD index, XINPUT_STATE* s) {
    if (index != 0) return ERROR_DEVICE_NOT_CONNECTED;
    std::lock_guard l(g_pad_mutex);
    if (g_pad_until && NowMs() >= g_pad_until) { g_pad = {}; g_pad_until = 0; ++g_pad_packet; }
    s->dwPacketNumber = g_pad_packet;
    s->Gamepad = {g_pad.buttons, g_pad.lt, g_pad.rt, g_pad.lx, g_pad.ly, g_pad.rx, g_pad.ry};
    return ERROR_SUCCESS;
}

void MakeDirs(const std::wstring& path) { SHCreateDirectoryExW(nullptr, path.c_str(), nullptr); }
// The player's own options, keys and answers to the first-start questions, copied in once and after every change of the originals.
void CopyProfile(const std::wstring& from, const std::wstring& to) {
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || wcslen(d.cFileName) != 17) continue;
        MakeDirs(to + L"\\" + d.cFileName);
        for (const wchar_t* name : {L"\\profile.dat", L"\\game_settings.cfg", L"\\bindings.cfg"}) {
            const std::wstring a = from + L"\\" + d.cFileName + name, b = to + L"\\" + d.cFileName + name;
            WIN32_FILE_ATTRIBUTE_DATA fa, fb;
            if (!GetFileAttributesExW(a.c_str(), GetFileExInfoStandard, &fa)) continue;
            if (GetFileAttributesExW(b.c_str(), GetFileExInfoStandard, &fb) && CompareFileTime(&fb.ftLastWriteTime, &fa.ftLastWriteTime) >= 0) continue;
            CopyFileW(a.c_str(), b.c_str(), FALSE);
        }
    } while (FindNextFileW(h, &d));
    FindClose(h);
}
std::wstring Real(int csidl) {
    wchar_t p[MAX_PATH]{};
    SHGetFolderPathW(nullptr, csidl, nullptr, 0, p);
    return p;
}
}  // namespace

void Quit() { if (g_quit) *g_quit = 1; }
std::wstring RealDocuments() { return Real(CSIDL_PERSONAL) + kGameFolder; }

void Early() {
    // A crash with a mod in the process is ours to look at, not the developer's: their reporter stays out.
    hook::Import("crs-client.dll", "crs_start_handler", reinterpret_cast<void*>(&NoCrashReporter));
    if (g_set.hidden) LeaveTheMouse();
    if (g_set.role == "off" && !g_set.redirect) return;
    if (g_set.offline && !hook::Import("WINHTTP.dll", "WinHttpConnect", reinterpret_cast<void*>(&NoConnect))) LogError("the game's servers could not be blocked");
    if (g_set.redirect) {
        const std::wstring box = Dir() + L"\\sandbox";
        g_documents = box + L"\\Documents";
        g_appdata = box + L"\\AppData";
        g_local = box + L"\\LocalAppData";
        for (const std::wstring* d : {&g_documents, &g_appdata, &g_local}) MakeDirs(*d);
        g_real_docs = Real(CSIDL_PERSONAL) + kGameFolder;
        g_real_appdata = Real(CSIDL_APPDATA) + L"\\KOJIMA PRODUCTIONS";
        CopyProfile(g_real_docs, g_documents + kGameFolder);
        MakeDirs(g_local + kGameFolder);
        CopyFileW((Real(CSIDL_LOCAL_APPDATA) + kGameFolder + L"\\settings.ini").c_str(), (g_local + kGameFolder + L"\\settings.ini").c_str(), TRUE);
        o_folder = hook::Import("SHELL32.dll", "SHGetFolderPathW", &Folder);
        o_known = hook::Import("SHELL32.dll", "SHGetKnownFolderPath", &KnownFolder);
        o_create = hook::Import(nullptr, "CreateFileW", &CreateFileGuard);
        o_find = hook::Import("steam_api64.dll", "SteamInternal_FindOrCreateUserInterface", &Find);
        if (!o_folder || !o_known || !o_create || !o_find) {
            // Going on would write to the user's own saves.
            LogError("the save folder could not be redirected: the game is stopped before it touches anything");
            if (!GetEnvironmentVariableW(L"ST2_QUIET", nullptr, 0))
                MessageBoxW(nullptr, L"Stranded Together 2 could not keep your own saves apart from this session.\nThe game was stopped before it changed anything.", L"Stranded Together 2", MB_ICONERROR);
            TerminateProcess(GetCurrentProcess(), 3);
        }
    }
    if (g_set.low) LowGraphics();
}

void FirstFrame() {
    if (g_first_chance && *g_first_chance) Log("note: the game reports handled faults");
    if (g_set.hidden) hook::Install(WindowIsActive, &Active, &o_active);
    if (g_set.pad && g_xinput_get) *g_xinput_get = reinterpret_cast<void*>(&PadState);
}

void EveryFrame() {
    if (g_set.pad && g_xinput_get && *g_xinput_get != reinterpret_cast<void*>(&PadState)) *g_xinput_get = reinterpret_cast<void*>(&PadState);
    // The scripted pad counts, whatever the mouse on this PC does. In "keyboard and mouse" the sticks are ignored.
    if (g_set.pad && g_input && *g_input && At<i32>(*g_input, 0x6A4) != 2) { At<i32>(*g_input, 0x6A0) = At<i32>(*g_input, 0x6A4) = 2; At<u8>(*g_input, 0x6A8) = 1; }
    // Never pause because another window is in front, in any session.
    if (g_profile && *g_profile) if (u8* options = At<u8*>(*g_profile, 0xA0)) options[0x7A] = 0;
    static u64 mute_ms = 0;
    if (g_set.mute && SetOutputVolume && WwiseReady && NowMs() > mute_ms) {
        mute_ms = NowMs() + 1000;
        Guarded("mute", [] { if (WwiseReady()) SetOutputVolume(0, 0.0f); });
    }
    if (g_set.fps > 0) {
        static u64 next = 0;
        LARGE_INTEGER f, c;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&c);
        const u64 step = static_cast<u64>(f.QuadPart / g_set.fps), now = static_cast<u64>(c.QuadPart);
        if (next > now && next - now < static_cast<u64>(f.QuadPart)) {
            const DWORD ms = static_cast<DWORD>((next - now) * 1000 / static_cast<u64>(f.QuadPart));
            if (ms) Sleep(ms);
            next += step;
        } else next = now + step;
    }
}

void Press(const Pad& p, unsigned ms) {
    std::lock_guard l(g_pad_mutex);
    g_pad = p;
    g_pad_until = NowMs() + ms;
    ++g_pad_packet;
}

} // namespace st2::platform
