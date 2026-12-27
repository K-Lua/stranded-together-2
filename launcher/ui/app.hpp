// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The pages of the launcher, the list of characters and one question. Draws Launcher::s and calls its functions; knows nothing about windows.
#include <functional>
#include <span>
#include <string>

#include "../logic/launcher.hpp"
#include "theme.hpp"

namespace st2::ui {

inline constexpr float kWidth = 960, kHeight = 700, kMinWidth = 820, kMinHeight = 480;

struct Picture { ImTextureID id = 0; float width = 0, height = 0; };

// What only the window can do. Empty functions do nothing (screenshots).
struct Shell {
    std::function<std::string()> clipboard;
    std::function<void(const std::string&)> copy;
    std::function<void(const fs::path&)> open;       // a folder, or steam://...
    std::function<void(const fs::path&)> show_file;  // in its folder
    std::function<fs::path()> pick_folder;           // with saves
};

// A colour of Tomorrow's porter suit: what st2.ini gets, and its name here.
struct SuitColour { const char* key; const char* name; };
inline constexpr char kOwnSuit[] = "Like your own suit";        // the usual one, an empty key

enum class Page { host, join, live, settings, debug };
enum class Popup { none, characters, suits, saves, backup_failed };

class App {
public:
    App(Launcher& launcher, Shell shell, Picture logo);
    void Frame(double time);
    void Work();                    // what goes on without the window being drawn, also while it is minimized
    void OnFocus();                 // the window came to the front: a code may be in the clipboard
    bool Moving() const { return moving_; }       // something changes without the player
    void SetLogo(Picture logo) { logo_ = logo; }

    Page page = Page::host;
    Popup popup = Popup::none;
    std::string typed_code;
    std::string error;              // why the last start did not work
    struct { Tone tone = Tone::good; std::string text; double until = 0; } note;
    std::string backup_error;       // for the question
    std::string search;             // in the list of characters
    std::string log;                // what the Debug page shows
    std::span<const SuitColour> suits;      // the colours to offer; empty: there is no choice to show
    bool overflowed = false;        // the page needed scrolling (screenshots report it)

    enum class Whose { player, test_host, test_guest };
    void PickCharacter(Whose whose, Role role) { popup = Popup::characters; whose_ = whose; list_role_ = role; search.clear(); }
    void PickSuit(Whose whose) { popup = Popup::suits; whose_ = whose; }

private:
    void Sidebar();
    void HostPage();
    void JoinPage();
    void LivePage();
    void SettingsPage();
    void DebugPage();
    void TestCard();
    void PlacePage();               // the launcher does not lie in the game's folder
    void Footer();
    void Notices();
    bool UpdateCard(bool offer);    // what goes on with a new version. True: there was something to say
    void HostVersion(const std::string& theirs);    // the host has another version than we
    void UpdateTo(const std::string& version);
    void OpenPage(const std::string& version) { if (shell_.open) shell_.open(Wide(PageAddress(version))); }
    void LookForUpdate() { l_.LookForUpdate(); page = Page::settings; }     // that page shows how it went
    void NewVersions();
    void Characters(Role role);
    std::string& Picked(Whose whose);
    void CharacterButton(const char* id, Whose whose, float width);
    void SuitButton(const char* id, Whose whose, float width);     // nothing when that one is not Tomorrow
    std::string& PickedSuit(Whose whose);
    void SuitList();
    void BeginWith();
    void BackupLine();
    void CopyButtons(ImVec2 size);  // while the saves are copied: start without the copy, or not at all
    std::string CopyText() const;
    void Popups();
    void CharacterList();
    void SaveList();
    void BackupQuestion();
    void Start(Role role, bool alone = false);
    void StartNow();
    void PickSaves();
    void Report();
    void Say(Tone tone, std::string text) { note = {tone, std::move(text), time_ + 6}; }
    bool Playing() const { return l_.s.play == Play::starting || l_.s.play == Play::running; }
    bool Blocked() const;
    CodeCheck Check() const { return CheckCode(typed_code, l_.s.set.host_secret, l_.s.version); }

    Launcher& l_;
    Shell shell_;
    Picture logo_;
    double time_ = 0;
    float footer_ = 0;              // its height in the last frame
    bool moving_ = false;
    Play last_play_ = Play::idle;
    Page last_page_ = Page::host;
    std::string offered_;           // the clipboard text that was already filled in once
    Role start_role_ = Role::host;  // what goes on when the copy of the saves is done
    bool start_alone_ = false;
    bool start_dropped_ = false;    // Cancel: the copy ends and no game starts
    Whose whose_ = Whose::player;   // whose character the list is for
    Role list_role_ = Role::host;
    int log_of_ = 0;                // the Debug page's log: the player's own game, the test's host, its guest
    double log_read_ = -1;
};

} // namespace st2::ui
