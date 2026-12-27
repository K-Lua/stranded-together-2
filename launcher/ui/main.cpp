// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// StrandedTogether2.exe: the window (Win32, Direct3D 11, Dear ImGui).
//
// The mod's winhttp.dll lies beside this program. It must never be loaded here: only Windows' own folder is searched for DLLs.
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <chrono>

#include "../resources/resource.h"
#include "app.hpp"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "graphics.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
using namespace st2;
using ui::ComPtr;

constexpr wchar_t kClass[] = L"StrandedTogether2Launcher", kTitle[] = L"Stranded Together 2";
#ifdef ST2_TEST_FEED                    // launcher_feedtest: updates itself from this PC, in the test. Nobody gets it.
constexpr wchar_t kOnlyOne[] = L"Local\\st2-launcher-feedtest";
#else
constexpr wchar_t kOnlyOne[] = L"Local\\st2-launcher-window";
#endif

struct Window {
    HWND handle = nullptr;
    ui::Graphics g;
    float scale = 1, new_scale = 0;
    UINT width = 0, height = 0;                                       // a new size, not yet taken over
    bool drawing = false, focus = false, lost = false;
    bool installing = false;                                          // the program files are being moved: a few seconds without closing
    ui::App* app = nullptr;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now(), input = start;

    void Draw() {
        if (!app || drawing || (lost && !Recover())) return;
        drawing = true;
        if (new_scale > 0) { ui::SetScale(new_scale); new_scale = 0; }
        if (width) { g.Resize(width, height); width = 0; }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        app->Frame(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        ImGui::Render();
        ui::TakeCutTexts();
        g.Draw();
        const HRESULT shown = g.swap->Present(1, 0);
        lost = shown == DXGI_ERROR_DEVICE_REMOVED || shown == DXGI_ERROR_DEVICE_RESET;
        drawing = false;
    }
    // The graphics driver was restarted, as after a hard crash of the game: everything on the card is gone. False: not back yet.
    bool Recover() {
        if (ImGui::GetIO().BackendRendererUserData) ImGui_ImplDX11_Shutdown();
        g = {};
        if (!g.Create(handle)) return false;
        ImGui_ImplDX11_Init(g.device.Get(), g.context.Get());
        app->SetLogo(ui::LoadLogo(g));
        lost = false;
        return true;
    }
};
Window* g_window = nullptr;

SIZE OuterSize(float w, float h, float scale) {
    RECT r{0, 0, static_cast<LONG>(w * scale), static_cast<LONG>(h * scale)};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, static_cast<UINT>(scale * 96));
    return {r.right - r.left, r.bottom - r.top};
}

