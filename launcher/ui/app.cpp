// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "app.hpp"

#include <algorithm>
#include <cmath>

#include "../../native/mod/characters.hpp"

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

struct Choice { std::string text; bool main = false, on = true; };
// A card that says something, with buttons at its right, or a bar for how far something is. Which button was pressed, or -1.
int Card(const char* id, Tone tone, const std::string& title, const std::string& text, const std::vector<Choice>& buttons, float part = -1) {
    int pressed = -1;
    const ImU32 color = ToneColor(tone);
    BeginCard(id, col::Fade(color, 0.45f));
    Badge(ToneIcon(tone), color, 34);
    ImGui::BeginGroup();
    float side = buttons.empty() ? 0 : Px(8);
    for (const Choice& b : buttons) side += ButtonWidth(b.text, Icon::none) + Px(8);
    const float room = Room() - side;
    const float top = ImGui::GetCursorPosY();
    Text(title, col::kText, kBody, F().semibold, room);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Px(5));
    Text(text, col::kDim, kSmall, nullptr, room);
    if (part >= 0) Bar(part, room, col::kCool);
    ImGui::EndGroup();
    float x = ImGui::GetWindowWidth() - Px(18) - side + Px(16);
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        ImGui::SameLine();
        ImGui::SetCursorPos({x, top + Px(2)});
        if (Button(buttons[i].text, buttons[i].main ? Look::primary : Look::secondary, Icon::none, buttons[i].on)) pressed = static_cast<int>(i);
        x += ButtonWidth(buttons[i].text, Icon::none) + Px(8);
    }
    EndCard();
    return pressed;
}
bool Message(const char* id, Tone tone, const std::string& title, const std::string& text, const std::string& button = "") {
    return Card(id, tone, title, text, button.empty() ? std::vector<Choice>() : std::vector<Choice>{{button}}) == 0;
}

// Two columns of the same width: Columns c; ...; c.Next(); ...; c.End();
struct Columns {
    float left = ImGui::GetCursorPosX(), top = ImGui::GetCursorPosY(), gap = Px(20), width = (Room() - gap) / 2, bottom = 0;
    void Next() { bottom = ImGui::GetCursorPosY(); ImGui::SetCursorPos({left + width + gap, top}); ImGui::BeginGroup(); }
    void End() { ImGui::EndGroup(); ImGui::SetCursorPos({left, std::max(bottom, ImGui::GetCursorPosY())}); ImGui::Dummy({0, 0}); }
};

// A character of the list, by what is in the settings; nullptr: somebody wrote it there by hand.
const Character* Find(const std::string& key) {
    for (const Character& c : kCharacters) if (key == c.key) return &c;
    return nullptr;
}
std::string NameOf(const std::string& key) { const Character* c = Find(key); return c ? c->name : key; }
// Sam and Tomorrow.
bool Recommended(const Character& c) { return std::string_view(c.key) == kHostCharacter || std::string_view(c.key) == kRecommendedCharacter; }
// Sam, Tomorrow, then the others as they come.
std::vector<const Character*> InOrder() {
    std::vector<const Character*> all;
    for (const Character& c : kCharacters) all.push_back(&c);
    const auto rank = [](const Character* c) { return std::string_view(c->key) == kHostCharacter ? 0 : Recommended(*c) ? 1 : 2; };
    std::ranges::stable_sort(all, {}, rank);
    return all;
}

// A frame to press, for what is drawn on it afterwards.
bool Pad(const char* id, ImVec2 size, bool on) {
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
    const bool pressed = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav), hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, q, on ? col::Fade(col::kAccent, 0.10f) : hovered ? col::kHover : col::kCard, Px(10));
    d->AddRect(p, q, on ? col::kAccent : hovered ? col::kBorderStrong : col::kBorder, Px(10), 0, std::max(1.0f, Px(on ? 1.5f : 1)));
    return pressed;
}
// Name, one line below it, and a mark on the chosen one. `tag`: a word in the corner.
bool CharacterCard(const char* id, ImVec2 size, bool on, const std::string& name, const std::string& note, const char* tag = "") {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = Pad(id, size, on);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float x = p.x + Px(16), right = p.x + size.x - Px(14), mark = on ? Px(24) : 0;
    float tag_width = *tag ? TextWidth(F().semibold, kLabel, tag) + Px(16) : 0;
    if (TextWidth(F().semibold, 17, name.c_str()) + tag_width + mark + Px(6) > right - x) tag_width = 0;       // the name comes first
    const float high = Px(note.empty() ? 17.0f : 38.0f), y = std::floor(p.y + (size.y - high) / 2);
    Put(F().semibold, 17, {x, y - Px(2)}, col::kText, name, right - x - tag_width - mark - Px(6));
    if (!note.empty()) Put(F().regular, kSmall, {x, y + Px(21)}, col::kDim, note, right - x);
    float at = right;
    if (on) {
        d->AddCircleFilled({at - Px(9), y + Px(7)}, Px(9), col::kAccent);
        DrawIcon(d, Icon::check, {at - Px(9), y + Px(7)}, Px(14), col::kOnAccent);
        at -= mark;
    }
    if (tag_width > 0) {
        d->AddRectFilled({at - tag_width, y - Px(3)}, {at, y + Px(17)}, col::Fade(col::kAccent, 0.16f), Px(5));
        Put(F().semibold, kLabel, {at - tag_width + Px(8), y}, col::kAccent, tag);
    }
    return pressed;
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
    if (!shell_.clipboard || Playing() || l_.s.Updating() || popup != Popup::none || !l_.s.placed) return;
    const std::string text = shell_.clipboard();
    if (text.empty() || text == offered_ || text.size() > 400) return;
    const CodeCheck c = CheckCode(text, l_.s.set.host_secret, l_.s.version);
    if (!c.joins() && c.state != CodeState::version) return;
    offered_ = text;
    const std::string code = FormatCode(c.code);
    if (code == typed_code) return;
    typed_code = code;
    page = Page::join;
    error.clear();
    Say(Tone::good, "The code from your clipboard was filled in.");
}

