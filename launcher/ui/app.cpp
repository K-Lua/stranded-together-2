#include "app.hpp"

#include <algorithm>
#include <cmath>

namespace st2::ui {
namespace {

ImU32 ToneColor(Tone t) {
    switch (t) {
    case Tone::good: return col::kGood;
    case Tone::busy: return col::kCool;
    case Tone::warn: return col::kWarn;
    case Tone::bad: return col::kBad;
    default: return col::kFaint;
    }
}
Icon ToneIcon(Tone t) {
    switch (t) {
    case Tone::good: return Icon::check;
    case Tone::busy: return Icon::clock;
    case Tone::quiet: return Icon::info;
    default: return Icon::warning;
    }
}
float Room() { return ImGui::GetContentRegionAvail().x; }

void Title(const char* title, const char* text) {
    Text(title, col::kText, kTitle, F().display);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Px(5));
    Text(text, col::kDim);
    Gap(4);
}

// An icon and a wrapped text beside it.
void Hint(Icon icon, ImU32 icon_color, const std::string& text, ImU32 color = col::kDim, float width = 0) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    DrawIcon(ImGui::GetWindowDrawList(), icon, {p.x + Px(8), p.y + Px(kSmall / 2)}, Px(15), icon_color);
    const float room = (width > 0 ? width : Room()) - Px(25);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Px(25));
    Text(text, color, kSmall, nullptr, room);
}

// A card that says something, with a button at its right. True: the button was pressed.
bool Message(const char* id, Tone tone, const std::string& title, const std::string& text, const std::string& button = "") {
    bool pressed = false;
    const ImU32 color = ToneColor(tone);
    BeginCard(id, col::Fade(color, 0.45f));
    Badge(ToneIcon(tone), color, 34);
    ImGui::BeginGroup();
    const float side = button.empty() ? 0 : ButtonWidth(button, Icon::none) + Px(16), room = Room() - side;
    const float top = ImGui::GetCursorPosY();
    Text(title, col::kText, kBody, F().semibold, room);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Px(5));
    Text(text, col::kDim, kSmall, nullptr, room);
    ImGui::EndGroup();
    if (!button.empty()) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - Px(18) - ButtonWidth(button, Icon::none));
        ImGui::SetCursorPosY(top + Px(2));
        pressed = Button(button, Look::secondary);
    }
    EndCard();
    return pressed;
}

// Two columns of the same width: Columns c; ...; c.Next(); ...; c.End();
struct Columns {
    float left = ImGui::GetCursorPosX(), top = ImGui::GetCursorPosY(), gap = Px(20), width = (Room() - gap) / 2, bottom = 0;
    void Next() { bottom = ImGui::GetCursorPosY(); ImGui::SetCursorPos({left + width + gap, top}); ImGui::BeginGroup(); }
    void End() { ImGui::EndGroup(); ImGui::SetCursorPos({left, std::max(bottom, ImGui::GetCursorPosY())}); ImGui::Dummy({0, 0}); }
};

