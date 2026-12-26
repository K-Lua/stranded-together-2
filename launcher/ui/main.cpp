// StrandedTogether2.exe: the window (Win32, Direct3D 11, Dear ImGui) and the command line.
//
//   (nothing)                       the launcher
//   --write-ini <dir> --role host|guest ...   writes <dir>\st2.ini as a player would get it, without a window
//   --screenshot <png> --page <name> [--mock <state>] [--scale 1.5] [--size 960x700]   one page with made-up data, drawn offscreen
//   --screenshot <folder> [--scale 1.5]       every made-up state; the exit code is 1 when any text did not fit
//
// A winhttp.dll lies beside this program. It must never be loaded here: only Windows' own folder is searched for DLLs.
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <chrono>
#include <cstdio>
#include <memory>

#include "../resources/resource.h"
#include "app.hpp"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "imgui_internal.h"
#include "mock.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
using namespace st2;
using Microsoft::WRL::ComPtr;

constexpr wchar_t kClass[] = L"StrandedTogether2Window", kTitle[] = L"Stranded Together 2";

void Print(const std::string& text) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!h && AttachConsole(ATTACH_PARENT_PROCESS)) h = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD n;
    if (h) ::WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &n, nullptr);
}

// ---------------------------------------------------------------- Direct3D
struct Graphics {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;             // a window; none for pictures
    ComPtr<ID3D11Texture2D> picture;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11ShaderResourceView> logo;

    bool Create(HWND window) {
        for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
            HRESULT r;
            if (window) {
                DXGI_SWAP_CHAIN_DESC d{};
                d.BufferCount = 2;
                d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                d.OutputWindow = window;
                d.SampleDesc.Count = 1;
                d.Windowed = TRUE;
                d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                r = D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &swap, &device, nullptr, &context);
            } else r = D3D11CreateDevice(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context);
            if (SUCCEEDED(r)) return !window || Target();
        }
        return false;
    }
    bool Target() {
        ComPtr<ID3D11Texture2D> back;
        return SUCCEEDED(swap->GetBuffer(0, IID_PPV_ARGS(&back))) && SUCCEEDED(device->CreateRenderTargetView(back.Get(), nullptr, &target));
    }
    void Resize(UINT w, UINT h) {
        target.Reset();
        swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
        Target();
    }
    bool Picture(UINT w, UINT h) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BindFlags = D3D11_BIND_RENDER_TARGET;
        return SUCCEEDED(device->CreateTexture2D(&d, nullptr, &picture)) && SUCCEEDED(device->CreateRenderTargetView(picture.Get(), nullptr, &target));
    }
    void Draw() {
        if (!target) return;
        const ImVec4 c = ImGui::ColorConvertU32ToFloat4(ui::col::kWindow);
        context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        context->ClearRenderTargetView(target.Get(), &c.x);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
};

ComPtr<IWICImagingFactory> Wic() {
    ComPtr<IWICImagingFactory> f;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    return f;
}

ui::Picture LoadLogo(Graphics& g) {
    const HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_LOGO), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    const HGLOBAL mem = res ? LoadResource(nullptr, res) : nullptr;
    const auto wic = Wic();
    if (!mem || !wic) return {};
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> rgba;
    UINT w = 0, h = 0;
    if (FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(static_cast<BYTE*>(LockResource(mem)), SizeofResource(nullptr, res))) ||
        FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) || FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame.Get(), &rgba)) || FAILED(rgba->GetSize(&w, &h))) return {};
    std::vector<BYTE> pixels(static_cast<std::size_t>(w) * h * 4);
    if (FAILED(rgba->CopyPixels(nullptr, w * 4, static_cast<UINT>(pixels.size()), pixels.data()))) return {};
    D3D11_TEXTURE2D_DESC d{};
    d.Width = w; d.Height = h; d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;                 // it is drawn smaller than it is
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(g.device->CreateTexture2D(&d, nullptr, &texture)) || FAILED(g.device->CreateShaderResourceView(texture.Get(), nullptr, &g.logo))) return {};
    g.context->UpdateSubresource(texture.Get(), 0, nullptr, pixels.data(), w * 4, 0);
    g.context->GenerateMips(g.logo.Get());
    return {static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(g.logo.Get())), static_cast<float>(w), static_cast<float>(h)};
}