bool App::Blocked() const {
    const auto all = st2::Notices(l_.s);
    return std::ranges::any_of(all, [](const Notice& n) { return n.blocks; });
}

void App::Start(Role role, bool alone) {
    error.clear();
    start_role_ = role;
    start_alone_ = alone;
    start_dropped_ = false;
    l_.LookAround();
    if (role == Role::guest || Blocked()) StartNow();
    else l_.StartBackup();                  // Work goes on when it is done
}
void App::Work() {
    if (!l_.BackupDone(backup_error) || start_dropped_) return;
    if (backup_error.empty()) StartNow();
    else popup = Popup::backup_failed;
}
std::string App::CopyText() const {
    const State& s = l_.s;
    if (s.copy_stopping) return "Stopping after the file it is at.";
    if (!s.copy_total) return "Looking at your saves before the start.";
    return "Copying your saves: " + std::to_string(s.copy_done) + " of " + std::to_string(s.copy_total) + ". The game starts when that is done.";
}
void App::CopyButtons(ImVec2 size) {
    if (Button("Start without a copy", Look::secondary, Icon::play, !l_.s.copy_stopping, size)) l_.StopBackup();
    ImGui::SameLine(0, Px(8));
    if (Button("Cancel", Look::quiet, Icon::cross, !l_.s.copy_stopping, {0, size.y})) { start_dropped_ = true; l_.StopBackup(); }
}
void App::StartNow() {
    if (l_.Start(start_role_, Check().code, error, start_alone_)) page = Page::live;
}

void App::PickSaves() {
    const fs::path p = shell_.pick_folder ? shell_.pick_folder() : fs::path();
    if (p.empty()) return;
    if (FindSaveFolder(p).empty()) { error = "There are no saves in that folder."; return; }
    error.clear();
    l_.s.set.test.save_folder = p;
    l_.Save();
}

void App::Report() {
    const fs::path zip = l_.Report();
    if (page != Page::debug) page = Page::settings;                  // they show how it went
    if (zip.empty()) { Say(Tone::bad, "The report could not be written. " + LastErrorText()); return; }
    Say(Tone::good, "The report is " + PathText(zip.filename()) + ". Send this file with a few words about what happened.");
    if (shell_.show_file) shell_.show_file(zip);
}

void App::Frame(double time) {
    time_ = time;
    moving_ = l_.s.play == Play::starting || l_.s.test_runs || l_.s.copying || l_.s.update.step != UpdateStep::idle || note.until > time;
    Work();
    if (page == Page::debug && !l_.s.set.debug) page = Page::settings;
    if (l_.s.play != last_play_) {
        if (Playing() && last_play_ != Play::starting) page = Page::live;
        last_play_ = l_.s.play;
    }
    const ImGuiViewport* v = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(v->Pos);
    ImGui::SetNextWindowSize(v->Size);
    ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::BeginDisabled(l_.s.Installing());
    Sidebar();
    ImGui::SameLine(0, 0);
    ImGui::BeginGroup();
    const bool placed = l_.s.placed, footer = placed && (page == Page::host || page == Page::join);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Px(32, 24));
    if (page != last_page_) ImGui::SetNextWindowScroll({0, 0});
    last_page_ = page;
    ImGui::BeginChild("##page", {0, footer ? ImGui::GetContentRegionAvail().y - footer_ : 0}, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, Px(10, 10));
    if (!placed) PlacePage();
    else switch (page) {
    case Page::host: HostPage(); break;
    case Page::join: JoinPage(); break;
    case Page::live: LivePage(); break;
    case Page::settings: SettingsPage(); break;
    case Page::debug: DebugPage(); break;
    }
    ImGui::PopStyleVar();
    overflowed = ImGui::GetScrollMaxY() > 0;
    ImGui::EndChild();
    if (footer) Footer();
    ImGui::EndGroup();
    ImGui::EndDisabled();
    Popups();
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
        {Page::host, Icon::host, "Host"}, {Page::join, Icon::join, "Join"}, {Page::live, Icon::live, "Session"}, {Page::settings, Icon::settings, "Settings"}, {Page::debug, Icon::debug, "Debug"}};
    for (const auto& it : items) {
        if (it.page == Page::debug && !s.set.debug) continue;
        const ImVec2 p(o.x + Px(12), y), size(w - Px(24), Px(40)), q(p.x + size.x, p.y + size.y);
        const bool enabled = s.placed && (it.page != Page::live || s.play != Play::idle), active = s.placed && page == it.page;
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
        if (it.page == Page::debug && s.test_runs) Dot({q.x - Px(16), p.y + size.y / 2}, 3.5f, col::kCool);
        if (it.page == Page::live && Playing()) Dot({q.x - Px(16), p.y + size.y / 2}, 3.5f, ToneColor(s.live.valid ? s.live.tone : Tone::busy));
        y = q.y + Px(4);
    }

    // The state in one word, and the version.
    Tone tone = Tone::good;
    std::string text = "Ready to play";
    if (s.play == Play::starting) { tone = Tone::busy; text = "Starting the game"; }
    else if (s.play == Play::running) { tone = s.live.tone; text = s.live.state == "up" ? "Playing" : s.live.state == "rejected" || s.live.state == "failed" ? "Not connected" : "Connecting"; }
    else if (s.test_runs) { tone = Tone::busy; text = "Local test"; }
    else if (s.Updating() && s.update.step != UpdateStep::stuck) { tone = Tone::busy; text = "Updating"; }
    else if (Blocked()) { tone = Tone::bad; text = "Not ready"; }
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
        if (n.fix == Fix::update) continue;
        ImGui::PushID(id++);
        if (Message("##notice", n.tone, n.title, n.text, n.button)) {
            if (n.fix == Fix::start_steam && shell_.open) shell_.open(L"steam://open/main");
            if (n.fix == Fix::open_folder && shell_.open) shell_.open(l_.folders().own);
            if (n.fix == Fix::look) LookForUpdate();
        }
        ImGui::PopID();
    }
}