// A porter from the chest up, in front of the cargo on his back. Drawn in a square of the size `s`.
void Portrait(ImVec2 p, float s, bool tomorrow, bool selected) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const auto P = [&](float x, float y) { return ImVec2(p.x + x * s, p.y + y * s); };
    const auto Shape = [&](ImU32 c, std::initializer_list<ImVec2> pts) { d->AddConcavePolyFilled(pts.begin(), static_cast<int>(pts.size()), c); };
    const ImU32 sky = selected ? col::Rgb(0x3A2E1A) : col::Rgb(0x1F2933), box = col::Rgb(0x33414D), box2 = col::Rgb(0x3E4E5C);
    const ImU32 suit = col::Rgb(0x55687A), suit_dark = col::Rgb(0x465767), strap = col::kAccent;
    const ImU32 skin = tomorrow ? col::Rgb(0xE9C9B4) : col::Rgb(0xD0A586), hair = tomorrow ? col::Rgb(0xD9D3C6) : col::Rgb(0x4A382C);
    d->AddRectFilled(p, P(1, 1), sky, s * 0.14f);
    d->PushClipRect(p, P(1, 1), true);
    // cargo
    d->AddRectFilled(P(0.20f, 0.10f), P(0.80f, 0.34f), box, s * 0.03f);
    d->AddRectFilled(P(0.15f, 0.36f), P(0.85f, 0.72f), box2, s * 0.03f);
    d->AddRectFilled(P(0.24f, 0.17f), P(0.33f, 0.22f), strap, s * 0.01f);
    // long hair falls behind the shoulders
    if (tomorrow) Shape(hair, {P(0.34f, 0.36f), P(0.40f, 0.25f), P(0.50f, 0.21f), P(0.60f, 0.25f), P(0.66f, 0.36f), P(0.69f, 0.78f), P(0.31f, 0.78f)});
    // neck, shoulders
    d->AddRectFilled(P(0.44f, 0.54f), P(0.56f, 0.72f), col::Rgb(tomorrow ? 0xCFAE99 : 0xB48A6D));
    const float w = tomorrow ? 0.29f : 0.34f;
    Shape(suit, {P(0.42f, 0.66f), P(0.50f, 0.72f), P(0.58f, 0.66f), P(0.50f + w * 0.85f, 0.73f), P(0.50f + w, 0.84f), P(0.50f + w, 1.02f), P(0.50f - w, 1.02f), P(0.50f - w, 0.84f), P(0.50f - w * 0.85f, 0.73f)});
    Shape(suit_dark, {P(0.42f, 0.66f), P(0.50f, 0.72f), P(0.58f, 0.66f), P(0.58f, 0.71f), P(0.50f, 0.79f), P(0.42f, 0.71f)});
    d->AddLine(P(0.35f, 0.70f), P(0.38f, 1.02f), strap, s * 0.035f);
    d->AddLine(P(0.65f, 0.70f), P(0.62f, 1.02f), strap, s * 0.035f);
    // head
    d->AddEllipseFilled(P(0.50f, 0.43f), {s * 0.125f, s * 0.16f}, skin);
    if (tomorrow) {
        Shape(hair, {P(0.365f, 0.46f), P(0.37f, 0.33f), P(0.43f, 0.255f), P(0.51f, 0.24f), P(0.59f, 0.265f), P(0.63f, 0.34f), P(0.635f, 0.46f), P(0.60f, 0.38f), P(0.54f, 0.33f), P(0.45f, 0.345f), P(0.40f, 0.39f)});
    } else {
        Shape(hair, {P(0.365f, 0.42f), P(0.365f, 0.32f), P(0.42f, 0.25f), P(0.51f, 0.235f), P(0.60f, 0.26f), P(0.64f, 0.33f), P(0.635f, 0.42f), P(0.61f, 0.36f), P(0.55f, 0.33f), P(0.44f, 0.34f), P(0.39f, 0.37f)});
        Shape(hair, {P(0.378f, 0.46f), P(0.42f, 0.515f), P(0.50f, 0.50f), P(0.58f, 0.515f), P(0.622f, 0.46f), P(0.60f, 0.56f), P(0.545f, 0.61f), P(0.455f, 0.61f), P(0.40f, 0.56f)});   // beard
    }
    d->PopClipRect();
}

// The logo's thin, widely set letters with a few drips below them.
void Wordmark(float center, float y, const char* line, unsigned seed) {
    const float size = 15, track = Px(5);
    float width = -track;
    for (const char* c = line; *c; ++c) width += TextWidth(F().light, size, std::string(1, *c)) + track;
    float x = std::floor(center - width / 2);
    for (const char* c = line; *c; ++c) {
        const std::string letter(1, *c);
        const float w = TextWidth(F().light, size, letter);
        Put(F().light, size, {x, y}, col::kText, letter);
        seed = seed * 1103515245u + 12345u;
        if (seed >> 16 & 1) {
            const float lx = std::floor(x + w * 0.5f), top = y + Px(20), len = Px(4.0f + static_cast<float>(seed >> 8 & 7));
            const ImU32 a = col::Fade(col::kDim, 0.55f), b = col::Fade(col::kDim, 0);
            ImGui::GetWindowDrawList()->AddRectFilledMultiColor({lx, top}, {lx + std::max(1.0f, Px(1)), top + len}, a, a, b, b);
        }
        x += w + track;
    }
}

}  // namespace

App::App(Launcher& launcher, Shell shell, Picture logo) : l_(launcher), shell_(std::move(shell)), logo_(logo) {
    page = l_.s.set.role == Role::guest ? Page::join : Page::host;
    typed_code = l_.s.set.join_code;
}

void App::OnFocus() {
    if (!shell_.clipboard || Playing() || question != Question::none) return;
    const std::string text = shell_.clipboard();
    if (text.empty() || text == offered_ || text.size() > 400) return;
    const CodeCheck c = CheckCode(text, l_.s.set.host_secret, l_.s.version);
    if (c.state != CodeState::good && c.state != CodeState::version) return;
    offered_ = text;
    const std::string code = FormatCode(c.code);
    if (code == typed_code) return;
    typed_code = code;
    page = Page::join;
    error.clear();
    Say(Tone::good, "The code from your clipboard was filled in.");
}

void App::Start(Role role, bool replace_foreign) {
    const CodeCheck c = Check();
    error.clear();
    l_.LookAround();
    switch (l_.Start(role, c.code, replace_foreign, error)) {
    case Started::yes: page = Page::live; break;
    case Started::foreign_dll: question = Question::foreign_dll; break;
    case Started::no: break;
    }
}

void App::Report() {
    const fs::path zip = l_.Report();
    page = Page::settings;                  // it shows how it went
    if (zip.empty()) { Say(Tone::bad, "The report could not be written. " + LastErrorText()); return; }
    Say(Tone::good, "The report is " + PathText(zip.filename()) + ". Send this file with a few words about what happened.");
    if (shell_.show_file) shell_.show_file(zip);
}

