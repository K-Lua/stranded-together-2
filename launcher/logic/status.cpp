// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "status.hpp"

#include <algorithm>

#include "json.hpp"
#include "update_rules.hpp"

namespace st2 {
namespace {

struct Doing { const char* text; Tone tone; };
Doing PhaseText(const std::string& phase) {
    if (phase == "world") return {"In the world", Tone::good};
    if (phase == "cutscene") return {"Watching a cutscene", Tone::good};
    if (phase == "room") return {"In the private room", Tone::good};
    if (phase == "dead") return {"Out of action", Tone::warn};
    if (phase == "title") return {"In the main menu", Tone::busy};
    if (phase == "loading") return {"Loading", Tone::busy};
    if (phase == "boot") return {"Starting the game", Tone::busy};
    return {"Connected", Tone::good};
}

// "delivery_orders" -> "delivery orders"
std::string Words(std::string s) {
    std::ranges::replace(s, '_', ' ');
    return s;
}
std::string Capital(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] -= 'a' - 'A';
    return s;
}
std::string Count(int n, const char* one, const char* many) { return std::to_string(n) + ' ' + (n == 1 ? one : many); }

Problem WhyRejected(const std::string& reason, const std::string& host_version, const std::string& host_game) {
    if (reason == "game_version")            // before "version": the mod is not the matter here
        return {Tone::bad, "You and the host have different versions of the game",
                "Both need the same version of DEATH STRANDING 2. Let Steam update it on both PCs, then start the game again." +
                    (host_game.empty() ? "" : " The host has version " + host_game + " of the game.")};
    const auto has = [&](const char* w) { return reason.find(w) != reason.npos; };
    if (has("join code")) return {Tone::bad, "The join code is not the current one", "Ask the host for the code again, quit the game, then join with the new code."};
    if (has("version")) return {Tone::bad, "You and the host have different versions of the mod", host_version.empty() ? "Both need the same version of Stranded Together 2. Update the older one."
                                                                   : "The host has version " + host_version + ". Quit the game: this page then says what to do."};
    if (has("full")) return {Tone::warn, "The session is full", "The host can allow more players on the Host page; that counts from his next start."};
    if (has("removed")) return {Tone::bad, "The host removed you from the session", "Talk to the host if you think this was a mistake."};
    return {Tone::bad, "The host did not let you in", reason.empty() ? "Ask the host what the launcher shows on their side." : "The reason: " + reason + "."};
}

Problem WhyFailed(const std::string& reason) {
    const auto has = [&](const char* w) { return reason.find(w) != reason.npos; };
    if (has("UDP port")) return {Tone::bad, "Another program uses the network port", "Quit the game, choose another port on the Settings page, start again, and send your friends the new join code."};
    if (has("secret") || has("address") || has("Steam ID")) return {Tone::bad, "The settings for this session are damaged", "Quit the game and start it again from the Host or the Join page: that writes them anew."};
    return {Tone::bad, reason.empty() ? "The mod could not start the session" : Capital(reason), "A newer version of the mod may help. If there is none, make a problem report on the Settings page.", true};
}

PlayerRow ReadPlayer(const Json& p) {
    PlayerRow r;
    r.name = p["name"].Str();
    if (r.name.empty()) r.name = "Player " + std::to_string(static_cast<int>(p["id"].Num()));
    const std::string state = p["state"].Str();
    const Doing d = state == "joining" ? Doing{"Joining", Tone::busy}
                  : state == "away" ? Doing{"Connection lost, the place is kept", Tone::warn}
                                    : PhaseText(p["phase"].Str());
    r.doing = d.text;
    r.tone = d.tone;
    r.ping = p["ping"].Is(Json::Type::number) && state != "away" ? static_cast<int>(p["ping"].Num()) : -1;
    r.sync_known = p["synced"].Is(Json::Type::boolean) && state != "away";
    r.synced = p["synced"].Bool();
    r.behind = static_cast<int>(p["behind"].Num());
    std::vector<std::pair<int, std::string>> types;
    for (const auto& [name, t] : p["types"].members) {
        r.objects += static_cast<int>(t["objects"].Num());
        if (const int n = static_cast<int>(t["behind"].Num()); n > 0) types.emplace_back(n, Words(name));
    }
    std::ranges::sort(types, std::greater{});
    for (std::size_t i = 0; i < types.size() && i < 3; ++i) r.missing += (i ? ", " : "") + std::to_string(types[i].first) + ' ' + types[i].second;
    if (types.size() > 3) r.missing += "...";
    return r;
}

}  // namespace

