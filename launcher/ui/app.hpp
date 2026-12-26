#pragma once
// The four pages of the launcher and its two questions. Draws Launcher::s and calls its functions; knows nothing about windows.
#include <functional>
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
    std::function<fs::path()> pick_folder;
};

enum class Page { host, join, live, settings };
enum class Question { none, foreign_dll, remove };

class App {
public:
    App(Launcher& launcher, Shell shell, Picture logo);
    void Frame(double time);
    void OnFocus();                 // the window came to the front: a code may be in the clipboard
    bool Moving() const { return moving_; }
    void SetLogo(Picture logo) { logo_ = logo; }

    Page page = Page::host;
    Question question = Question::none;
    std::string typed_code;
    std::string error;              // why the last start did not work
    struct { Tone tone = Tone::good; std::string text; double until = 0; } note;
    bool overflowed = false;        // the page needed scrolling (screenshots report it)

private:
    void Sidebar();
    void HostPage();
    void JoinPage();
    void LivePage();
    void SettingsPage();
    void Footer();
    void Questions();
    void Notices();
    void Characters();
    void BeginWith();
    void Start(Role role, bool replace_foreign);
    void Report();
    void Say(Tone tone, std::string text) { note = {tone, std::move(text), time_ + 6}; }
    bool Playing() const { return l_.s.play == Play::starting || l_.s.play == Play::running; }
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
};

} // namespace st2::ui
