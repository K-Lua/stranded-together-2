// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Who is heard with Sam's voice, without a game: docs/re/voice.md.
#include <cmath>
#include <string_view>

#include "../characters.hpp"
#include "../common.hpp"

namespace st2::voice {

inline bool WithoutSam(std::string_view character) {
    for (const Character& c : kCharacters) if (character == c.key) return c.no_sam_voice;
    return false;                       // somebody we do not know is drawn as Sam
}

enum class Who { other, own, menu };    // whose mouth: anybody's, the local Sam's, that of the Sam in the game's menus
struct Moment {
    bool silent = false;                // the local player's character has no voice of Sam's
    bool sams = false;                  // a scene or a private room: these show Sam, whoever is played
    bool shared = false;                // the others see this player here
};
struct Verdict {
    bool mute = false;                  // the line runs its time without a sound: a script may wait for its end
    bool hide = false;                  // and without its subtitle
    bool tell = false;                  // the others hear it from him
    bool operator==(const Verdict&) const = default;
};
// his: spoken with Sam's voice. comment: one of the lines and sounds Sam has with him everywhere. What else he says belongs to the story: each
// game plays that by itself, and its words stay readable. Tunes are lines as well: he whistles with his mouth, but a harmonica sounds in
// anybody's hands.
enum class Kind { story, comment, harmonica };
inline Verdict Judge(const Moment& m, Who who, bool his, Kind line) {
    if (!his || who == Who::other) return {};
    if (line == Kind::harmonica) return {false, false, who == Who::own && !m.sams && m.shared};
    const bool comment = line == Kind::comment;
    if (who == Who::menu) return {m.silent, m.silent, false};
    const bool mute = m.silent && !m.sams;
    return {mute, mute && comment, !m.silent && !m.sams && m.shared && comment};
}

#pragma pack(push, 1)
struct Wire {
    Guid sentence;                      // the same in every language. None: he stopped in the middle
    double ms = 0;                      // session time
};
// What the player's own animations sound like: cloth and straps, hands, a landing, a slide. Steps are not among them.
enum class Play : u8 { once = 0, begin = 1, end = 2 };      // the game's own numbers
struct Move {
    Guid sound;                         // the resource
    double ms = 0;
    Play how = Play::once;
};
#pragma pack(pop)
constexpr double kHeard = 60;           // metres; nobody hears a strap from farther away, and nobody is told then

// A sound belongs to what is seen, and a friend is drawn a little late.
enum class Due { wait, now, never };
constexpr double kTooLate = 1000;       // ms; a groan long after the fall is worse than none
inline Due When(double told, double now, double late) {
    const double age = now - told - late;
    return age > kTooLate || age < -kTooLate ? Due::never : age < 0 ? Due::wait : Due::now;
}

// All events of Sam's own voice share one voice in the whole game, for the game knows one Sam: a friend's breath would cut his. So friends speak
// with an event of somebody else, which allows as many as there are, fades with the distance as his does, and takes any file. It has one
// loudness; Sam's have one for every kind of breath, in dB.
constexpr u32 kFriendsEvent = 0x1ac17e30;
constexpr float kFriendsLevel = -0.5f;
constexpr struct { u32 event; float level; } kSamsEvents[] = {
    {0x037a8e5b, -5.5}, {0x040ff96b, -4.5}, {0x146f1fb6, -2}, {0x22198cb8, 1}, {0x2ef57625, -5.5}, {0x37362e8b, -7},
    {0x48964e32, 2.5}, {0x4a554829, 4}, {0x52de1854, 4}, {0x58aa253a, -0.5}, {0x58b34421, -5.5}, {0x5bf28fac, -9},
    {0x5d7a1deb, 3}, {0x5daad607, 0}, {0x66909c6f, -9}, {0x6cdf0191, -5.5}, {0x6dce9240, -0.5}, {0x6df1308b, -3.5},
    {0x730ff71b, 2}, {0x747e7650, -5}, {0x8578f491, -4}, {0x87dcfbfe, -6}, {0x901357c8, -3.5}, {0x901a5bc7, -8},
    {0x905b9b51, 2}, {0x963ea125, -0.5}, {0x99fe161f, -1}, {0x9af8b455, -9}, {0xa4da8cdf, -3.5}, {0xa7f4dcaf, -4.5},
    {0xaab0eae0, -9}, {0xb25f980f, -1}, {0xb6d47e84, 1}, {0xbe375e70, 1}, {0xbfaa5557, 2}, {0xd1e7d2fe, -6.5},
    {0xd72edd61, 2}, {0xe62e7e61, -11}, {0xe7b251d3, -5}, {0xef5e66ee, -3.5}, {0xefaaad28, -11}, {0xf1fa457f, -0.5},
    {0xf308691b, -5}, {0xf372209f, -7}, {0xfd637d9f, -7},
};
inline float LevelOf(u32 sams) {
    for (const auto& e : kSamsEvents) if (e.event == sams) return std::pow(10.f, (e.level - kFriendsLevel) / 20);
    return 1;
}

} // namespace st2::voice