void App::Frame(double time) {
    time_ = time;
    moving_ = l_.s.play == Play::starting || note.until > time;
    if (l_.s.play != last_play_) {
        if (Playing() && last_play_ != Play::starting) page = Page::live;
        last_play_ = l_.s.play;
    }
    const ImGuiViewport* v = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(v->Pos);
    ImGui::SetNextWindowSize(v->Size);
    ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    Sidebar();
    ImGui::SameLine(0, 0);
    ImGui::BeginGroup();
    const bool footer = page == Page::host || page == Page::join;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Px(32, 24));
    if (page != last_page_) ImGui::SetNextWindowScroll({0, 0});
    last_page_ = page;
    ImGui::BeginChild("##page", {0, footer ? ImGui::GetContentRegionAvail().y - footer_ : 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, Px(10, 10));
    switch (page) {
    case Page::host: HostPage(); break;
    case Page::join: JoinPage(); break;
    case Page::live: LivePage(); break;
    case Page::settings: SettingsPage(); break;
    }
    ImGui::PopStyleVar();
    overflowed = ImGui::GetScrollMaxY() > 0;
    ImGui::EndChild();
    if (footer) Footer();
    ImGui::EndGroup();
    Questions();
    ImGui::End();
}

// ---------------------------------------------------------------- left side
void App::Sidebar() {
    const float w = Px(208);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kSidebar);
    ImGui::BeginChild("##side", {w, 0}, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetWindowPos();
    const float h = ImGui::GetWindowHeight(), cx = o.x + w / 2;
    d->AddLine({o.x + w - 0.5f, o.y}, {o.x + w - 0.5f, o.y + h}, col::kBorder);
    for (int i = 0; i < 14; ++i) d->AddCircleFilled({cx, o.y + Px(66)}, Px(86.0f - 5.5f * static_cast<float>(i)), col::Fade(col::kAccent, 0.012f), 64);
    const float lw = Px(148), lh = logo_.width > 0 ? lw * logo_.height / logo_.width : Px(80);
    if (logo_.id) d->AddImage(ImTextureRef(logo_.id), {cx - lw / 2, o.y + Px(22)}, {cx + lw / 2, o.y + Px(22) + lh});
    const float ty = o.y + Px(32) + lh;
    Wordmark(cx, ty, "STRANDED", 7);
    Wordmark(cx, ty + Px(25), "TOGETHER 2", 19);

    float y = ty + Px(72);
    const State& s = l_.s;
    const struct { Page page; Icon icon; const char* name; } items[] = {
        {Page::host, Icon::host, "Host"}, {Page::join, Icon::join, "Join"}, {Page::live, Icon::live, "Session"}, {Page::settings, Icon::settings, "Settings"}};
    for (const auto& it : items) {
        const ImVec2 p(o.x + Px(12), y), size(w - Px(24), Px(40)), q(p.x + size.x, p.y + size.y);
        const bool enabled = it.page != Page::live || s.play != Play::idle, active = page == it.page;
        ImGui::SetCursorScreenPos(p);
        ImGui::BeginDisabled(!enabled);
        if (ImGui::InvisibleButton(it.name, size, ImGuiButtonFlags_EnableNav) && enabled) { page = it.page; error.clear(); }
        const bool hovered = enabled && ImGui::IsItemHovered();
        ImGui::EndDisabled();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (active) {
            d->AddRectFilled(p, q, col::kCard, Px(8));
            d->AddRectFilled({p.x, p.y + Px(9)}, {p.x + Px(3), q.y - Px(9)}, col::kAccent, Px(2));
        } else if (hovered) d->AddRectFilled(p, q, col::Rgb(0x141A20), Px(8));
        const ImU32 fg = !enabled ? col::Rgb(0x55616C) : active ? col::kText : col::kDim;
        DrawIcon(d, it.icon, {p.x + Px(24), p.y + size.y / 2}, Px(17), active ? col::kAccent : fg);
        Put(active ? F().semibold : F().regular, kBody, {p.x + Px(45), p.y + (size.y - Px(kBody)) / 2}, fg, it.name);
        if (it.page == Page::live && Playing()) Dot({q.x - Px(16), p.y + size.y / 2}, 3.5f, ToneColor(s.live.valid ? s.live.tone : Tone::busy));
        y = q.y + Px(4);
    }

    // The state in one word, and the version.
    Tone tone = Tone::good;
    std::string text = "Ready to play";
    if (s.play == Play::starting) { tone = Tone::busy; text = "Starting the game"; }
    else if (s.play == Play::running) { tone = s.live.tone; text = s.live.state == "up" ? "Playing" : s.live.state == "rejected" || s.live.state == "failed" ? "Not connected" : "Connecting"; }
    else for (const Notice& n : st2::Notices(s)) if (n.blocks) { tone = Tone::bad; text = "Not ready"; break; }
    const float b = o.y + h - Px(56);
    d->AddLine({o.x + Px(16), b - Px(12)}, {o.x + w - Px(16), b - Px(12)}, col::kBorder);
    Dot({o.x + Px(26), b + Px(kSmall / 2)}, 4, ToneColor(tone));
    Put(F().semibold, kSmall, {o.x + Px(42), b}, col::kText, text);
    Put(F().regular, kLabel, {o.x + Px(42), b + Px(20)}, col::kFaint, "Version " + s.version);
    ImGui::EndChild();
}

