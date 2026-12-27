// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Direct3D 11 and Dear ImGui, for the window (main.cpp) and for the pictures of the page check (tests/tool.cpp).
#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include "app.hpp"

namespace st2::ui {
using Microsoft::WRL::ComPtr;

struct Graphics {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;             // a window; none for pictures
    ComPtr<ID3D11Texture2D> picture;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11ShaderResourceView> logo;

    bool Create(HWND window);                // nullptr: for pictures
    bool Picture(UINT w, UINT h);
    void Resize(UINT w, UINT h);
    void Draw();

private:
    bool Target();
};
ComPtr<IWICImagingFactory> Wic();
ui::Picture LoadLogo(Graphics& g);           // from the program's resources
void StartImGui(Graphics& g, float scale);

} // namespace st2::ui