LiveView ReadStatus(std::string_view text, const std::string& own_name, std::int64_t now) {
    LiveView v;
    const auto parsed = ParseJson(text);
    if (!parsed || !parsed->Is(Json::Type::object)) return v;
    const Json& j = *parsed;
    v.valid = true;
    v.state = j["state"].Str();
    v.pid = static_cast<std::uint32_t>(j["pid"].Num());
    v.time = static_cast<std::int64_t>(j["t"].Num());
    v.role = j["role"].Str() == "guest" ? Role::guest : Role::host;
    v.max_players = static_cast<int>(j["session"]["max"].Num());
    const bool guest = v.role == Role::guest;
    const double uptime = j["uptime"].Num();
    const std::string reason = j["reason"].Str();

    PlayerRow self;
    self.self = true;
    self.name = own_name.empty() ? "You" : own_name + " (you)";
    const Doing mine = PhaseText(j["game_state"]["phase"].Str());
    self.doing = mine.text;
    self.tone = mine.tone;
    v.players.push_back(self);
    for (const Json& p : j["players"].items) v.players.push_back(ReadPlayer(p));
    const int others = static_cast<int>(v.players.size()) - 1;

    const std::string phase = j["game_state"]["phase"].Str();
    if (v.state == "up" && guest && phase == "title" && j["title"]["again"].Bool()) {
        // He went back to the menu himself: the mod waits for him to choose its line there.
        std::string line = j["title"]["line"].Str();
        if (line.empty()) line = "Join again";
        v.tone = Tone::warn;
        v.title = "You left the host's world";
        v.text = "Choose \"" + line + "\" in the game's menu to go back in.";
    } else if (v.state == "up" && (phase == "title" || phase == "boot")) {
        v.tone = Tone::busy;
        std::string hosts;                                  // the host is player 0
        for (const Json& p : j["players"].items) if (p["id"].Num(-1) == 0) hosts = p["phase"].Str();
        if (!guest) {
            v.title = "Choose a save in the game";
            v.text = std::string("The game is in its main menu: go on from a save or begin a new game. ") +
                     (others ? "Your friends are here already and wait in their menu." : "Friends can join already. They wait in their menu until your world is there.");
        } else {
            v.title = "Waiting for the host";
            v.text = hosts.empty() || hosts == "title" || hosts == "boot" ? "The host is still in the main menu. Your game loads the host's world by itself as soon as it is there."
                                                                        : "You are connected. Your game loads the host's world by itself.";
        }
    } else if (v.state == "up" && phase == "loading" && (guest || !others)) {
        v.tone = Tone::busy;
        v.title = "Loading";
        v.text = "The game is loading. It goes on by itself.";
    } else if (v.state == "up") {
        v.tone = Tone::good;
        if (guest) {
            v.title = "You are in";
            v.text = "You are playing in the host's world, " + Count(others + 1, "player", "players") + " together.";
        } else if (!others) {
            v.tone = Tone::busy;
            v.title = "Waiting for your friends";
            v.text = "Your world is open. Send them the join code; they can come in at any time.";
        } else {
            v.title = "Playing together";
            v.text = Count(others + 1, "player", "players") + (v.max_players ? " of up to " + std::to_string(v.max_players) : "") + (others + 1 == v.max_players ? ". The session is full." : ". Others can still join.");
        }
    } else if (v.state == "joining") {
        v.title = "Waiting for the host";
        v.text = "Your game is ready and waits in its main menu. It goes on by itself as soon as the host has started his game.";
        if (uptime > 300) v.problems.push_back({Tone::warn, "The host does not answer",
            "Has the host started the game? Is the join code the current one? In LAN mode, the host's Windows firewall has to allow the game."});
    } else if (v.state == "waiting") {
        v.title = "Waiting for Steam";
        v.text = "The game is still signing in to Steam.";
        if (uptime > 90) v.problems.push_back({Tone::warn, "Steam does not answer", "Check that Steam is online (not in offline mode), then start the game again."});
    } else if (v.state == "rejected") {
        v.tone = Tone::bad;
        v.title = "You could not join";
        v.text = "Quit the game before you try again.";
        v.host_version = j["host_version"].Str();
        if (!ValidVersion(v.host_version)) v.host_version.clear();
        std::string game = j["host_game"].Str();
        if (game.size() > 24 || game.find_first_not_of("0123456789.") != game.npos) game.clear();
        v.problems.push_back(WhyRejected(reason, v.host_version, game));
        if (reason.find("full") != reason.npos) {       // the game goes on asking: nothing to quit
            v.tone = Tone::busy;
            v.title = "Waiting for a free place";
            v.text = "Your game keeps asking and joins by itself when a place is free.";
        }
    } else if (v.state == "failed") {
        v.tone = Tone::bad;
        v.title = "Playing together does not work right now";
        v.text = "The game itself goes on, but without the others.";
        v.problems.push_back(WhyFailed(reason));
    } else {
        v.tone = Tone::quiet;
        v.title = "No session";
        v.text = "The game runs with the mod, but not together with others.";
    }

    for (const Json& p : j["players"].items) {
        const int ping = static_cast<int>(p["ping"].Num()), lost = static_cast<int>(p["loss"].Num() * 100 + 0.5);
        if (ping <= 250 && lost < 5) continue;
        v.problems.push_back({Tone::warn, "The connection to " + p["name"].Str() + " is weak",
            "Movements arrive late (" + std::to_string(ping) + " ms, " + std::to_string(lost) + " % lost). Usual reasons are Wi-Fi far from the router and downloads in the background. A cable helps most."});
    }
    for (const auto& [name, f] : j["features"].members) {
        const std::string state = f["state"].Str(), note = f["note"].Str();
        if (state != "failed" && state != "degraded") continue;
        const bool failed = state == "failed";
        v.problems.push_back({failed ? Tone::bad : Tone::warn,
            (failed ? "Not shared in this session: " : "Only partly shared in this session: ") + Words(name),
            (note.empty() ? "" : Capital(note) + ". ") + "Everything else goes on. If your game was just updated, a newer version of the mod may help.", true});
    }
    // The mod's own words: only the last one, and only while it is fresh.
    if (const auto& errors = j["errors"].items; !errors.empty() && now - errors.back()["t"].Num() < 5 * 60000)
        v.problems.push_back({Tone::warn, "The mod reported an error", errors.back()["text"].Str() + "\nIf something looks wrong in the game, make a problem report on the Settings page."});
    if (v.time && now - v.time > 15000)
        v.problems.insert(v.problems.begin(), {Tone::warn, "The game has not answered for " + std::to_string((now - v.time) / 1000) + " seconds",
            "This is normal during long loading. If it stays like this, close the game and start it again."});
    return v;
}

} // namespace st2