// ---------------------------------------------------------------- shared parts
void App::Notices() {
    int id = 0;
    for (const Notice& n : st2::Notices(l_.s)) {
        ImGui::PushID(id++);
        if (Message("##notice", n.tone, n.title, n.text, n.button)) {
            if (n.fix == Fix::start_steam && shell_.open) shell_.open(L"steam://open/main");
            if (n.fix == Fix::pick_game && shell_.pick_folder)
                if (const fs::path p = shell_.pick_folder(); !p.empty() && !l_.PickGame(p)) Say(Tone::bad, "DS2.exe is not in that folder.");
        }
        ImGui::PopID();
    }
}

void App::Characters() {
    Label("YOUR CHARACTER");
    const struct { const char* key; const char* name; const char* text; } cards[] = {
        {"sam", "Sam", "Sam Porter Bridges, as you know him."}, {"tomorrow", "Tomorrow", "In a porter suit, with cargo on her back."}};
    Columns c;
    ImDrawList* d = ImGui::GetWindowDrawList();
    for (int i = 0; i < 2; ++i) {
        if (i) c.Next();
        const bool on = l_.s.set.model == cards[i].key;
        const ImVec2 p = ImGui::GetCursorScreenPos(), size(c.width, Px(96)), q(p.x + size.x, p.y + size.y);
        if (ImGui::InvisibleButton(cards[i].key, size, ImGuiButtonFlags_EnableNav) && !on) { l_.s.set.model = cards[i].key; l_.Save(); }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        d->AddRectFilled(p, q, on ? col::Fade(col::kAccent, 0.10f) : hovered ? col::kHover : col::kCard, Px(10));
        d->AddRect(p, q, on ? col::kAccent : hovered ? col::kBorderStrong : col::kBorder, Px(10), 0, std::max(1.0f, Px(on ? 1.5f : 1)));
        Portrait({p.x + Px(10), p.y + Px(10)}, Px(76), i == 1, on);
        const float x = p.x + Px(102), room = q.x - x - Px(36);
        Put(F().semibold, 17, {x, p.y + Px(18)}, col::kText, cards[i].name, room);
        ImGui::SetCursorScreenPos({x, p.y + Px(42)});
        Text(cards[i].text, col::kDim, kSmall, nullptr, room);
        if (on) {
            const ImVec2 k(q.x - Px(20), p.y + Px(20));
            d->AddCircleFilled(k, Px(9), col::kAccent);
            DrawIcon(d, Icon::check, k, Px(14), col::kOnAccent);
        }
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy(size);
    }
    c.End();
    if (l_.s.set.model != "sam" && l_.s.set.model != "tomorrow") Hint(Icon::person, col::kCool, "Set by hand in launcher.ini: " + l_.s.set.model);
}

void App::Footer() {
    const State& s = l_.s;
    const bool host = page == Page::host;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::Rgb(0x0E1217));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Px(32, 16));
    ImGui::BeginChild("##footer", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const ImVec2 o = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddLine(o, {o.x + ImGui::GetWindowWidth(), o.y}, col::kBorder);

    const Notice* blocked = nullptr;
    const auto notices = st2::Notices(s);
    for (const Notice& n : notices) if (n.blocks && !blocked) blocked = &n;
    const CodeCheck c = Check();
    const bool playing = Playing(), ready = !playing && !blocked && (host || c.state == CodeState::good);
    bool pressed;
    if (playing) pressed = Button("Show the session", Look::secondary, Icon::live, true, {210, 52});
    else pressed = Button(host ? "Start and host" : "Join the game", Look::primary, Icon::play, ready, {210, 52});
    ImGui::SameLine(0, Px(20));
    Tone tone = Tone::quiet;
    std::string text = host ? "Starts the game and opens your world. Friends can join at any time while you play."
                            : "Starts the game and takes you to the host. The host has to be playing already.";
    if (playing) text = "The game is running. What you change here counts from the next start.";
    else if (!error.empty()) { tone = Tone::bad; text = error; }
    else if (blocked) { tone = Tone::bad; text = blocked->title + ". See above for what to do."; }
    else if (note.until > time_) { tone = note.tone; text = note.text; }
    else if (!host && c.state != CodeState::good) text = c.state == CodeState::empty ? "First paste the code you got from the host." : "You cannot join with this code. The reason is below it.";
    const float room = Room(), high = F().regular->CalcTextSizeA(Px(kSmall), FLT_MAX, room - Px(25), text.c_str()).y;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, (Px(52) - high) / 2));
    Hint(ToneIcon(tone), ToneColor(tone), text, tone == Tone::bad ? col::kText : col::kDim);
    footer_ = ImGui::GetWindowHeight();
    ImGui::EndChild();
    if (pressed) {
        if (playing) page = Page::live;
        else Start(host ? Role::host : Role::guest, false);
    }
}

