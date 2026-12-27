// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "theme.hpp"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <utility>

#include "imgui_internal.h"

namespace st2::ui {
namespace {
Fonts g_fonts{};
float g_scale = 1;
std::vector<std::string> g_cut;

ImVec4 V(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

// The font files stay mapped, not read: only the parts with the letters we draw are ever loaded.
bool AddFile(const wchar_t* file, ImFontConfig config) {
    wchar_t path[MAX_PATH];
    GetWindowsDirectoryW(path, MAX_PATH);
    wcscat_s(path, L"\\Fonts\\");
    wcscat_s(path, file);
    const HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const DWORD size = GetFileSize(h, nullptr);
    const HANDLE map = CreateFileMappingW(h, nullptr, PAGE_READONLY, 0, 0, nullptr);
    void* data = map ? MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0) : nullptr;
    if (map) CloseHandle(map);
    CloseHandle(h);
    if (!data) return false;
    config.FontDataOwnedByAtlas = false;
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, static_cast<int>(size), kBody, &config) != nullptr;
}
ImFont* Load(const wchar_t* file, bool all_languages = false) {
    ImFontConfig config;
    if (!AddFile(file, config)) ImGui::GetIO().Fonts->AddFontDefaultVector(&config);
    ImFont* font = ImGui::GetIO().Fonts->Fonts.back();
    if (all_languages) {                          // names from Steam
        config.MergeMode = true;
        for (const wchar_t* more : {L"msyh.ttc", L"YuGothR.ttc", L"malgun.ttf", L"seguisym.ttf"}) AddFile(more, config);
    }
    return font;
}
void NoteCut(const std::string& text) { g_cut.push_back(text); }
float Line(float v) { return std::fmax(1.0f, Px(v)); }
}  // namespace

const Fonts& F() { return g_fonts; }
float Scale() { return g_scale; }
std::vector<std::string> TakeCutTexts() { return std::exchange(g_cut, {}); }

void LoadFonts() {
    g_fonts.regular = Load(L"segoeui.ttf", true);
    g_fonts.semibold = Load(L"seguisb.ttf", true);
    g_fonts.mono = Load(L"consola.ttf");
    g_fonts.light = Load(L"segoeuil.ttf");
    g_fonts.display = Load(L"bahnschrift.ttf");
    ImGui::GetIO().FontDefault = g_fonts.regular;
}

void SetScale(float scale) {
    g_scale = scale;
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.WindowPadding = {0, 0};
    s.WindowRounding = s.WindowBorderSize = 0;
    s.ChildRounding = s.PopupRounding = 10;
    s.FramePadding = {12, 9};
    s.FrameRounding = 7;
    s.FrameBorderSize = 1;
    s.ItemSpacing = {10, 8};
    s.ScrollbarSize = 10;
    s.ScrollbarRounding = 6;
    s.ScaleAllSizes(scale);
    s.FontSizeBase = kBody;
    s.FontScaleDpi = scale;
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = V(col::kText);
    c[ImGuiCol_TextDisabled] = V(col::kFaint);
    c[ImGuiCol_WindowBg] = V(col::kWindow);
    c[ImGuiCol_ChildBg] = {0, 0, 0, 0};
    c[ImGuiCol_PopupBg] = V(col::kCard);
    c[ImGuiCol_Border] = V(col::kBorder);
    c[ImGuiCol_FrameBg] = c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = V(col::kField);
    c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
    c[ImGuiCol_ScrollbarGrab] = V(col::kBorderStrong);
    c[ImGuiCol_ScrollbarGrabHovered] = c[ImGuiCol_ScrollbarGrabActive] = V(col::kFaint);
    c[ImGuiCol_InputTextCursor] = V(col::kCool);
    c[ImGuiCol_TextSelectedBg] = V(col::Rgb(0x5BB8FF, 0x50));
    c[ImGuiCol_NavCursor] = V(col::kAccent);
    c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, 0.62f};
}