bool SavePng(Graphics& g, const fs::path& file) {
    D3D11_TEXTURE2D_DESC d{};
    g.picture->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    D3D11_MAPPED_SUBRESOURCE map{};
    if (FAILED(g.device->CreateTexture2D(&d, nullptr, &copy))) return false;
    g.context->CopyResource(copy.Get(), g.picture.Get());
    if (FAILED(g.context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &map))) return false;
    std::vector<BYTE> bgr(static_cast<std::size_t>(d.Width) * d.Height * 3);
    for (UINT y = 0; y < d.Height; ++y)
        for (UINT x = 0; x < d.Width; ++x) {
            const BYTE* from = static_cast<const BYTE*>(map.pData) + static_cast<std::size_t>(y) * map.RowPitch + x * 4;
            BYTE* to = bgr.data() + (static_cast<std::size_t>(y) * d.Width + x) * 3;
            to[0] = from[2]; to[1] = from[1]; to[2] = from[0];
        }
    g.context->Unmap(copy.Get(), 0);
    const auto wic = Wic();
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    return wic && SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
           SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) && SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
           SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(d.Width, d.Height)) &&
           SUCCEEDED(frame->SetPixelFormat(&format)) && SUCCEEDED(frame->WritePixels(d.Height, d.Width * 3, static_cast<UINT>(bgr.size()), bgr.data())) &&
           SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

void StartImGui(Graphics& g, float scale) {
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().LogFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::GetIO().ConfigInputTextCursorBlink = false;               // nothing moves, so nothing has to be drawn while idle
    ImGui::GetIO().ConfigErrorRecoveryEnableTooltip = false;         // for us, not for players: the page check counts them
    ui::LoadFonts();
    ui::SetScale(scale);
    ImGui_ImplDX11_Init(g.device.Get(), g.context.Get());
}

// ---------------------------------------------------------------- the window
struct Window {
    HWND handle = nullptr;
    Graphics g;
    float scale = 1, new_scale = 0;
    UINT width = 0, height = 0;                                       // a new size, not yet taken over
    bool drawing = false, focus = false, lost = false;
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
        app->SetLogo(LoadLogo(g));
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
    case WM_SYSCOMMAND: if ((w & 0xFFF0) == SC_KEYMENU) return 0; break;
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
        d->SetTitle(L"The folder with DS2.exe");
        if (SUCCEEDED(d->Show(g_window->handle)) && SUCCEEDED(d->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) out = path;
        CoTaskMemFree(path);
        return out;
    };
    return s;
}

int RunWindow() {
    // One launcher: a second start brings the first one to the front.
    const HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\st2-launcher");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (const HWND other = FindWindowW(kClass, nullptr)) {
            if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        return 0;
    }
    Launcher launcher({OwnFolder(), LocalAppData() / L"StrandedTogether2", DocumentsFolder()}, ST2_LAUNCHER_VERSION);
    launcher.LookAround();
    launcher.ReadLive();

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
        MessageBoxW(nullptr, L"The launcher could not open its window. Direct3D 11 is not available on this PC.", kTitle, MB_ICONERROR);
        return 1;
    }
    StartImGui(win.g, win.scale);
    ImGui_ImplWin32_Init(win.handle);
    {
        ui::App app(launcher, MakeShell(), LoadLogo(win.g));
        win.app = &app;
        win.Draw();
        ShowWindow(win.handle, SW_SHOWDEFAULT);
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
            if (std::exchange(win.focus, false)) app.OnFocus();
            if (run && !IsIconic(win.handle)) win.Draw();
        }
        win.app = nullptr;
    }
    launcher.Save();                                                  // a name that was still being typed
    if (ImGui::GetIO().BackendRendererUserData) ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    g_window = nullptr;
    CloseHandle(one);
    return 0;
}