// ---------------------------------------------------------------- pages
void App::HostPage() {
    State& s = l_.s;
    Title("Host a game", "Your world and your save. Friends come in with the join code.");
    Notices();

    const std::string code = HostCode(s);
    BeginCard("##code");
    Label("YOUR JOIN CODE");
    if (code.empty()) {
        Text(s.set.lan ? "This PC is not in a network right now." : "The code appears as soon as Steam is running and you are logged in.", col::kDim);
    } else {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        Put(F().mono, 21, p, col::kAccent, code, Room());
        ImGui::Dummy({0, Px(27)});
        if (Button("Copy the code", Look::secondary, Icon::copy)) {
            if (shell_.copy) shell_.copy(code);
            Say(Tone::good, "Copied. Paste it into a message to your friends.");
        }
        ImGui::SameLine();
        if (Button("New code", Look::quiet, Icon::refresh, !Playing())) {
            l_.NewCode();
            Say(Tone::good, "This is your new code. The old one does not work any more.");
        }
        ImGui::SameLine(0, Px(12));
        ImGui::BeginGroup();
        Text(s.set.lan ? "LAN mode: only for PCs in your own network. It stays the same as long as this PC keeps its address."
                       : "It stays the same until you make a new one. Give it only to people you want in your world.", col::kDim, kSmall);
        ImGui::EndGroup();
    }
    EndCard();
    Gap(0);

    Columns c;
    ImGui::BeginGroup();
    Label("PLAYERS, YOU INCLUDED");
    std::vector<std::string> counts;
    for (int i = kMinPlayers; i <= kUsualPlayers; ++i) counts.push_back(std::to_string(i));
    const bool many = s.set.max_players > kUsualPlayers;
    counts.push_back(many ? std::to_string(s.set.max_players) : "+");
    int at = std::min(s.set.max_players, kUsualPlayers + 1) - kMinPlayers;
    if (Segmented("##players", counts, at, c.width)) { s.set.max_players = at + kMinPlayers; l_.Save(); }
    ImGui::EndGroup();
    if (s.saves.last < 0) {
        c.Next();
        Label("WHEN THE GAME STARTS");
        int start = s.set.continue_save ? 0 : 1;
        if (Segmented("##start", {"Continue newest save", "Stay in the menu"}, start, c.width)) { s.set.continue_save = start == 0; l_.Save(); }
        c.End();
    }
    if (many) {
        const auto step = [&](const char* id, Icon icon, int by) {
            const int n = s.set.max_players + by;
            if (Button(id, Look::secondary, icon, n > kUsualPlayers && n <= kMaxPlayers)) { s.set.max_players = n; l_.Save(); }
        };
        step("Fewer", Icon::minus, -1);
        ImGui::SameLine();
        step("More", Icon::plus, 1);
        ImGui::SameLine(0, Px(14));
        ImGui::BeginGroup();
        Hint(Icon::info, col::kWarn, "More than 8 players is allowed, up to 16, but hardly tested. Your upload has to carry all of them.");
        ImGui::EndGroup();
    }
    if (s.saves.last >= 0) BeginWith();
    Gap(0);
    Characters();
}

// The mod keeps saves of its own while one hosts. The game's menu does not know them, so they are chosen here.
void App::BeginWith() {
    State& s = l_.s;
    Label("WHEN THE GAME STARTS, PLAY ON FROM");
    std::vector<Begin> what{Begin::last_session, Begin::session_before, Begin::game_save, Begin::menu};
    std::vector<std::string> labels{"Last session", "Session before", "Newest game save", "The game's menu"};
    if (s.saves.before < 0) { what.erase(what.begin() + 1); labels.erase(labels.begin() + 1); }
    const Begin now = HowToBegin(s);
    int at = static_cast<int>(std::find(what.begin(), what.end(), now) - what.begin());
    if (Segmented("##begin", labels, at, 0)) {
        s.begin = what[static_cast<std::size_t>(at)];
        s.set.continue_save = s.begin != Begin::menu;
        l_.Save();
    }
    const auto when = [t = UnixMs()](std::int64_t ms) { return When(ms, t); };
    const std::string last = when(s.saves.last_ms), game = s.saves.game_ms ? when(s.saves.game_ms) : "";
    std::string text;
    Tone tone = Tone::quiet;
    switch (now) {
    case Begin::last_session:
        text = "Saved by the mod " + last + ". ";
        text += game.empty() ? "The game has no save of its own." : s.saves.newer() ? "The game's own newest save is older: " + game + "." : "The game's own newest save is newer: " + game + ".";
        if (!s.saves.newer()) tone = Tone::warn;
        break;
    case Begin::session_before: text = "Saved by the mod " + when(s.saves.before_ms) + ". Your last session was saved later, " + last + "."; tone = Tone::warn; break;
    case Begin::game_save:
        text = game.empty() ? "The game has no save of its own yet." : "Saved by the game " + game + ".";
        if (s.saves.newer()) { text += " Your last session was saved later, " + last + "."; tone = Tone::warn; }
        break;
    case Begin::menu: text = "The game's menu lists only its own saves. The mod's saves of your sessions are chosen here."; break;
    }
    Hint(tone == Tone::warn ? Icon::warning : Icon::info, tone == Tone::warn ? col::kWarn : col::kFaint, text);
}