bool App::UpdateCard(bool offer) {
    const State& s = l_.s;
    const UpdateView& u = s.update;
    const std::string why = WhyNoUpdate(s);
    if (s.Installing()) {
        Card("##update", Tone::busy, "Installing version " + u.version, "The launcher starts again by itself. It cannot be closed for a moment.", {});
    } else if (u.step == UpdateStep::stuck) {
        Card("##update", Tone::bad, "Version " + u.version + " was not installed", u.error, {});
    } else if (s.Updating()) {
        if (Card("##update", Tone::busy, "Loading version " + u.version, "It comes from the mod's page on GitHub.", {{"Cancel"}}, u.part) == 0) l_.CancelUpdate();
    } else if (!u.error.empty()) {
        // After an interrupted one the launcher does not know which version it was: then it is the newest.
        const Release* again = Pick(u.all, s.version, u.version);
        std::vector<Choice> b;
        if (again) b.push_back({"Try again", false, why.empty()});
        b.push_back({"Open the page"});
        const int pressed = Card("##update", Tone::bad, u.version.empty() ? "The last update did not work" : "Version " + u.version + " was not installed", u.error, b);
        if (pressed == 0 && again) UpdateTo(std::string(again->version));
        else if (pressed >= 0) OpenPage(u.version);
    } else if (!u.updated_to.empty()) {
        if (Message("##update", Tone::good, "You have version " + u.updated_to + " now", "Your friends need it too. If you host, send them your code again.", "Fine")) l_.SeenUpdate();
    } else if (const Release* r = offer ? Pick(u.all, s.version) : nullptr) {
        const std::string version = r->version;
        const int pressed = Card("##update", Tone::busy, "Version " + version + " is there",
                                 "You have " + s.version + ". " + (why.empty() ? "Everybody you play with needs the same version: update together." : why), {{"Update", true, why.empty()}, {"What is new"}});
        if (pressed == 0) UpdateTo(version);
        if (pressed == 1) OpenPage(version);
    } else return false;
    return true;
}

void App::UpdateTo(const std::string& version) {
    if (page != Page::host && page != Page::settings) {
        // The new launcher opens on the Join page with the same code.
        l_.s.set.role = Role::guest;
        if (const CodeCheck c = Check(); c.joins() || c.state == CodeState::version) l_.s.set.join_code = FormatCode(c.code);
        l_.Save();
    }
    l_.Update(version);
}

void App::HostVersion(const std::string& theirs) {
    const State& s = l_.s;
    const UpdateView& u = s.update;
    if (s.Updating() || (!u.error.empty() && u.version == theirs)) return;       // the other card says all
    const std::string title = "The host has version " + theirs, mine = "You have " + s.version + ". ";
    const bool asked = u.wanted == theirs;
    if (CompareVersions(theirs, s.version) < 0) Message("##host", Tone::warn, title, mine + "The host has to update to play with you.");
    else if (Pick(u.all, s.version, theirs)) {
        const std::string why = WhyNoUpdate(s);
        const int pressed = Card("##host", Tone::warn, title, mine + (why.empty() ? "You need the same one to join." : why), {{"Update to " + theirs, true, why.empty()}, {"What is new"}});
        if (pressed == 0) UpdateTo(theirs);
        if (pressed == 1) OpenPage(theirs);
    } else if (u.step == UpdateStep::looking) Message("##host", Tone::busy, title, mine + "Looking for it on the mod's page.");
    else if (asked && u.looked && u.look_error.empty()) {
        if (Message("##host", Tone::bad, title, mine + "Version " + theirs + " is not on the mod's page, or cannot be taken from there. Ask the host where it is from.", "Open the page")) OpenPage("");
    } else if (Message("##host", Tone::warn, title, mine + (asked && !u.look_error.empty() ? u.look_error : "You need the same one to join."), "Look for version " + theirs)) l_.LookForUpdate(theirs);
}

std::string& App::Picked(Whose whose) {
    Settings& set = l_.s.set;
    return whose == Whose::player ? set.character : whose == Whose::test_host ? set.test.host : set.test.guest;
}

std::string& App::PickedSuit(Whose whose) {
    Settings& set = l_.s.set;
    return whose == Whose::player ? set.suit : whose == Whose::test_host ? set.test.host_suit : set.test.guest_suit;
}

void App::SuitButton(const char* id, Whose whose, float width) {
    const Role role = whose == Whose::test_host ? Role::host : whose == Whose::test_guest ? Role::guest : page == Page::join ? Role::guest : Role::host;
    if (suits.empty() || CharacterFor(Picked(whose), role) != kRecommendedCharacter) return;
    std::string name = kOwnSuit;            // also for a key that is not in the list any more
    for (const SuitColour& c : suits) if (PickedSuit(whose) == c.key) name = c.name;
    if (CharacterCard(id, {width, Px(42)}, false, "Suit: " + name, "", "Change")) PickSuit(whose);
}

