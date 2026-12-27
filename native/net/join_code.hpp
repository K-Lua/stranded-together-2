// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What the host gives to friends:  DST2-SSSSS-SSSSS-SSSSS-SSSSS-CC@<SteamID64>#<version>
// S = the session's secret, CC = check characters over secret and address (a mistyped code says so instead of "no answer").
// On a LAN the address is <ip>:<port> instead of the SteamID.
#include <string>
#include <string_view>

#include "../core/bytes.hpp"

namespace st2 {

enum class CodeStatus : u8 { ok, empty, other_game, bad_char, bad_length, bad_check, bad_address };
const char* CodeStatusText(CodeStatus s);  // a sentence for the player

struct JoinCode {
    std::string secret;    // 20 characters
    std::string address;   // digits of a SteamID64, or ip:port
    std::string version;   // may be empty
    u64 steam_id() const;  // 0 for a LAN address
};

std::string NewSecret(void (*random)(u8*, std::size_t));
std::string FormatCode(const JoinCode& c);
// Forgiving: blanks, line breaks, lower case, missing dashes, O for 0, I and L for 1, and text pasted around the code.
CodeStatus ParseCode(std::string_view text, JoinCode& out);

// The string Steam hands over when a friend accepts an invitation, or on the command line when Steam starts the game for it.
inline constexpr char kConnectVerb[] = "+st2_join";
std::string ConnectString(const JoinCode& c);
bool ParseConnectString(std::string_view text, JoinCode& out);

} // namespace st2