// ---------------------------------------------------------------- the command line
struct Arguments {
    std::vector<std::string> all;
    bool Has(const char* name) const { return std::find(all.begin(), all.end(), name) != all.end(); }
    // The word after `name`, unless it is another option.
    std::string Get(const char* name, const std::string& fallback = "") const {
        const auto at = std::find(all.begin(), all.end(), name);
        return at == all.end() || at + 1 == all.end() || (at + 1)->starts_with("--") ? fallback : *(at + 1);
    }
};

int Screenshots(const Arguments& a) {
    const fs::path to = Wide(a.Get("--screenshot"));
    const bool one = SameText(PathText(to.extension()), ".png");
    const float scale = std::strtof(a.Get("--scale", "1").c_str(), nullptr);
    float w = ui::kWidth, h = ui::kHeight;
    if (a.Has("--size") && sscanf_s(a.Get("--size").c_str(), "%fx%f", &w, &h) != 2) { Print("--size is for example 960x700\n"); return 2; }
    if (to.empty() || !(scale >= 0.5f && scale <= 4)) { Print("--screenshot <png or folder> [--page <name>] [--mock <state>] [--scale <0.5 to 4>]\n"); return 2; }

    static constexpr struct { const char* name; ui::Page page; } kPages[] = {{"host", ui::Page::host}, {"join", ui::Page::join}, {"session", ui::Page::live}, {"settings", ui::Page::settings}};
    const std::string page = a.Get("--page");
    const auto* wanted = std::find_if(std::begin(kPages), std::end(kPages), [&](const auto& p) { return page == p.name; });
    if (!page.empty() && wanted == std::end(kPages)) { Print("--page is host, join, session or settings\n"); return 2; }
    std::vector<std::string> states;
    if (one) {
        std::string usual = "ready";                                 // without --mock: the page's first state
        if (!page.empty()) for (const ui::Mock& m : ui::Mocks()) if (m.page == wanted->page) { usual = m.name; break; }
        states.push_back(a.Get("--mock", usual));
    } else for (const ui::Mock& m : ui::Mocks()) states.push_back(m.name);

    Graphics g;
    const UINT pw = static_cast<UINT>(w * scale), ph = static_cast<UINT>(h * scale);
    if (!g.Create(nullptr) || !g.Picture(pw, ph)) { Print("Direct3D 11 is not available\n"); return 1; }
    std::error_code ec;
    fs::create_directories(one ? to.parent_path() : to, ec);
    StartImGui(g, scale);
    const ui::Picture logo = LoadLogo(g);
    int bad = 0;
    for (const std::string& state : states) {
        Launcher launcher({}, "0.1.0");
        ui::App app(launcher, {}, logo);
        if (!ui::ApplyMock(state, launcher, app)) {
            Print("no such state: " + state + ". There are:");
            for (const ui::Mock& m : ui::Mocks()) Print(std::string(" ") + m.name);
            Print("\n");
            return 2;
        }
        if (one && !page.empty()) app.page = wanted->page;
        std::vector<std::string> cut;
        int errors = 0;
        for (int frame = 0; frame < 8; ++frame) {                    // sizes settle over a few frames
            ImGui_ImplDX11_NewFrame();
            ImGui::GetIO().DisplaySize = {static_cast<float>(pw), static_cast<float>(ph)};
            ImGui::GetIO().DeltaTime = 0.2f;
            ImGui::NewFrame();
            app.Frame(frame * 0.2);
            ImGui::Render();
            cut = ui::TakeCutTexts();
            errors += ImGui::GetCurrentContext()->ErrorCountCurrentFrame;
            g.Draw();
        }
        const fs::path file = one ? to : to / Wide(state + ".png");
        if (!SavePng(g, file)) { Print("cannot write " + PathText(file) + "\n"); ++bad; }
        for (const std::string& t : cut) { Print(state + ": does not fit: " + t + "\n"); ++bad; }
        if (errors) { Print(state + ": layout mistakes\n"); ++bad; }
        if (app.overflowed) Print(state + ": scrolls\n");
    }
    Print(std::to_string(states.size()) + " pictures, " + std::to_string(bad) + " problems\n");
    return bad ? 1 : 0;
}