// The two recommended ones at hand, all the others behind the third card.
void App::Characters(Role role) {
    Label("YOUR CHARACTER");
    const std::string now = CharacterFor(l_.s.set.character, role);
    const float gap = Px(12), width = (Room() - 2 * gap) / 3;
    bool shown = false;
    for (const Character* c : InOrder()) {
        if (!Recommended(*c)) break;
        const bool on = now == c->key;
        shown |= on;
        if (CharacterCard(c->key, {width, Px(68)}, on, c->name, c->note, Recommended(*c) ? "Recommended" : "")) { l_.s.set.character = c->key; l_.Save(); }
        ImGui::SameLine(0, gap);
    }
    const int more = static_cast<int>(std::size(kCharacters)) - 2;
    if (CharacterCard("##more", {width, Px(68)}, !shown, shown ? "More characters" : NameOf(now), shown ? std::to_string(more) + " others to choose from" : "Press to choose another one")) PickCharacter(Whose::player, role);
    SuitButton("##suit", Whose::player, 2 * width + gap);
}

void App::CharacterButton(const char* id, Whose whose, float width) {
    const Role role = whose == Whose::test_host ? Role::host : Role::guest;
    if (CharacterCard(id, {width, Px(42)}, false, NameOf(CharacterFor(Picked(whose), role)), "", "Change")) PickCharacter(whose, role);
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
    const bool playing = Playing(), copying = l_.s.copying, ready = !playing && !blocked && !copying && (host || c.joins());
    bool pressed = false;
    if (copying) CopyButtons({210, 52});
    else if (playing) pressed = Button("Show the session", Look::secondary, Icon::live, true, {210, 52});
    else pressed = Button(host ? "Start and host" : "Join the game", Look::primary, Icon::play, ready, {210, 52});
    ImGui::SameLine(0, Px(20));
    Tone tone = Tone::quiet;
    std::string text = !host ? "Starts the game. It waits in its main menu until the host's world is there, then loads it by itself."
                     : StartValue(s) == "menu" ? "Starts the game. Choose a save in its main menu. Friends can join at any time."
                                                    : "Starts the game and loads your world. Friends can join at any time.";
    if (playing) text = "The game is running. What you change here counts from the next start.";
    else if (copying) { tone = Tone::busy; text = CopyText(); }
    else if (!error.empty()) { tone = Tone::bad; text = error; }
    else if (blocked && blocked->fix == Fix::update) { tone = blocked->tone; text = blocked->title + ". " + blocked->text; }
    else if (blocked) { tone = Tone::bad; text = blocked->title + ". See above for what to do."; }
    else if (note.until > time_) { tone = note.tone; text = note.text; }
    else if (!host && !c.joins()) text = c.state == CodeState::empty ? "First paste the code you got from the host." : "You cannot join with this code. The reason is below it.";
    const float room = Room(), high = F().regular->CalcTextSizeA(Px(kSmall), FLT_MAX, room - Px(25), text.c_str()).y;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, (Px(52) - high) / 2));
    Hint(ToneIcon(tone), ToneColor(tone), text, tone == Tone::bad ? col::kText : col::kDim);
    footer_ = ImGui::GetWindowHeight();
    ImGui::EndChild();
    if (pressed) {
        if (playing) page = Page::live;
        else Start(host ? Role::host : Role::guest);
    }
}

