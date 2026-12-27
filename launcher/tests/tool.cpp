// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// launcher_tool.exe: what tests need of the launcher, without its window. Players do not get it.
//
//   --write-ini <dir> --role host|guest ...   writes <dir>\st2.ini as a player would get it
//   --screenshot <png> --page <name> [--mock <state>] [--scale 1.5] [--size 960x700]   one page with made-up data, drawn offscreen
//   --screenshot <folder> [--scale 1.5]       every made-up state; the exit code is 1 when any text did not fit
//   --check-update <zip> <version>            looks at a finished zip the way the updater of a player does
//   --live-feed <version> [<file>|load]       asks GitHub once, or reads a saved answer: what a launcher of that version would offer
#include <windows.h>

#include <algorithm>
#include <cstdio>

#include "../ui/graphics.hpp"
#include "mock.hpp"
#include "../../native/core/crypto.hpp"
#include "backends/imgui_impl_dx11.h"
#include "imgui_internal.h"

namespace {
using namespace st2;
using ui::ComPtr;
using ui::Graphics;
using ui::StartImGui;
using ui::LoadLogo;
using ui::Wic;

void Print(const std::string& text) { std::fputs(text.c_str(), stdout); }

struct Arguments {
    std::vector<std::string> all;
    bool Has(const char* name) const { return std::find(all.begin(), all.end(), name) != all.end(); }
    // The word after `name`, unless it is another option.
    std::string Get(const char* name, const std::string& fallback = "") const {
        const auto at = std::find(all.begin(), all.end(), name);
        return at == all.end() || at + 1 == all.end() || (at + 1)->starts_with("--") ? fallback : *(at + 1);
    }
};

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

int Screenshots(const Arguments& a) {
    const fs::path to = Wide(a.Get("--screenshot"));
    const bool one = SameText(PathText(to.extension()), ".png");
    const float scale = std::strtof(a.Get("--scale", "1").c_str(), nullptr);
    float w = ui::kWidth, h = ui::kHeight;
    if (a.Has("--size") && sscanf_s(a.Get("--size").c_str(), "%fx%f", &w, &h) != 2) { Print("--size is for example 960x700\n"); return 2; }
    if (to.empty() || !(scale >= 0.5f && scale <= 4)) { Print("--screenshot <png or folder> [--page <name>] [--mock <state>] [--scale <0.5 to 4>]\n"); return 2; }

    static constexpr struct { const char* name; ui::Page page; } kPages[] = {{"host", ui::Page::host}, {"join", ui::Page::join}, {"session", ui::Page::live}, {"settings", ui::Page::settings}, {"debug", ui::Page::debug}};
    const std::string page = a.Get("--page");
    const auto* wanted = std::find_if(std::begin(kPages), std::end(kPages), [&](const auto& p) { return page == p.name; });
    if (!page.empty() && wanted == std::end(kPages)) { Print("--page is host, join, session, settings or debug\n"); return 2; }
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
        Launcher launcher({L"C:\\Users\\Porter\\Downloads\\StrandedTogether2-" ST2_LAUNCHER_VERSION, {}, {}, {}}, ST2_LAUNCHER_VERSION);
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
        Print(why + "\n\nlauncher_tool.exe --write-ini <dir> --role host|guest\n"
              "  --code <join code>   guest: the host's code (needed). host: use its secret, and its port when it is a LAN code\n"
              "  --udp [port]         host: LAN mode. A guest takes it from the code\n"
              "  --loopback           this PC only: the host's code gets the address 127.0.0.1\n"
              "  --name <name>  --model <name>  --suit <key, for tomorrow>  --players <2..16>  --start menu|continue|slot:<type>:<n>|session:<n>\n");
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
    s.model = CharacterFor(a.Get("--model"), s.role);
    s.suit = SuitFor(s.model, a.Get("--suit"));
    s.start = a.Get("--start", "menu");
    if (!ValidStart(s.start)) return wrong("--start is menu, continue, slot:<type>:<n> or session:<n>.");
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

int CheckUpdate(const Arguments& a) {
    if (a.all.size() != 3) { Print("--check-update <zip> <version>\n"); return 2; }
    const auto data = ReadFile(Wide(a.all[1]));
    ZipReader zip;
    std::string why = data ? zip.Open(*data) : "cannot be read";
    if (why.empty()) {
        const fs::path dir = fs::temp_directory_path() / (L"st2-check-update-" + std::to_wstring(GetCurrentProcessId()));
        std::error_code ec;
        fs::create_directories(dir / L"stranded_together_2", ec);
        {
            UpdateFolder update(dir, dir / L"stranded_together_2");
            why = update.Lock(0) ? update.Stage(zip, "0.0.0", a.all[2]) : "no temporary folder";
        }
        fs::remove_all(dir, ec);
    }
    Print(why.empty() ? "the updater takes this zip as version " + a.all[2] + "\n" : "the updater does not take this zip: " + why + "\n");
    return why.empty() ? 0 : 1;
}

std::string Digest(const std::string& data) {
    std::uint8_t d[kSha256Size];
    Sha256Digest(data.data(), data.size(), d);
    std::string s;
    for (const std::uint8_t b : d) { s += "0123456789abcdef"[b >> 4]; s += "0123456789abcdef"[b & 15]; }
    return s;
}
int LiveFeed(const Arguments& a) {
    if (a.all.size() < 2) { Print("--live-feed <version> [<file>|load]\n"); return 2; }
    std::string body;
    const bool load = a.Has("load");                    // and loads that version into memory, as the launcher would
    if (a.all.size() > 2 && !load) body = ReadFile(Wide(a.all[2])).value_or("");
    else {
        Progress p;
        const NetResult r = SystemHttp()->Get(GitHub().feed, 4 << 20, body, p);
        if (r.what != NetError::none) { Print("no answer: " + std::to_string(static_cast<int>(r.what)) + ", number " + std::to_string(r.number) + "\n"); return 1; }
    }
    const auto feed = ReadFeed(body, GitHub());
    if (!feed) { Print("not a list of releases\n"); return 1; }
    for (const Release& r : feed->all) Print(r.version + "  " + std::to_string(r.size) + "  " + r.sha256 + "\n");
    const Release* next = Pick(feed->all, a.all[1]);
    Print(!feed->usable ? "none of the releases can be used\n" : next ? "offers " + next->version + "\n" : "nothing newer\n");
    if (load && next) {
        Progress p;
        std::string zip;
        const NetResult got = SystemHttp()->Get(ZipAddress(GitHub(), next->version), next->size, zip, p);
        ZipReader z;
        const std::string why = got.what != NetError::none ? "error " + std::to_string(static_cast<int>(got.what)) + ", number " + std::to_string(got.number)
                                : Digest(zip) != next->sha256 ? "another file than announced" : z.Open(zip);
        Print(why.empty() ? "loaded " + std::to_string(zip.size()) + " bytes, as announced\n" : "not loaded: " + why + "\n");
        return why.empty() ? 0 : 1;
    }
    return feed->usable ? 0 : 1;
}

}  // namespace

int wmain(int n, wchar_t** words) {
    Arguments a;
    for (int i = 1; i < n; ++i) a.all.push_back(Utf8(words[i]));
    if (a.Has("--write-ini")) return WriteIni(a);
    if (!a.all.empty() && a.all[0] == "--check-update") return CheckUpdate(a);
    if (!a.all.empty() && a.all[0] == "--live-feed") return LiveFeed(a);
    if (!a.Has("--screenshot")) { Print("--write-ini, --check-update, --live-feed or --screenshot, see the first lines of tests/tool.cpp\n"); return 2; }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    return Screenshots(a);
}
