// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What the player chose (launcher.ini), the join code, and the st2.ini the game gets.
#include <string>
#include <string_view>

#include "../../native/mod/session_save.hpp"
#include "../../native/net/join_code.hpp"
#include "ini.hpp"
#include "util.hpp"

namespace st2 {

inline constexpr int kMinPlayers = 2, kUsualPlayers = 8, kMaxPlayers = 16;
inline constexpr int kDefaultPort = 27020;

enum class Role { host, guest };

struct Settings {
    Role role = Role::host;         // the page that was used last
    std::string host_secret;        // the host's code stays the same until "New code"
    std::string join_code;          // the last code that was joined with
    std::string name;               // empty: the Steam name
    std::string character;          // a key of native/mod/characters.hpp; empty: nobody has picked one yet
    bool lan = false;
    int port = kDefaultPort;
    std::string lan_address;        // which of this PC's addresses goes into the code; empty: the first
    int max_players = kUsualPlayers;
    bool update_check = true;       // looks for a new version at the start
    bool debug = false;             // shows the Debug page
    struct {
        fs::path save_folder;       // empty: a copy of the player's newest save
        std::string host, guest;    // characters, as above
        int fps = 60;               // 0: no limit
        bool load = false;          // the host loads the copied save at once, instead of waiting in the menu
        std::string host_suit, guest_suit;
    } test;                         // the test with two windows
    std::string suit;               // the colour of Tomorrow's porter suit; empty: like the player's own suit
};
Settings LoadSettings(const fs::path& file);
bool SaveSettings(const fs::path& file, const Settings& s);
// Who the player is: what he picked, else Sam as a host and the recommended one as a guest.
std::string CharacterFor(const std::string& picked, Role role);

// The colour that goes into st2.ini: only Tomorrow has the choice.
std::string SuitFor(const std::string& character, const std::string& suit);

bool ValidSecret(std::string_view s);
bool ValidPort(int port);
bool ValidStart(std::string_view s);             // menu, continue, slot:<type>:<n>, session:<n>, session:old<n>
std::string CleanName(std::string_view s);      // one line, no comment sign, at most 32 characters
// The host's code. `address`: a SteamID64 or ip:port. Empty when the address is not known.
std::string HostCode(const std::string& secret, const std::string& address, const std::string& version);

enum class CodeState { empty, bad, own, version, older, good };     // version: the host has a newer one. older: made with an older one, may still work
struct CodeCheck {
    CodeState state = CodeState::empty;
    std::string text;               // one or two sentences for the player
    JoinCode code;                  // good, older and version
    bool joins() const { return state == CodeState::good || state == CodeState::older; }
};
CodeCheck CheckCode(std::string_view typed, std::string_view own_secret, const std::string& version);
int CompareVersions(std::string_view a, std::string_view b);   // <0, 0, >0

// One start of the game, as it goes into st2.ini. Everything else in the file (a [test] part, comments) is kept.
struct Session {
    Role role = Role::host;
    JoinCode code;                  // host: address may be empty
    bool lan = false, loopback = false;
    int port = kDefaultPort;        // host; a guest takes it from the code
    std::string name, model = "sam", suit, start = "menu", version;
    int max_players = kUsualPlayers;
    fs::path sandbox;               // where a guest's game keeps its files when that is not <ST2_DIR>\sandbox
};
void WriteSession(Ini& ini, const Session& s);

// What a host can go on from: the saves the mod itself makes while one hosts (native/mod/session_save.hpp), and the game's own newest.
struct Save {
    std::string start;              // how st2.ini says it
    std::int64_t ms = 0;            // when it was made, unix ms
    std::uint32_t play_s = 0;       // 0: not known
    bool game() const { return start == "continue"; }
};
struct Saves {
    std::vector<Save> all;          // the newest first
    int longer = -1;                // of `all`: the same campaign with clearly more play time than the newest one
    std::string trouble;            // files that are there and cannot be used: one sentence
    std::vector<kept::File> files;  // as they were read
    bool session_first() const { return !all.empty() && !all[0].game(); }
};
// seen: the last answer. What did not change since then is not read again.
Saves FindSaves(const fs::path& documents, const fs::path& instance, std::uint64_t steam_id, const Saves* seen = nullptr);
std::string Describe(const Save& s, std::int64_t now_ms);        // "41 h 20 min, yesterday at 23:10"

std::string When(std::int64_t unix_ms, std::int64_t now_ms);     // "today at 22:48", by this PC's clock

inline constexpr wchar_t kDocumentsGame[] = L"DEATH STRANDING 2 - ON THE BEACH";       // the game's folder in Documents
bool IsSave(const fs::path& file);                               // by its name

// Where a game that must not touch the player's own files keeps its own: `sandbox` below the instance folder. The game cannot use paths of
// more than 260 letters, so in a very long game folder it is `<other>` instead.
fs::path SandboxFor(const fs::path& instance, const fs::path& other);
// A guest plays in the sandbox. His key bindings and options go there when his own are newer than the sandbox's.
void CopyGuestOptions(const fs::path& documents, const fs::path& sandbox, std::uint64_t steam_id);

} // namespace st2