void App::JoinPage() {
    State& s = l_.s;
    Title("Join a friend", "You play in the host's world. Your own saves are never opened or changed.");
    Notices();

    Label("JOIN CODE FROM THE HOST");
    const CodeCheck c = Check();
    const ImU32 border = c.state == CodeState::good ? col::Fade(col::kGood, 0.7f) : c.state == CodeState::empty ? 0 : col::Fade(col::kBad, 0.7f);
    const float paste = ButtonWidth("Paste", Icon::paste);
    if (Field("##typed", typed_code, "DST2-...", Room() - paste - Px(10), border, !Playing(), true)) error.clear();
    ImGui::SameLine(0, Px(10));
    if (Button("Paste", Look::secondary, Icon::paste, !Playing(), {0, 46}) && shell_.clipboard) {
        typed_code = Trim(shell_.clipboard());
        if (typed_code.size() > 400) typed_code.resize(400);
        error.clear();
    }
    if (c.state == CodeState::empty) Hint(Icon::info, col::kFaint, "The host finds the code on the Host page. If you copied it already, just press Paste.");
    else if (c.state == CodeState::good) {
        std::string text = c.code.version.empty() ? "The code is fine. It does not say which version the host has." : "The code is fine, and the host has the same version as you.";
        if (!c.code.steam_id()) text += " It leads to a PC in your own network.";
        Hint(Icon::check, col::kGood, text, col::kText);
    } else Hint(Icon::warning, col::kBad, c.text, col::kText);
    Gap(4);
    Characters();
    Gap(0);
    BeginCard("##how");
    Hint(Icon::info, col::kCool, "Your game loads the host's world by itself. What you do counts there and is saved by the host. Your key bindings and options come along.");
    EndCard();
    (void)s;
}

