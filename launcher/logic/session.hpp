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
    std::string model = "sam";
    bool lan = false;
    int port = kDefaultPort;
    std::string lan_address;        // which of this PC's addresses goes into the code; empty: the first
    int max_players = kUsualPlayers;
    bool continue_save = true;      // load the newest save, or stop at the game's menu
    fs::path game_dir;              // empty: ask Steam
};
Settings LoadSettings(const fs::path& file);
bool SaveSettings(const fs::path& file, const Settings& s);

bool ValidSecret(std::string_view s);
bool ValidPort(int port);
bool ValidStart(std::string_view s);             // menu, continue, slot:<type>:<n>, session:<n>
std::string CleanName(std::string_view s);      // one line, no comment sign, at most 32 characters
// The host's code. `address`: a SteamID64 or ip:port. Empty when the address is not known.
std::string HostCode(const std::string& secret, const std::string& address, const std::string& version);

enum class CodeState { empty, bad, own, version, good };
struct CodeCheck {
    CodeState state = CodeState::empty;
    std::string text;               // one or two sentences for the player
    JoinCode code;                  // good and version
};
CodeCheck CheckCode(std::string_view typed, std::string_view own_secret, const std::string& version);
int CompareVersions(std::string_view a, std::string_view b);   // <0, 0, >0

// One start of the game, as it goes into st2.ini. Everything else in the file (a [test] part, comments) is kept.
struct Session {
    Role role = Role::host;
    JoinCode code;                  // host: address may be empty
    bool lan = false, loopback = false;
    int port = kDefaultPort;        // host; a guest takes it from the code
    std::string name, model = "sam", start = "continue", version;
    int max_players = kUsualPlayers;
};
void WriteSession(Ini& ini, const Session& s);

// The saves the mod itself makes while one hosts (native/mod/session_save.hpp), beside the game's own. Times in unix ms, 0: there is none.
struct Saves {
    int last = -1, before = -1;     // which file: the last session's, and the one before it
    std::int64_t last_ms = 0, before_ms = 0;
    std::int64_t game_ms = 0;       // the newest save of the game itself
    bool newer() const { return last >= 0 && last_ms > game_ms; }
};
Saves FindSaves(const fs::path& documents, const fs::path& instance, std::uint64_t steam_id);

std::string When(std::int64_t unix_ms, std::int64_t now_ms);     // "today at 22:48", by this PC's clock

// A guest plays in the sandbox. His key bindings and options go there when his own are newer than the sandbox's.
void CopyGuestOptions(const fs::path& documents, const fs::path& instance, std::uint64_t steam_id);

} // namespace st2