// ---------------------------------------------------------------- pages
void App::HostPage() {
    State& s = l_.s;
    Title("Host a game", "Your world and your save. Friends come in with the join code.");
    UpdateCard(true);
    Notices();

    const std::string code = HostCode(s);
    BeginCard("##code");
    Label("YOUR JOIN CODE");
    if (code.empty()) {
        const std::string gone = MissingAddress(s);
        Text(!gone.empty() ? "The address you chose, " + gone + ", is not there right now. Start the VPN or choose another one in Settings."
             : s.set.lan   ? std::string("This PC is not in a network right now.")
                           : std::string("The code appears as soon as Steam is running and you are logged in."), col::kDim);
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

    Label("PLAYERS, YOU INCLUDED");
    std::vector<std::string> counts;
    for (int i = kMinPlayers; i <= kUsualPlayers; ++i) counts.push_back(std::to_string(i));
    const bool many = s.set.max_players > kUsualPlayers;
    counts.push_back(many ? std::to_string(s.set.max_players) : "+");
    int at = std::min(s.set.max_players, kUsualPlayers + 1) - kMinPlayers;
    if (Segmented("##players", counts, at, 0)) { s.set.max_players = at + kMinPlayers; l_.Save(); }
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
    BeginWith();
    Gap(0);
    Characters(Role::host);
    BackupLine();
}

// The mod keeps saves of its own while one hosts. The game's menu offers the newest one, the others are chosen here.
void App::BeginWith() {
    State& s = l_.s;
    const std::vector<Save>& all = s.saves.all;
    Label("THE GAME STARTS WITH");
    std::vector<std::string> labels{"Its main menu", "The newest save"};
    if (all.size() > 1) labels.push_back("Another save");
    const std::string now = StartValue(s);
    const std::size_t which = static_cast<std::size_t>(std::ranges::find(all, now, &Save::start) - all.begin());
    const int was = now == "menu" ? 0 : which ? 2 : 1;
    int at = was;
    if (Segmented("##begin", labels, at, 0)) {
        if (at == 2) popup = Popup::saves;                            // nothing has changed until one is picked there
        else s.begin = at && !all.empty() ? all[0].start : "";
    }
    const auto say = [&](const Save& x) { return (x.game() ? "The game saved it: " : "Your session: ") + Describe(x, UnixMs()) + "."; };
    const bool first = s.saves.session_first();
    // What is not as expected comes first: a small window shows only one line here without scrolling.
    if (!s.saves.trouble.empty()) Hint(Icon::warning, col::kWarn, s.saves.trouble);
    if (was == 2) Hint(Icon::warning, col::kWarn, "The newest save is another one: " + Describe(all[0], UnixMs()) + ".");
    else if (s.saves.longer > 0 && (was || first)) Hint(Icon::warning, col::kWarn, "Another save was played longer: " + Describe(all[static_cast<std::size_t>(s.saves.longer)], UnixMs()) + ".");
    if (was) Hint(Icon::info, col::kFaint, say(all[which]));
    else if (all.empty()) Hint(Icon::info, col::kFaint, "There is no save yet. Begin a new game there.");
    else Hint(Icon::info, col::kFaint, first ? "Its first entry goes on with your session: " + Describe(all[0], UnixMs()) + "." : "You choose there: go on, load a save, or begin a new game.");
}

void App::BackupLine() {
    const Backup& b = l_.s.backup;
    const std::string open = "Open the copies";
    const float width = Room() - ButtonWidth(open, Icon::folder) - Px(16), top = ImGui::GetCursorPosY(), left = ImGui::GetCursorPosX(), side = left + Room() - ButtonWidth(open, Icon::folder);
    ImGui::SetCursorPosY(top + Px(8));
    Hint(Icon::copy, col::kFaint, b.made_ms ? "Your saves are copied before every start. Last copy: " + When(b.made_ms, UnixMs()) + "." : "Your saves are copied before every start. There is no copy yet.", col::kDim, width);
    const float bottom = ImGui::GetCursorPosY();
    ImGui::SetCursorPos({side, top});
    if (Button(open, Look::quiet, Icon::folder, b.made_ms != 0) && shell_.open) shell_.open(l_.BackupFolder());
    ImGui::SetCursorPos({left, std::max(bottom, ImGui::GetCursorPosY())});
    ImGui::Dummy({0, 0});
}

void App::JoinPage() {
    Title("Join a friend", "You play in the host's world. Your own saves are never opened or changed.");
    const CodeCheck c = Check();
    // With a host's code it is the host's version that counts, not the newest one.
    const bool newer_host = c.state == CodeState::version && ValidVersion(c.code.version);
    UpdateCard(!c.joins() && !newer_host);
    Notices();

    Label("JOIN CODE FROM THE HOST");
    const ImU32 border = c.state == CodeState::good ? col::Fade(col::kGood, 0.7f) : c.state == CodeState::older ? col::Fade(col::kWarn, 0.7f) : c.state == CodeState::empty ? 0 : col::Fade(col::kBad, 0.7f);
    const float paste = ButtonWidth("Paste", Icon::paste);
    if (Field("##typed", typed_code, "DST2-...", Room() - paste - Px(10), border, !Playing(), true)) error.clear();
    ImGui::SameLine(0, Px(10));
    if (Button("Paste", Look::secondary, Icon::paste, !Playing(), {0, 46}) && shell_.clipboard) {
        typed_code = Trim(shell_.clipboard());
        if (typed_code.size() > 400) typed_code.resize(400);
        error.clear();
    }
    // What the host said in the last game is newer than what is in the code.
    const std::string& said = l_.s.live.host_version;
    const bool other_said = !newer_host && !said.empty() && !Playing() && (c.state == CodeState::empty || (c.joins() && FormatCode(c.code) == l_.s.set.join_code));
    if (c.state == CodeState::empty) Hint(Icon::info, col::kFaint, "The host finds the code on the Host page. If you copied it already, just press Paste.");
    else if (c.state == CodeState::good) {
        std::string text = other_said ? "The code is fine." : c.code.version.empty() ? "The code is fine. It does not say which version the host has." : "The code is fine, and the host has the same version as you.";
        if (!c.code.steam_id()) text += " It leads to a PC in your own network.";
        Hint(Icon::check, col::kGood, text, col::kText);
        if (const Release* r = other_said ? nullptr : Pick(l_.s.update.all, l_.s.version)) Hint(Icon::info, col::kFaint, "Version " + r->version + " is there, but your host still had " + l_.s.version + ". Update together.");
    } else if (!newer_host) Hint(Icon::warning, c.state == CodeState::older ? col::kWarn : col::kBad, c.text, col::kText);
    if (newer_host) HostVersion(c.code.version);
    else if (other_said) HostVersion(said);
    Gap(4);
    Characters(Role::guest);
    Gap(0);
    BeginCard("##how");
    Hint(Icon::info, col::kCool, "Your game waits in its main menu for the host and loads the host's world by itself. What you do counts there and is saved by the host. Your key bindings and options come along.");
    EndCard();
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
            if (Message("##problem", p.tone, p.title, p.advice, p.look ? "Look for an update" : "")) LookForUpdate();
            ImGui::PopID();
        }
    };
    show(s.after);
    if (s.play == Play::running) show(v.problems);
    if (s.play == Play::closed) {
        if (!v.host_version.empty()) {
            UpdateCard(false);
            HostVersion(v.host_version);
        }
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
            // All of them: a VPN is often the last one. -1: the chosen one is not there, so none is marked.
            const int count = static_cast<int>(s.lan.size());
            int which = s.set.lan_address.empty() ? 0 : -1;
            for (int i = 0; i < count; ++i) if (s.lan[i].ip == s.set.lan_address) which = i;
            const float one = std::min(Room() / 3, Px(160));
            for (int row = 0; row < count; row += 3) {
                std::vector<std::string> names;
                for (int i = row; i < count && i < row + 3; ++i) names.push_back(s.lan[i].ip);
                int in_row = which >= row && which < row + 3 ? which - row : -1;
                if (Segmented(("##address" + std::to_string(row)).c_str(), names, in_row, one * static_cast<float>(names.size()))) { which = row + in_row; s.set.lan_address = s.lan[which].ip; l_.Save(); }
            }
            if (which >= 0) Hint(Icon::network, col::kFaint, "Network: " + s.lan[which].adapter);
            else Hint(Icon::warning, col::kWarn, "The address you chose, " + s.set.lan_address + ", is not there right now. Start the VPN or choose another one.");
        }
        ImGui::EndGroup();
        Text("For PCs in the same network, or in a VPN that connects them. The join code on the Host page then contains this address. "
             "When Windows asks whether the game may use the network, allow it.", col::kDim, kSmall);
        EndCard();
    }
    Gap(2);

    Label("THE GAME");
    BeginCard("##game");
    Text(PathText(s.game.dir), col::kText);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Px(5));
    const bool known = s.game.build == kKnownBuild;
    Text(s.game.build.empty() ? "Version not known" : "Build " + s.game.build + (known ? ", the one the mod was made for" : ", new to the mod"), known ? col::kDim : col::kWarn, kSmall);
    EndCard();
    Gap(2);

    NewVersions();
    Gap(2);

    Label("HELP");
    if (Button("Make a problem report", Look::secondary, Icon::zip)) Report();
    ImGui::SameLine();
    if (Button("Open the mod's folder", Look::secondary, Icon::folder) && shell_.open) shell_.open(l_.folders().instance);
    Hint(Icon::info, col::kFaint, "A report holds logs and settings, and the names of players. Join codes, account numbers and saves are left out.");
    Hint(Icon::trash, col::kFaint, "To take the mod out, delete StrandedTogether2.exe, winhttp.dll and the folder stranded_together_2 from the game's folder. The saves of your sessions and the copies of your saves are in that folder: keep them if you want them.");
    Gap(2);

    Label("DEBUG MODE");
    int debug = s.set.debug;
    if (Segmented("##debug", {"Off", "On"}, debug, Px(180))) { s.set.debug = debug != 0; l_.Save(); }
    ImGui::SameLine(0, Px(16));
    ImGui::BeginGroup();
    Text("Adds a page with a test of two games on this PC, a start without friends, and the log. Nobody needs it to play.", col::kDim, kSmall);
    ImGui::EndGroup();
}