void App::LivePage() {
    const State& s = l_.s;
    const LiveView& v = s.live;
    Tone tone = v.tone;
    std::string title = v.title, text = v.text;
    if (s.play == Play::starting) {
        tone = Tone::busy;
        title = "Starting the game";
        text = "This can take a minute. You can leave this window open or close it; the game does not need it.";
    } else if (s.play == Play::closed) {
        tone = Tone::quiet;
        title = "The game is closed";
        text = s.role == Role::host ? "Your world is closed for the others too. The code stays the same for next time." : "The progress is in the host's save.";
    } else if (s.play == Play::idle) {
        tone = Tone::quiet;
        title = "Nothing is running";
        text = "Start a game on the Host or the Join page.";
    }
    Title("Session", s.role == Role::host ? "You are the host." : "You are playing in a friend's world.");
    const ImU32 color = ToneColor(tone);
    BeginCard("##state", col::Fade(color, 0.45f));
    const Icon icon = s.play == Play::closed || s.play == Play::idle ? Icon::info : tone == Tone::busy ? Icon::clock : tone == Tone::good ? Icon::check : Icon::warning;
    Badge(icon, color, 44);
    ImGui::BeginGroup();
    Text(title, col::kText, kHeading, F().semibold);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Px(5));
    Text(text, col::kDim, kSmall);
    ImGui::EndGroup();
    EndCard();

    int id = 0;
    const auto show = [&](const std::vector<Problem>& list) {
        for (const Problem& p : list) {
            ImGui::PushID(id++);
            Message("##problem", p.tone, p.title, p.advice);
            ImGui::PopID();
        }
    };
    show(s.after);
    if (s.play == Play::running) show(v.problems);
    if (s.play == Play::closed) {
        if (Button(s.role == Role::host ? "Back to Host" : "Back to Join", Look::secondary, s.role == Role::host ? Icon::host : Icon::join)) page = s.role == Role::host ? Page::host : Page::join;
        if (!s.after.empty()) {
            ImGui::SameLine();
            if (Button("Make a problem report", Look::secondary, Icon::zip)) Report();
        }
        return;
    }
    const auto code = [&] {
        if (s.role != Role::host || s.live_code.empty()) return;
        Gap(0);
        const float copy = ButtonWidth("Copy", Icon::copy);
        Label("JOIN CODE");
        const ImVec2 p = ImGui::GetCursorScreenPos();
        Put(F().mono, 16, {p.x, p.y + Px(8)}, col::kText, s.live_code, Room() - copy - Px(16));
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Room() - copy);
        const bool copied = note.until > time_;
        if (Button(copied ? "Copied" : "Copy", Look::secondary, copied ? Icon::check : Icon::copy)) {
            if (shell_.copy) shell_.copy(s.live_code);
            Say(Tone::good, "Copied.");
        }
    };
    const bool alone = v.players.size() < 2;
    if (s.play != Play::running || alone) code();
    if (s.play != Play::running || v.state == "rejected" || v.state == "failed" || v.state == "off") return;

    Gap(0);
    Label("PLAYERS");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    BeginCard("##players");
    ImDrawList* d = ImGui::GetWindowDrawList();
    bool first = true;
    for (const PlayerRow& r : v.players) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float width = Room(), high = Px(44);
        if (!first) d->AddLine({p.x, p.y}, {p.x + width, p.y}, col::kBorder);
        first = false;
        Dot({p.x + Px(8), p.y + high / 2}, 4, ToneColor(r.tone));
        const float name = p.x + Px(28), sync = p.x + width * 0.47f, ping = p.x + width - Px(62);
        Put(F().semibold, kBody, {name, p.y + Px(4)}, col::kText, Shorten(F().semibold, 12, r.name, sync - name - Px(14)), sync - name - Px(12));
        Put(F().regular, kLabel + 0.5f, {name, p.y + Px(23)}, col::kDim, r.doing, sync - name - Px(12));
        if (r.sync_known) {
            if (r.synced && !r.behind) {
                DrawIcon(d, Icon::check, {sync + Px(7), p.y + high / 2}, Px(15), col::kGood);
                Put(F().regular, kSmall, {sync + Px(22), p.y + Px(13)}, col::kDim, "Has everything", ping - sync - Px(30));
            } else {
                const std::string what = !r.behind ? "Getting the world" : r.missing.empty() ? "Still missing " + std::to_string(r.behind) : "Still missing " + r.missing;
                Put(F().regular, kLabel + 0.5f, {sync, p.y + Px(8)}, col::kText, Shorten(F().regular, 11, what, ping - sync - Px(18)), ping - sync - Px(16));
                ImGui::SetCursorScreenPos({sync, p.y + Px(29)});
                Bar(r.objects ? 1.0f - static_cast<float>(r.behind) / static_cast<float>(r.objects) : 0.05f, ping - sync - Px(24), col::kCool);
            }
        }
        if (r.ping >= 0) {
            const std::string ms = std::to_string(r.ping) + " ms";
            const ImU32 c = r.ping > 250 ? col::kBad : r.ping > 120 ? col::kWarn : col::kGood;
            Put(F().semibold, kSmall, {p.x + width - TextWidth(F().semibold, kSmall, ms), p.y + Px(13)}, c, ms);
        }
        ImGui::SetCursorScreenPos({p.x, p.y + high});
        ImGui::Dummy({width, 0});
    }
    EndCard();
    ImGui::PopStyleVar();
    if (!alone) code();
}