// ---------------------------------------------------------------- icons
void DrawIcon(ImDrawList* d, Icon icon, ImVec2 c, float s, ImU32 color) {
    const float t = std::fmax(1.25f, s * 0.11f);
    const auto P = [&](float x, float y) { return ImVec2(c.x + x * s, c.y + y * s); };
    const auto Lines = [&](std::initializer_list<ImVec2> p, bool closed = false, float w = 0) {
        d->AddPolyline(p.begin(), static_cast<int>(p.size()), color, closed ? ImDrawFlags_Closed : 0, w > 0 ? w : t);
    };
    switch (icon) {
    case Icon::none: break;
    case Icon::host:                              // a mast that sends in both directions
        d->AddCircleFilled(P(0, -0.12f), s * 0.11f, color);
        d->AddLine(P(0, -0.12f), P(0, 0.44f), color, t);
        for (const float r : {0.27f, 0.46f}) {
            d->PathArcTo(P(0, -0.12f), s * r, -0.8f, 0.8f); d->PathStroke(color, 0, t);
            d->PathArcTo(P(0, -0.12f), s * r, 3.1416f - 0.8f, 3.1416f + 0.8f); d->PathStroke(color, 0, t);
        }
        break;
    case Icon::join:                              // an arrow into a door
        Lines({P(0.02f, -0.42f), P(0.38f, -0.42f), P(0.38f, 0.42f), P(0.02f, 0.42f)});
        d->AddLine(P(-0.44f, 0), P(0.12f, 0), color, t);
        Lines({P(-0.08f, -0.20f), P(0.12f, 0), P(-0.08f, 0.20f)});
        break;
    case Icon::live:
        for (int i = 0; i < 3; ++i) d->AddRectFilled(P(-0.42f + i * 0.31f, 0.18f - i * 0.27f), P(-0.20f + i * 0.31f, 0.42f), color, s * 0.05f);
        break;
    case Icon::settings:
        for (int i = 0; i < 3; ++i) {
            const float y = -0.30f + i * 0.30f, x = i == 0 ? -0.16f : i == 1 ? 0.18f : -0.02f;
            d->AddLine(P(-0.42f, y), P(0.42f, y), color, t);
            d->AddCircleFilled(P(x, y), s * 0.13f, color);
        }
        break;
    case Icon::play: d->AddTriangleFilled(P(-0.26f, -0.38f), P(0.40f, 0), P(-0.26f, 0.38f), color); break;
    case Icon::check: Lines({P(-0.30f, 0.02f), P(-0.08f, 0.24f), P(0.32f, -0.20f)}, false, std::fmax(1.6f, s * 0.14f)); break;
    case Icon::cross:
        d->AddLine(P(-0.24f, -0.24f), P(0.24f, 0.24f), color, std::fmax(1.6f, s * 0.14f));
        d->AddLine(P(-0.24f, 0.24f), P(0.24f, -0.24f), color, std::fmax(1.6f, s * 0.14f));
        break;
    case Icon::copy:
        d->AddRect(P(-0.40f, -0.16f), P(0.16f, 0.42f), color, s * 0.08f, 0, t);
        Lines({P(-0.16f, -0.28f), P(-0.16f, -0.42f), P(0.40f, -0.42f), P(0.40f, 0.16f), P(0.28f, 0.16f)});
        break;
    case Icon::paste:
        d->AddRect(P(-0.34f, -0.34f), P(0.34f, 0.44f), color, s * 0.08f, 0, t);
        d->AddRectFilled(P(-0.16f, -0.46f), P(0.16f, -0.26f), color, s * 0.04f);
        d->AddLine(P(-0.16f, 0.04f), P(0.16f, 0.04f), color, t);
        d->AddLine(P(-0.16f, 0.22f), P(0.10f, 0.22f), color, t);
        break;
    case Icon::folder:
        Lines({P(-0.44f, -0.32f), P(-0.12f, -0.32f), P(0, -0.20f), P(0.44f, -0.20f), P(0.44f, 0.36f), P(-0.44f, 0.36f)}, true);
        break;
    case Icon::warning:
        Lines({P(0, -0.42f), P(0.46f, 0.38f), P(-0.46f, 0.38f)}, true);
        d->AddLine(P(0, -0.12f), P(0, 0.10f), color, t);
        d->AddCircleFilled(P(0, 0.24f), t * 0.7f, color);
        break;
    case Icon::info:
        d->AddCircle(c, s * 0.44f, color, 0, t);
        d->AddCircleFilled(P(0, -0.20f), t * 0.75f, color);
        d->AddLine(P(0, -0.04f), P(0, 0.24f), color, t);
        break;
    case Icon::person:
        d->AddCircleFilled(P(0, -0.18f), s * 0.20f, color);
        d->PathArcTo(P(0, 0.44f), s * 0.38f, 3.1416f, 6.2832f);
        d->PathFillConvex(color);
        break;
    case Icon::clock:
        d->AddCircle(c, s * 0.44f, color, 0, t);
        Lines({P(0, -0.26f), P(0, 0.02f), P(0.20f, 0.12f)});
        break;
    case Icon::refresh:
        d->PathArcTo(c, s * 0.38f, -0.6f, 4.3f);
        d->PathStroke(color, 0, t);
        d->AddTriangleFilled(P(0.48f, -0.42f), P(0.46f, -0.06f), P(0.14f, -0.20f), color);
        break;
    case Icon::zip:
        d->AddRect(P(-0.34f, -0.44f), P(0.34f, 0.44f), color, s * 0.08f, 0, t);
        for (int i = 0; i < 4; ++i) d->AddLine(P(i % 2 ? 0 : -0.10f, -0.34f + i * 0.13f), P(i % 2 ? 0.10f : 0, -0.34f + i * 0.13f), color, t);
        d->AddRectFilled(P(-0.10f, 0.16f), P(0.10f, 0.32f), color, s * 0.03f);
        break;
    case Icon::trash:
        d->AddLine(P(-0.40f, -0.28f), P(0.40f, -0.28f), color, t);
        d->AddRect(P(-0.12f, -0.42f), P(0.12f, -0.28f), color, 0, 0, t);
        d->AddRect(P(-0.30f, -0.28f), P(0.30f, 0.42f), color, s * 0.06f, 0, t);
        d->AddLine(P(-0.09f, -0.08f), P(-0.09f, 0.24f), color, t);
        d->AddLine(P(0.09f, -0.08f), P(0.09f, 0.24f), color, t);
        break;
    case Icon::plus: d->AddLine(P(0, -0.32f), P(0, 0.32f), color, t); [[fallthrough]];
    case Icon::minus: d->AddLine(P(-0.32f, 0), P(0.32f, 0), color, t); break;
    case Icon::steam:
        d->AddCircle(c, s * 0.42f, color, 0, t);
        d->AddCircleFilled(P(0.14f, -0.08f), s * 0.12f, color);
        d->AddLine(P(0.14f, -0.08f), P(-0.20f, 0.18f), color, t);
        d->AddCircleFilled(P(-0.20f, 0.18f), s * 0.08f, color);
        break;
    case Icon::network:
        Lines({P(0, -0.30f), P(-0.32f, 0.28f), P(0.32f, 0.28f)}, true);
        for (const ImVec2& p : {P(0, -0.30f), P(-0.32f, 0.28f), P(0.32f, 0.28f)}) d->AddCircleFilled(p, s * 0.13f, color);
        break;
    case Icon::debug:                             // two windows side by side
        d->AddRect(P(-0.44f, -0.34f), P(-0.05f, 0.34f), color, s * 0.05f, 0, t);
        d->AddRect(P(0.05f, -0.34f), P(0.44f, 0.34f), color, s * 0.05f, 0, t);
        break;
    }
}