void App::NewVersions() {
    State& s = l_.s;
    const UpdateView& u = s.update;
    Label("LOOK FOR A NEW VERSION WHEN THE LAUNCHER STARTS");
    int on = s.set.update_check;
    if (Segmented("##updates", {"Off", "On"}, on, Px(180))) { s.set.update_check = on != 0; l_.Save(); }
    ImGui::SameLine(0, Px(12));
    if (Button("Look now", Look::secondary, Icon::refresh, u.step == UpdateStep::idle)) l_.LookForUpdate();
    ImGui::SameLine();
    if (Button("Open the page", Look::quiet)) OpenPage("");
    if (UpdateCard(true)) {}
    else if (u.step == UpdateStep::looking) Hint(Icon::clock, col::kCool, "Looking.");
    else if (!u.look_error.empty()) Hint(Icon::warning, col::kWarn, u.look_error);
    else if (u.looked && !u.usable) Hint(Icon::warning, col::kWarn, "There is a version that the launcher cannot load by itself. Look on the page.");
    else if (u.looked) Hint(Icon::check, col::kGood, "You have the latest version.");
    Hint(Icon::info, col::kFaint, "It asks github.com for the list of versions. Nothing about you, your game or your friends is sent.");
}

// Everything a player does not need.
void App::DebugPage() {
    const State& s = l_.s;
    Title("Debug", "For looking for faults on this PC. Nobody needs it to play.");
    if (!error.empty()) Message("##error", Tone::bad, "That did not work", error);
    else if (note.until > time_) Message("##note", note.tone, note.tone == Tone::good ? "Done" : "That did not work", note.text);
    if (!s.test_runs) Notices();
    TestCard();

    Columns c;
    ImGui::BeginGroup();
    Label("START WITHOUT FRIENDS");
    if (l_.s.copying) {
        CopyButtons({0, 0});
        Text(CopyText(), col::kDim, kSmall, nullptr, c.width);
    } else if (Button("Start alone", Look::secondary, Icon::play, !Playing() && !s.test_runs && !l_.s.copying && !Blocked())) Start(Role::host, true);
    Text("You host on your own saves, which are copied first. The mod does all it does, but nobody can join.", col::kDim, kSmall, nullptr, c.width);
    ImGui::EndGroup();
    c.Next();
    Label("FOLDERS");
    const struct { const char* name; fs::path path; } folders[] = {{"The mod's", l_.folders().instance}, {"Crashes", l_.folders().instance / L"crash"}, {"Local test", l_.folders().instance / L"local"}};
    for (const auto& f : folders) {
        std::error_code ec;
        if (Button(f.name, Look::secondary, Icon::none, fs::exists(f.path, ec)) && shell_.open) shell_.open(f.path);
        ImGui::SameLine(0, Px(8));
    }
    ImGui::NewLine();
    if (Button("Make a problem report", Look::secondary, Icon::zip)) Report();
    c.End();

    Label("LOG");
    const fs::path of[] = {l_.folders().instance, l_.test.Folder(Role::host), l_.test.Folder(Role::guest)};
    if (Segmented("##log", {"Your game", "Test: host", "Test: guest"}, log_of_, 0)) log_read_ = -1;
    if (!l_.folders().instance.empty() && (log_read_ < 0 || time_ - log_read_ >= 1)) { log = l_.LogTail(of[log_of_]); log_read_ = time_; }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kField);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Px(12, 10));
    ImGui::BeginChild("##lines", {0, Px(190)}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PushFont(F().mono, 12.5f);
    ImGui::TextUnformatted(log.empty() ? "There is no log yet." : log.c_str());
    ImGui::PopFont();
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1 || ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(1);     // follows, unless one reads further up
    ImGui::EndChild();
}

