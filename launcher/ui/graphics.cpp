// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "graphics.hpp"

#include "../resources/resource.h"
#include "backends/imgui_impl_dx11.h"

namespace st2::ui {

bool Graphics::Create(HWND window) {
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
bool Graphics::Target() {
    ComPtr<ID3D11Texture2D> back;
    return SUCCEEDED(swap->GetBuffer(0, IID_PPV_ARGS(&back))) && SUCCEEDED(device->CreateRenderTargetView(back.Get(), nullptr, &target));
}
void Graphics::Resize(UINT w, UINT h) {
    target.Reset();
    swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
    Target();
}
bool Graphics::Picture(UINT w, UINT h) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = w; d.Height = h; d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BindFlags = D3D11_BIND_RENDER_TARGET;
    return SUCCEEDED(device->CreateTexture2D(&d, nullptr, &picture)) && SUCCEEDED(device->CreateRenderTargetView(picture.Get(), nullptr, &target));
}
void Graphics::Draw() {
    if (!target) return;
    const ImVec4 c = ImGui::ColorConvertU32ToFloat4(ui::col::kWindow);
    context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
    context->ClearRenderTargetView(target.Get(), &c.x);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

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

void StartImGui(Graphics& g, float scale) {
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().LogFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::GetIO().ConfigInputTextCursorBlink = false;               // nothing moves, so nothing has to be drawn while idle
    ImGui::GetIO().ConfigErrorRecoveryEnableTooltip = false;         // for us, not for players: the page check counts them
    LoadFonts();
    SetScale(scale);
    ImGui_ImplDX11_Init(g.device.Get(), g.context.Get());
}

} // namespace st2::ui