// ---------------------------------------------------------------- text
float TextWidth(ImFont* font, float size, const std::string& text) {
    return font->CalcTextSizeA(Px(size), FLT_MAX, 0, text.c_str(), text.c_str() + text.size()).x;
}

std::string Shorten(ImFont* font, float size, const std::string& text, float width) {
    if (TextWidth(font, size, text) <= width) return text;
    std::string s = text;
    while (!s.empty() && TextWidth(font, size, s + "...") > width) {
        while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();   // a whole letter, not a byte of it
        if (!s.empty()) s.pop_back();
    }
    return s + "...";
}

void Put(ImFont* font, float size, ImVec2 pos, ImU32 color, const std::string& text, float max_width) {
    const ImRect window = ImGui::GetCurrentWindow()->InnerClipRect;
    const float room = max_width > 0 ? max_width : window.Max.x - pos.x;
    float w = TextWidth(font, size, text);
    if (w > room) {
        const float small = std::fmax(size * room / w - 0.05f, 10.0f);
        pos.y += Px(size - small) * 0.6f;           // stay on the line
        size = small;
        w = TextWidth(font, size, text);
    }
    if (w > room + 1 || pos.x < window.Min.x - 1 || pos.x + w > window.Max.x + 1) NoteCut(text);
    ImGui::GetWindowDrawList()->AddText(font, Px(size), {std::floor(pos.x), std::floor(pos.y)}, color, text.c_str(), text.c_str() + text.size());
}