void App::SettingsPage() {
    State& s = l_.s;
    Title("Settings", "Everything here is remembered.");
    if (note.until > time_) Message("##note", note.tone, note.tone == Tone::good ? "Done" : "That did not work", note.text);

    Columns c;
    ImGui::BeginGroup();
    Label("YOUR NAME IN THE SESSION");
    const std::string& steam = s.steam.account.name;
    Field("##name", s.set.name, steam.empty() ? "Your Steam name" : Shorten(F().regular, 13, steam, c.width - Px(150)) + " (your Steam name)", c.width);
    if (ImGui::IsItemDeactivatedAfterEdit()) { s.set.name = CleanName(s.set.name); l_.Save(); }
    ImGui::EndGroup();
    c.Next();
    Label("CONNECTION WHEN YOU HOST");
    int lan = s.set.lan;
    if (Segmented("##transport", {"Steam", "LAN"}, lan, c.width)) { s.set.lan = lan != 0; l_.Save(); }
    c.End();
    if (!s.set.lan) Hint(Icon::steam, col::kFaint, "Steam finds the way to your friends, wherever they are. No open ports needed. When you join, the code decides.");
    else {
        BeginCard("##lan");
        const ImVec2 at = ImGui::GetCursorPos();
        ImGui::BeginGroup();
        Label("PORT");
        static std::string port;                    // while it is being typed
        static bool typing = false;
        if (!typing) port = std::to_string(s.set.port);
        Field("##port", port, "27020", Px(96));
        typing = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            const int n = std::atoi(port.c_str());
            if (ValidPort(n)) { s.set.port = n; l_.Save(); }
            else Say(Tone::bad, "A port is a number from 1024 to 65535.");
        }
        ImGui::EndGroup();
        ImGui::SetCursorPos({at.x + Px(116), at.y});
        ImGui::BeginGroup();
        Label("ADDRESS OF THIS PC");
        if (s.lan.empty()) Text("This PC is not in a network right now.", col::kDim);
        else {
            int which = 0;
            std::vector<std::string> names;
            for (std::size_t i = 0; i < s.lan.size() && i < 3; ++i) {
                names.push_back(s.lan[i].ip);
                if (s.lan[i].ip == s.set.lan_address) which = static_cast<int>(i);
            }
            if (Segmented("##address", names, which, std::min(Room(), Px(160) * static_cast<float>(names.size())))) { s.set.lan_address = s.lan[which].ip; l_.Save(); }
            Hint(Icon::network, col::kFaint, "Network: " + s.lan[which].adapter);
        }
        ImGui::EndGroup();
        Text("For PCs in the same network, or in a VPN that connects them. The join code on the Host page then contains this address. "
             "When Windows asks whether the game may use the network, allow it.", col::kDim, kSmall);
        EndCard();
    }
    Gap(2);

    Label("THE GAME");
    BeginCard("##game");
    const float change = ButtonWidth("Change", Icon::folder);
    const float top = ImGui::GetCursorPosY(), room = Room() - change - Px(16);
    if (s.game.dir.empty()) Text("Not found", col::kText, kBody, F().semibold, room);
    else {
        Text(PathText(s.game.dir), col::kText, kBody, nullptr, room);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Px(5));
        const bool known = s.game.build == kKnownBuild;
        Text(s.game.build.empty() ? "Version not known" : "Build " + s.game.build + (known ? ", the one the mod was made for" : ", new to the mod"), known ? col::kDim : col::kWarn, kSmall, nullptr, room);
    }
    const float bottom = ImGui::GetCursorPosY();
    ImGui::SetCursorPos({ImGui::GetWindowWidth() - Px(18) - change, top});
    if (Button("Change", Look::secondary, Icon::folder, !Playing()) && shell_.pick_folder)
        if (const fs::path p = shell_.pick_folder(); !p.empty()) {
            if (l_.PickGame(p)) Say(Tone::good, "The launcher now uses this game folder.");
            else Say(Tone::bad, "DS2.exe is not in that folder.");
        }
    ImGui::SetCursorPosY(std::max(bottom, ImGui::GetCursorPosY()));
    ImGui::Dummy({0, 0});
    EndCard();
    Gap(2);

    Label("HELP");
    if (Button("Make a problem report", Look::secondary, Icon::zip)) Report();
    ImGui::SameLine();
    if (Button("Open log folder", Look::secondary, Icon::folder) && shell_.open) shell_.open(l_.folders().instance);
    ImGui::SameLine();
    if (Button("Remove from the game", Look::secondary, Icon::trash, !Playing() && !s.game.dir.empty())) question = Question::remove;
    Hint(Icon::info, col::kFaint, "A report holds logs and settings, and the names of players. Join codes, account numbers and saves are left out.");
}

// ---------------------------------------------------------------- questions
void App::Questions() {
    if (question == Question::none) return;
    if (!ImGui::IsPopupOpen("##question")) ImGui::OpenPopup("##question");
    const ImGuiViewport* v = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({v->Pos.x + v->Size.x / 2, v->Pos.y + v->Size.y / 2}, 0, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({Px(520), 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Px(26, 22));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Px(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.0f, Px(1)));
    ImGui::PushStyleColor(ImGuiCol_Border, col::kBorderStrong);
    const bool open = ImGui::BeginPopupModal("##question", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (!open) return;
    const bool foreign = question == Question::foreign_dll;
    Text(foreign ? "Another mod is in the game folder" : "Remove Stranded Together 2 from the game?", col::kText, kHeading, F().semibold);
    Text(foreign ? "There is a winhttp.dll that does not belong to Stranded Together 2. Only one of the two can be there.\n\nIf you go on, the other file is kept beside it as winhttp.dll.before-st2 and "
                   "does nothing for now. \"Remove from the game\" in Settings brings it back."
                 : "This deletes the mod's winhttp.dll from the game folder and puts back a file that was there before. Your saves are not touched. "
                   "Your settings and logs stay; the next start from here installs the mod again.", col::kDim);
    Gap(4);
    const bool yes = Button(foreign ? "Go on and start" : "Remove", Look::primary);
    ImGui::SameLine();
    const bool no = Button("Cancel", Look::secondary) || ImGui::IsKeyPressed(ImGuiKey_Escape);
    if (yes || no) { question = Question::none; ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
    if (yes && foreign) Start(page == Page::join ? Role::guest : Role::host, true);
    if (yes && !foreign) {
        std::string why;
        if (l_.Remove(why)) Say(Tone::good, "The mod is out of the game folder.");
        else Say(Tone::bad, why);
    }
}

} // namespace st2::ui
