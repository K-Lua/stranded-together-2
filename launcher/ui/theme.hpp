// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The look: near-black blue-grey, the amber of the pods as the accent, their blue light as the second colour. And the few widgets
// the pages are made of. Sizes are in pixels at 100 %; Px() applies the display's scale.
#include <string>
#include <vector>

#include "imgui.h"

namespace st2::ui {

namespace col {
inline constexpr ImU32 Rgb(unsigned rgb, unsigned a = 255) { return a << 24 | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | rgb >> 16; }
inline constexpr ImU32 kWindow = Rgb(0x11151A), kSidebar = Rgb(0x0B0E12), kCard = Rgb(0x171E25), kHover = Rgb(0x1F2831), kField = Rgb(0x0A0D11);
inline constexpr ImU32 kBorder = Rgb(0x25303A), kBorderStrong = Rgb(0x42515E);
inline constexpr ImU32 kText = Rgb(0xE8ECF0), kDim = Rgb(0xA6B1BB), kFaint = Rgb(0x7C8995);
inline constexpr ImU32 kAccent = Rgb(0xE8A33A), kAccentHover = Rgb(0xF2B759), kAccentActive = Rgb(0xCC8A26), kOnAccent = Rgb(0x1A1208);
inline constexpr ImU32 kCool = Rgb(0x5BB8FF), kGood = Rgb(0x5FC88E), kWarn = Rgb(0xFFD166), kBad = Rgb(0xF0716A);
inline constexpr ImU32 Fade(ImU32 c, float a) { return (c & 0xFFFFFF) | static_cast<ImU32>((c >> 24) * a) << 24; }
}  // namespace col

inline constexpr float kBody = 16, kSmall = 14.5f, kLabel = 12.5f, kHeading = 20, kTitle = 29;
struct Fonts { ImFont *regular, *semibold, *mono, *light, *display; };
void LoadFonts();
const Fonts& F();
void SetScale(float scale);
float Scale();
inline float Px(float v) { return v * Scale(); }
inline ImVec2 Px(float x, float y) { return {x * Scale(), y * Scale()}; }

// Texts that did not fit where they were drawn, since the last call: the page check fails on any.
std::vector<std::string> TakeCutTexts();

enum class Icon { none, host, join, live, settings, play, check, cross, copy, paste, folder, warning, info, person, clock, refresh, zip, trash, minus, plus, steam, network, debug };
void DrawIcon(ImDrawList* d, Icon icon, ImVec2 center, float size, ImU32 color);

float TextWidth(ImFont* font, float size, const std::string& text);
// One line at a place, made smaller when it is wider than `max_width` (real pixels, 0: up to the window's edge).
void Put(ImFont* font, float size, ImVec2 pos, ImU32 color, const std::string& text, float max_width = 0);
// For names, which can have any length: what fits into `width` (real pixels) in letters of the smallest `size`, with "..." when that is not all.
std::string Shorten(ImFont* font, float size, const std::string& text, float width);
// Wrapped text at the cursor. `width`: real pixels, 0: the rest of the line.
void Text(const std::string& text, ImU32 color = col::kText, float size = kBody, ImFont* font = nullptr, float width = 0);
void Label(const char* text);                    // small capitals above a section
void Gap(float v);

enum class Look { primary, secondary, quiet };
float ButtonWidth(const std::string& label, Icon icon);     // real pixels
bool Button(const std::string& label, Look look, Icon icon = Icon::none, bool enabled = true, ImVec2 size = {0, 0});  // size at 100 %
bool Segmented(const char* id, const std::vector<std::string>& labels, int& index, float width, bool enabled = true); // width: real pixels, 0: all
// A text field. `hint` shows while it is empty.
bool Field(const char* id, std::string& value, const std::string& hint, float width, ImU32 border = 0, bool enabled = true, bool code = false);

void BeginCard(const char* id, ImU32 border = col::kBorder, ImU32 background = col::kCard);
void EndCard();
void Dot(ImVec2 center, float radius, ImU32 color);
void Badge(Icon icon, ImU32 color, float size);  // an icon on a soft disc; leaves the cursor beside it
void Bar(float part, float width, ImU32 color);

} // namespace st2::ui