int WriteIni(const Arguments& a) {
    const auto wrong = [](const std::string& why) {
        Print(why + "\n\nStrandedTogether2.exe --write-ini <dir> --role host|guest\n"
              "  --code <join code>   guest: the host's code (needed). host: use its secret, and its port when it is a LAN code\n"
              "  --udp [port]         host: LAN mode. A guest takes it from the code\n"
              "  --loopback           this PC only: the host's code gets the address 127.0.0.1\n"
              "  --name <name>  --model <name>  --players <2..16>  --start continue|menu|slot:<type>:<n>\n");
        return 2;
    };
    const std::string dir = a.Get("--write-ini"), role = a.Get("--role"), typed = a.Get("--code");
    if (dir.empty()) return wrong("--write-ini needs a folder.");
    if (role != "host" && role != "guest") return wrong("--role is host or guest.");
    const fs::path file = fs::path(Wide(dir)) / L"st2.ini";
    Ini ini = Ini::Parse(ReadFile(file).value_or(""));

    Session s;
    s.role = role == "host" ? Role::host : Role::guest;
    s.version = ST2_LAUNCHER_VERSION;
    if (!typed.empty() || s.role == Role::guest)
        if (const CodeStatus c = ParseCode(typed, s.code); c != CodeStatus::ok) return wrong(CodeStatusText(c));
    s.loopback = a.Has("--loopback");
    s.lan = a.Has("--udp") || s.loopback;
    if (s.role == Role::host && !s.code.secret.empty() && !s.code.steam_id()) { s.lan = true; s.port = std::atoi(s.code.address.substr(s.code.address.find(':') + 1).c_str()); }
    if (!a.Get("--udp").empty()) s.port = std::atoi(a.Get("--udp").c_str());
    if (!ValidPort(s.port)) return wrong("The port is a number from 1024 to 65535.");
    s.name = a.Get("--name");
    s.model = a.Get("--model", "sam");
    s.start = a.Get("--start", "continue");
    if (!ValidStart(s.start)) return wrong("--start is continue, menu or slot:<type>:<n>.");
    s.max_players = std::atoi(a.Get("--players", std::to_string(kUsualPlayers)).c_str());
    if (s.max_players < kMinPlayers || s.max_players > kMaxPlayers) return wrong("--players is 2 to 16.");
    if (s.role == Role::host) {
        // The same folder keeps its code, as for a player.
        if (s.code.secret.empty()) s.code.secret = ini.Get("session", "secret");
        if (!ValidSecret(s.code.secret)) s.code.secret = NewSecret(RandomBytes);
    }
    WriteSession(ini, s);
    if (!st2::WriteFile(file, ini.Text())) { Print("cannot write " + PathText(file) + ". " + LastErrorText() + "\n"); return 1; }
    if (s.role == Role::host) {                                      // the code for the guests, on a line of its own
        State state;
        state.version = s.version;
        state.set.host_secret = s.code.secret;
        state.set.lan = s.lan;
        state.set.port = s.port;
        if (s.loopback) state.lan = {{"127.0.0.1", ""}};
        else if (s.lan) state.lan = LanAddresses();
        else state.steam = ReadSteam();
        Print(HostCode(state) + "\n");
    }
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    Arguments a;
    int n = 0;
    LPWSTR* words = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; i < n; ++i) a.all.push_back(Utf8(words[i]));
    LocalFree(words);
    if (a.Has("--write-ini")) return WriteIni(a);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const int code = a.Has("--screenshot") ? Screenshots(a) : RunWindow();
    CoUninitialize();
    return code;
}