LRESULT CALLBACK OnMessage(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return 1;
    Window* win = g_window;
    if (win && ((m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || (m >= WM_KEYFIRST && m <= WM_KEYLAST) || m == WM_MOUSELEAVE || m == WM_ACTIVATEAPP)) win->input = std::chrono::steady_clock::now();
    switch (m) {
    case WM_SIZE:
        if (win && w != SIZE_MINIMIZED) { win->width = LOWORD(l); win->height = HIWORD(l); win->Draw(); }
        return 0;
    case WM_GETMINMAXINFO:
        if (win) {
            const SIZE s = OuterSize(ui::kMinWidth, ui::kMinHeight, win->scale);
            reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {s.cx, s.cy};
        }
        return 0;
    case WM_DPICHANGED:
        if (win) {
            win->scale = win->new_scale = static_cast<float>(HIWORD(w)) / 96;
            const RECT* r = reinterpret_cast<const RECT*>(l);
            SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    case WM_ACTIVATEAPP: if (win && w) win->focus = true; break;
    case WM_SYSCOMMAND: {
        const WPARAM what = w & 0xFFF0;
        if (what == SC_KEYMENU || (win && win->installing && (what == SC_MOVE || what == SC_SIZE))) return 0;       // moving a window holds up its loop
        break;
    }
    case WM_CLOSE: if (win && win->installing) return 0; break;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

ui::Shell MakeShell() {
    ui::Shell s;
    s.clipboard = [] { const char* t = ImGui::GetClipboardText(); return std::string(t ? t : ""); };
    s.copy = [](const std::string& t) { ImGui::SetClipboardText(t.c_str()); };
    s.open = [](const fs::path& p) { ShellExecuteW(g_window->handle, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
    s.show_file = [](const fs::path& p) { ShellExecuteW(g_window->handle, L"open", L"explorer.exe", (L"/select,\"" + p.native() + L"\"").c_str(), nullptr, SW_SHOWNORMAL); };
    s.pick_folder = [] {
        ComPtr<IFileOpenDialog> d;
        ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        fs::path out;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return out;
        d->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        d->SetTitle(L"A folder with saves of Death Stranding 2");
        if (SUCCEEDED(d->Show(g_window->handle)) && SUCCEEDED(d->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out = path;
        CoTaskMemFree(path);
        return out;
    };
    return s;
}

void ShowOther(HWND own) {
    HWND other = nullptr;
    do other = FindWindowExW(nullptr, other, kClass, nullptr); while (other && other == own);
    if (!other) return;
    if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
    SetForegroundWindow(other);
}

int RunWindow(const std::vector<std::wstring>& arguments) {
    const Folders folders{OwnFolder(), OwnFolder() / L"stranded_together_2", DocumentsFolder(), LocalAppData() / L"StrandedTogether2"};
    // Started by the launcher that this one has just replaced. It waits for a sign, and takes everything back when none comes: so no message box here.
    const HANDLE sign = OpenHandover(arguments);
    if (sign && ReadModDll(folders.own / L"winhttp.dll", ST2_LAUNCHER_VERSION).what != ModFile::ours) return 3;
    // One launcher: a second start brings the first one to the front.
    HANDLE one = sign ? nullptr : OnlyLauncher(kOnlyOne, 0);
    if (!one && !sign) { ShowOther(nullptr); return 0; }

    Window win;
    const HINSTANCE self = GetModuleHandleW(nullptr);
    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = OnMessage;
    c.hInstance = self;
    c.hIcon = static_cast<HICON>(LoadImageW(self, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
    c.hIconSm = static_cast<HICON>(LoadImageW(self, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hbrBackground = CreateSolidBrush(RGB(0x11, 0x15, 0x1A));
    c.lpszClassName = kClass;
    RegisterClassExW(&c);
    POINT mouse{};
    GetCursorPos(&mouse);
    const HMONITOR monitor = MonitorFromPoint(mouse, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(monitor, &mi);
    win.scale = ImGui_ImplWin32_GetDpiScaleForMonitor(monitor);
    const RECT& area = mi.rcWork;
    SIZE size = OuterSize(ui::kWidth, ui::kHeight, win.scale);
    size.cx = std::min(size.cx, area.right - area.left);
    size.cy = std::min(size.cy, area.bottom - area.top);
    g_window = &win;
    win.handle = CreateWindowExW(0, kClass, kTitle, WS_OVERLAPPEDWINDOW, area.left + (area.right - area.left - size.cx) / 2, area.top + (area.bottom - area.top - size.cy) / 2,
                                 size.cx, size.cy, nullptr, nullptr, self, nullptr);
    const BOOL dark = TRUE;
    const COLORREF caption = RGB(0x0B, 0x0E, 0x12), border = RGB(0x25, 0x30, 0x3A);
    DwmSetWindowAttribute(win.handle, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
    DwmSetWindowAttribute(win.handle, DWMWA_CAPTION_COLOR, &caption, sizeof caption);
    DwmSetWindowAttribute(win.handle, DWMWA_BORDER_COLOR, &border, sizeof border);
    if (!win.handle || !win.g.Create(win.handle)) {
        if (!sign) MessageBoxW(nullptr, L"The launcher could not open its window. Direct3D 11 is not available on this PC.", kTitle, MB_ICONERROR);
        return 1;
    }
    if (sign) {
        SetEvent(sign);
        CloseHandle(sign);
        if (!(one = OnlyLauncher(kOnlyOne, 15000))) {
            ShowOther(win.handle);
            MessageBoxW(nullptr, L"The new version is in place. Close the other window of Stranded Together 2, then start it again.", kTitle, MB_ICONINFORMATION);
            return 0;
        }
    }
    // An update that was stopped in the middle is put right before anything is read.
    const Recovered last = GameAt(folders.own).dir.empty() ? Recovered::nothing : UpdateFolder(folders.own, folders.instance).Recover(ST2_LAUNCHER_VERSION);
#ifdef ST2_TEST_FEED
    const std::string feed = Utf8(_wgetenv(L"ST2_FEED") ? _wgetenv(L"ST2_FEED") : L"http://127.0.0.1:1/");
    Launcher launcher(folders, ST2_LAUNCHER_VERSION, SystemHttp(), {feed + "feed", feed + "download/"});
    launcher.ask_game = [] { return GameCheck::closed; };             // other tests may run the real one
#else
    Launcher launcher(folders, ST2_LAUNCHER_VERSION);
#endif
    launcher.LookAround();
    launcher.ReadLive();
    ui::StartImGui(win.g, win.scale);
    ImGui_ImplWin32_Init(win.handle);
    {
        ui::App app(launcher, MakeShell(), ui::LoadLogo(win.g));
        win.app = &app;
        win.Draw();
        ShowWindow(win.handle, SW_SHOWDEFAULT);
        launcher.Begin(last);
        using namespace std::chrono_literals;
        auto live = std::chrono::steady_clock::now(), look = live;
        for (bool run = true; run;) {
            // Drawn on input and once a second, not all the time.
            const auto now = std::chrono::steady_clock::now();
            const DWORD wait = now - win.input < 500ms ? 15 : app.Moving() ? 250 : 1000;
            MsgWaitForMultipleObjectsEx(0, nullptr, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) {
                if (m.message == WM_QUIT) run = false;
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
            const auto t = std::chrono::steady_clock::now();
            if (t - live >= 1s) { launcher.ReadLive(); live = t; }
            const bool playing = launcher.s.play == Play::starting || launcher.s.play == Play::running;
            if (t - look >= 4s && !playing) { launcher.LookAround(); look = t; }
            if (run) launcher.ReadUpdate(app.popup == ui::Popup::none);     // a window that was just closed installs nothing
#ifdef ST2_TEST_FEED
            if (run && std::ranges::count(arguments, L"--update-now") && launcher.s.update.step == UpdateStep::idle && launcher.s.update.error.empty())
                if (const Release* r = Pick(launcher.s.update.all, launcher.s.version)) launcher.Update(r->version);
#endif
            win.installing = launcher.s.Installing();
            if (launcher.s.update.step == UpdateStep::restart) { run = false; ShowWindow(win.handle, SW_HIDE); }
            if (std::exchange(win.focus, false)) app.OnFocus();
            if (run && !IsIconic(win.handle)) win.Draw();
            else if (run) app.Work();                               // minimized: the game still starts when the copy is done
        }
        win.app = nullptr;
    }
    launcher.Save();                                                  // a name that was still being typed
    if (ImGui::GetIO().BackendRendererUserData) ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_window = nullptr;
    CloseHandle(one);                                                 // last: a new version that waits for it reads the settings then
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int n = 0;
    wchar_t** words = CommandLineToArgvW(GetCommandLineW(), &n);
    const int code = RunWindow(words ? std::vector<std::wstring>(words, words + n) : std::vector<std::wstring>());
    LocalFree(words);
    CoUninitialize();
    return code;
}