void Text(const std::string& text, ImU32 color, float size, ImFont* font, float width) {
    if (text.empty()) return;
    const float room = width > 0 ? width : ImGui::GetContentRegionAvail().x;
    if (room < Px(60)) NoteCut(text);
    ImGui::PushFont(font ? font : g_fonts.regular, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + room);
    ImGui::TextUnformatted(text.c_str(), text.c_str() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
void Label(const char* text) { Text(text, col::kFaint, kLabel, g_fonts.semibold); }
void Gap(float v) { ImGui::Dummy({0, Px(v)}); }

// ---------------------------------------------------------------- widgets
static bool Pressed(const char* id, ImVec2 size, bool enabled, bool& hovered, bool& held) {
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    hovered = enabled && ImGui::IsItemHovered();
    held = enabled && ImGui::IsItemActive();
    ImGui::EndDisabled();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return clicked && enabled;
}

float ButtonWidth(const std::string& label, Icon icon) {
    return TextWidth(g_fonts.semibold, kBody, label) + (icon == Icon::none ? 0 : Px(24)) + Px(30);
}

bool Button(const std::string& label, Look look, Icon icon, bool enabled, ImVec2 want) {
    const float font = want.y >= 50 ? 18.0f : kBody;
    const float icon_w = icon == Icon::none ? 0 : Px(16), gap = icon_w ? Px(8) : 0, text = TextWidth(g_fonts.semibold, font, label);
    const ImVec2 size(std::fmax(want.x > 0 ? Px(want.x) : 0, text + icon_w + gap + Px(30)), Px(want.y > 0 ? want.y : 36));
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    bool hovered, held;
    const bool clicked = Pressed(label.c_str(), size, enabled, hovered, held);
    ImU32 bg = 0, fg = col::kText, border = 0;
    if (look == Look::primary) { bg = held ? col::kAccentActive : hovered ? col::kAccentHover : col::kAccent; fg = col::kOnAccent; }
    if (look == Look::secondary) { bg = held ? col::kBorder : hovered ? col::Rgb(0x27323D) : col::kHover; border = hovered ? col::kFaint : col::kBorderStrong; }
    if (look == Look::quiet) { bg = held ? col::kBorder : hovered ? col::kHover : 0; fg = hovered ? col::kText : col::kDim; }
    if (!enabled) { bg = look == Look::quiet ? 0 : col::Rgb(0x1B2229); fg = col::kFaint; border = look == Look::secondary ? col::kBorder : 0; }
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (bg) d->AddRectFilled(p, q, bg, Px(8));
    if (border) d->AddRect(p, q, border, Px(8), 0, Line(1));
    float x = p.x + (size.x - icon_w - gap - text) / 2;
    if (icon_w) DrawIcon(d, icon, {x + icon_w / 2, p.y + size.y / 2}, icon_w, fg);
    Put(g_fonts.semibold, font, {x + icon_w + gap, p.y + (size.y - Px(font)) / 2}, fg, label);
    return clicked;
}

bool Segmented(const char* id, const std::vector<std::string>& labels, int& index, float width, bool enabled) {
    ImGui::PushID(id);
    if (width <= 0) width = ImGui::GetContentRegionAvail().x;
    const float height = Px(38), pad = Px(3), seg = (width - 2 * pad) / static_cast<float>(labels.size());
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, {p.x + width, p.y + height}, col::kField, Px(9));
    d->AddRect(p, {p.x + width, p.y + height}, col::kBorder, Px(9), 0, Line(1));
    bool changed = false;
    for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
        const ImVec2 a(p.x + pad + seg * i, p.y + pad), b(a.x + seg, p.y + height - pad);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        bool hovered, held;
        if (Pressed("##s", {seg, b.y - a.y}, enabled, hovered, held) && index != i) { index = i; changed = true; }
        ImGui::PopID();
        ImU32 fg = enabled ? col::kDim : col::kFaint;
        if (index == i) {
            d->AddRectFilled(a, b, enabled ? col::kAccent : col::kBorderStrong, Px(7));
            fg = enabled ? col::kOnAccent : col::kText;
        } else if (hovered) {
            d->AddRectFilled(a, b, col::kHover, Px(7));
            fg = col::kText;
        }
        const float w = std::fmin(TextWidth(g_fonts.semibold, kBody, labels[i]), seg - Px(12));
        Put(g_fonts.semibold, kBody, {a.x + (seg - w) / 2, a.y + (b.y - a.y - Px(kBody)) / 2}, fg, labels[i], seg - Px(12));
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({width, height});
    ImGui::PopID();
    return changed;
}

bool Field(const char* id, std::string& value, const std::string& hint, float width, ImU32 border, bool enabled, bool code) {
    if (width <= 0) width = ImGui::GetContentRegionAvail().x;
    ImFont* font = code ? g_fonts.mono : g_fonts.regular;
    // The whole value stays readable: a long one gets smaller letters.
    float size = code ? 19.0f : kBody;
    const std::string& shown = value.empty() ? hint : value;
    const float room = width - Px(34), w = TextWidth(font, size, shown);
    if (w > room) size = std::fmax(11.0f, size * room / w - 0.05f);
    const float height = Px(code ? 46.0f : 38.0f);
    char buffer[512];
    strncpy_s(buffer, value.c_str(), _TRUNCATE);
    ImGui::PushFont(font, size);
    if (value.empty() && TextWidth(font, size, hint) > room + 1) NoteCut(hint);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {Px(13), (height - ImGui::GetFontSize()) / 2});
    if (border) ImGui::PushStyleColor(ImGuiCol_Border, border);
    ImGui::SetNextItemWidth(width);
    ImGui::BeginDisabled(!enabled);
    const bool changed = ImGui::InputTextWithHint(id, hint.c_str(), buffer, sizeof buffer);
    ImGui::EndDisabled();
    if (border) ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();
    if (changed) value = buffer;
    return changed;
}

void BeginCard(const char* id, ImU32 border, ImU32 background) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Px(18, 15));
    ImGui::BeginChild(id, {0, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}
void EndCard() { ImGui::EndChild(); }

void Dot(ImVec2 center, float radius, ImU32 color) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddCircleFilled(center, Px(radius) * 2, col::Fade(color, 0.18f));
    d->AddCircleFilled(center, Px(radius), color);
}

void Badge(Icon icon, ImU32 color, float size) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float s = Px(size);
    const ImVec2 c(p.x + s / 2, p.y + s / 2);
    ImGui::GetWindowDrawList()->AddCircleFilled(c, s / 2, col::Fade(color, 0.14f));
    DrawIcon(ImGui::GetWindowDrawList(), icon, c, s * 0.48f, color);
    ImGui::Dummy({s, s});
    ImGui::SameLine(0, Px(14));
}

void Bar(float part, float width, ImU32 color) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float h = Px(5), w = std::fmin(std::fmax(part, 0.0f), 1.0f) * width;
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, {p.x + width, p.y + h}, col::kField, h / 2);
    if (w >= h) d->AddRectFilled(p, {p.x + w, p.y + h}, color, h / 2);
    ImGui::Dummy({width, h});
}

} // namespace st2::ui