void App::TestCard() {
    State& s = l_.s;
    auto& set = s.set.test;
    BeginCard("##test");
    Text("Two games on this PC", col::kText, kHeading, F().semibold);
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - Px(5));
    Text("Host on the left, guest on the right, joined without Steam. Both play on copies; your own saves are only read. Closing the launcher closes both.", col::kDim, kSmall);
    if (!s.test_runs) {
        Columns c;
        ImGui::BeginGroup();
        Label("SAVES");
        int own = set.save_folder.empty() ? 0 : 1;
        if (Segmented("##saves", {"My newest save", "A folder"}, own, c.width)) {
            if (own) PickSaves();
            else { set.save_folder.clear(); l_.Save(); }
        }
        ImGui::EndGroup();
        c.Next();
        Label("THE HOST STARTS WITH");
        int load = set.load;
        if (Segmented("##load", {"The main menu", "The copied save"}, load, c.width)) { set.load = load != 0; l_.Save(); }
        c.End();
        if (!set.save_folder.empty()) Hint(Icon::folder, col::kFaint, PathText(set.save_folder));
        Columns k;
        ImGui::BeginGroup();
        Label("HOST'S CHARACTER");
        CharacterButton("##hostchar", Whose::test_host, k.width);
        SuitButton("##hostsuit", Whose::test_host, k.width);
        ImGui::EndGroup();
        k.Next();
        Label("GUEST'S CHARACTER");
        CharacterButton("##guestchar", Whose::test_guest, k.width);
        SuitButton("##guestsuit", Whose::test_guest, k.width);
        k.End();
        Label("FRAMES PER SECOND, EACH GAME");
        constexpr int rates[] = {30, 60, 120, 0};
        int rate = static_cast<int>(std::ranges::find(rates, set.fps) - rates);
        if (Segmented("##fps", {"30", "60", "120", "No limit"}, rate, 0)) { set.fps = rates[rate]; l_.Save(); }
        constexpr std::uint64_t kNeeded = 28ull << 30;             // measured: 13 to 14.5 GB each (docs/testenv.md)
        static std::uint64_t free = 0;
        static double read = -10;
        if (time_ < read || time_ - read > 3) { free = l_.folders().instance.empty() ? kNeeded : FreeCommit(); read = time_; }
        if (free < kNeeded) Hint(Icon::warning, col::kWarn, "Two games need about 28 GB, memory and page file together. This PC has " + std::to_string(free >> 30) + " GB left: close other programs first.");
    }
    const auto line = [&](Role side) {
        const TestGame& g = l_.test.games[side == Role::guest];
        if (g.play == Play::idle) return;
        const std::string who = side == Role::host ? "Host: " : "Guest: ";
        Tone tone = Tone::busy;
        std::string text = "starting";
        if (g.play == Play::closed) { tone = g.why.empty() ? Tone::quiet : Tone::bad; text = g.why.empty() ? "closed" : "closed. " + g.why; }
        else if (g.play == Play::running) {
            tone = g.live.tone;
            text = g.live.title + (g.live.players.empty() ? "" : ". " + g.live.players[0].doing);
            if (!g.live.problems.empty()) { tone = g.live.problems[0].tone; text += ". " + g.live.problems[0].title; }
        }
        Hint(ToneIcon(tone), ToneColor(tone), who + text, col::kText);
    };
    line(Role::host);
    line(Role::guest);
    Gap(0);
    if (s.test_runs) {
        if (Button("Close both games", Look::primary, Icon::cross)) l_.CloseTest();
    } else {
        if (Button("Start both games", Look::primary, Icon::play, !Playing() && !l_.s.copying && !Blocked())) {
            l_.LookAround();
            l_.StartTest(error);
        }
        ImGui::SameLine();
        if (Button("Reset the copies", Look::secondary, Icon::refresh)) {
            error.clear();
            if (l_.test.Reset(error)) Say(Tone::good, "The next test begins with new copies.");
        }
    }
    EndCard();
}

void App::PlacePage() {
    const State& s = l_.s;
    Title("Put these files into the game's folder", "Stranded Together 2 works from the folder where DS2.exe is.");
    BeginCard("##what");
    Label("THESE THREE BELONG BESIDE DS2.EXE");
    Text("StrandedTogether2.exe", col::kText, kBody, F().semibold);
    Text("winhttp.dll", col::kText, kBody, F().semibold);
    Text("stranded_together_2  (the folder)", col::kText, kBody, F().semibold);
    EndCard();
    Gap(0);
    BeginCard("##where");
    Label("THE GAME'S FOLDER");
    if (s.elsewhere.empty()) {
        Text("Steam does not say where the game is on this PC.", col::kText);
        Text("In Steam, right-click DEATH STRANDING 2, then Manage, then Browse local files. The folder with DS2.exe opens.", col::kDim, kSmall);
    } else {
        Text(PathText(s.elsewhere), col::kText);
        if (Button("Open the game's folder", Look::primary, Icon::folder) && shell_.open) shell_.open(s.elsewhere);
    }
    EndCard();
    Gap(0);
    if (s.alone_here) {
        Hint(Icon::warning, col::kWarn, "You opened the launcher inside the zip, or without its other files. Close this window, extract the whole zip into the game's folder, "
                                        "then start StrandedTogether2.exe there. If Windows asks whether to replace a winhttp.dll that is not from this mod, choose Skip: another mod uses that file.", col::kText);
    } else {
        BeginCard("##here");
        Label("THIS LAUNCHER IS HERE NOW");
        Text(PathText(l_.folders().own), col::kDim, kSmall);
        if (Button("Open this folder", Look::secondary, Icon::folder) && shell_.open) shell_.open(l_.folders().own);
        EndCard();
        Hint(Icon::info, col::kFaint, "Close this window, drag the three over, then start StrandedTogether2.exe there. If Windows asks whether to replace a winhttp.dll that is not from this mod, "
                                      "choose Skip: another mod uses that file.");
    }
}

// ---------------------------------------------------------------- over the page
void App::Popups() {
    if (popup == Popup::none) return;
    const bool list = popup == Popup::characters, colours = popup == Popup::suits, saves = popup == Popup::saves;
    if (!ImGui::IsPopupOpen("##popup")) ImGui::OpenPopup("##popup");
    const ImGuiViewport* v = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({v->Pos.x + v->Size.x / 2, v->Pos.y + v->Size.y / 2}, 0, {0.5f, 0.5f});
    const float rows = std::ceil(static_cast<float>(std::size(kCharacters)) / 3);
    ImGui::SetNextWindowSize(list ? ImVec2(std::min(Px(760), v->Size.x - Px(40)), std::min(Px(145 + 72 * rows), v->Size.y - Px(60)))
                             : saves ? ImVec2(Px(520), std::min(Px(98 + 46 * static_cast<float>(l_.s.saves.all.size() - 1)), v->Size.y - Px(60)))
                             : colours ? ImVec2(Px(520), std::min(Px(98 + 46 * static_cast<float>(suits.size() + 1)), v->Size.y - Px(60))) : ImVec2(Px(520), 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, Px(26, 22));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Px(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.0f, Px(1)));
    ImGui::PushStyleColor(ImGuiCol_Border, col::kBorderStrong);
    const bool open = ImGui::BeginPopupModal("##popup", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (!open) return;
    if (list) CharacterList();
    else if (colours) SuitList();
    else if (saves) SaveList();
    else BackupQuestion();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) popup = Popup::none;
    if (popup == Popup::none) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::CharacterList() {
    std::string& picked = Picked(whose_);
    const std::string now = CharacterFor(picked, list_role_);
    const auto pick = [&](const Character& c) { picked = c.key; l_.Save(); popup = Popup::none; };
    Text(whose_ == Whose::player ? "Choose your character" : list_role_ == Role::host ? "The host's character in the test" : "The guest's character in the test", col::kText, kHeading, F().semibold);
    const float cancel = ButtonWidth("Cancel", Icon::none);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    Field("##search", search, "Search by name", Room() - cancel - Px(10));
    const bool enter = ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    ImGui::SameLine(0, Px(10));
    if (Button("Cancel", Look::secondary, Icon::none, true, {0, 38})) popup = Popup::none;
    Gap(0);
    ImGui::BeginChild("##all", {0, 0}, ImGuiChildFlags_NavFlattened);
    // The cards' frames and the mark of the keyboard need a little room, or the edge cuts them.
    ImGui::SetCursorPos(Px(4, 4));
    const std::string word = Lower(Trim(search));
    const auto matches = [&](const Character& c) { return word.empty() || (Lower(c.name) + "\n" + Lower(c.note)).find(word) != std::string::npos; };
    const int columns = Room() > Px(600) ? 3 : 2;
    const float gap = Px(10), width = (Room() - Px(12) - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns), left = ImGui::GetCursorPosX();
    int n = 0;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {gap, gap});
    for (const Character* c : InOrder()) {
        if (!matches(*c)) continue;
        if (enter && !word.empty() && !n) pick(*c);              // Enter takes the first one that fits
        if (n % columns) ImGui::SameLine();
        else ImGui::SetCursorPosX(left);
        if (CharacterCard(c->key, {width, Px(62)}, now == c->key, c->name, c->note, Recommended(*c) ? "Recommended" : "")) pick(*c);
        ++n;
    }
    ImGui::PopStyleVar();
    if (!n) Hint(Icon::info, col::kFaint, "Nobody has a name like that.");
    Gap(2);
    ImGui::EndChild();
}

void App::SuitList() {
    Text("The colour of her suit", col::kText, kHeading, F().semibold);
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Room() - ButtonWidth("Cancel", Icon::none));
    if (Button("Cancel", Look::secondary)) popup = Popup::none;
    ImGui::BeginChild("##colours", {0, 0}, ImGuiChildFlags_NavFlattened);
    ImGui::SetCursorPos(Px(4, 4));
    const float left = ImGui::GetCursorPosX(), width = (Room() - Px(12)) / Px(1);
    std::string& picked = PickedSuit(whose_);
    const auto line = [&](const char* key, const char* name) {
        ImGui::SetCursorPosX(left);
        ImGui::PushID(key);
        if (Button(name, picked == key ? Look::primary : Look::secondary, Icon::none, true, {width, 38})) {
            picked = key;
            l_.Save();
            popup = Popup::none;
        }
        ImGui::PopID();
    };
    line("", kOwnSuit);
    for (const SuitColour& c : suits) line(c.key, c.name);
    ImGui::EndChild();
}

void App::SaveList() {
    Text("Choose a save", col::kText, kHeading, F().semibold);
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + Room() - ButtonWidth("Cancel", Icon::none));
    if (Button("Cancel", Look::secondary)) popup = Popup::none;
    ImGui::BeginChild("##saves", {0, 0}, ImGuiChildFlags_NavFlattened);
    ImGui::SetCursorPos(Px(4, 4));
    const float left = ImGui::GetCursorPosX(), width = (Room() - Px(12)) / Px(1);
    const std::int64_t now = UnixMs();
    for (std::size_t i = 1; i < l_.s.saves.all.size(); ++i) {
        const Save& save = l_.s.saves.all[i];
        ImGui::SetCursorPosX(left);
        ImGui::PushID(static_cast<int>(i));
        if (Button((save.game() ? "The game: " : "A session: ") + Describe(save, now), save.start == l_.s.begin ? Look::primary : Look::secondary, Icon::none, true, {width, 38})) {
            l_.s.begin = save.start;
            popup = Popup::none;
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}

void App::BackupQuestion() {
    Text("Your saves could not be copied", col::kText, kHeading, F().semibold);
    Text(backup_error, col::kText);
    Text("The copy is there so that you can go back if something goes wrong. The older copies are still there. You can start without a new one.", col::kDim);
    Gap(4);
    const bool on = Button("Start without a copy", Look::primary);
    ImGui::SameLine();
    if (Button("Cancel", Look::secondary) || on) popup = Popup::none;
    if (on) StartNow();
}

} // namespace st2::ui
