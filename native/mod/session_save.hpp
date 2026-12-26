#pragma once
// The host's save of a session, kept by the mod itself: <ST2_DIR>\saves\session0.st2 and session1.st2. Written by the mod, listed by the launcher.
// The game keeps ten autosaves and then writes over the oldest, and at its start it looks for no more than ten: any save of the mod among them
// would cost the player one of his own. So the mod's are not the game's files at all.
#include <array>
#include <cstdint>

namespace st2::kept {

inline constexpr int kFiles = 2;
inline constexpr const wchar_t* kFolder = L"saves";
inline constexpr const wchar_t* kNames[kFiles] = {L"session0.st2", L"session1.st2"};

#pragma pack(push, 1)
struct Head {
    std::uint32_t magic = 0x56535453, version = 1;
    std::uint64_t session = 0;          // one more with every session that saved: the order does not hang on the PC's clock
    std::int64_t unix_ms = 0;           // when it was written
    std::uint64_t bytes = 0;            // what follows
};
#pragma pack(pop)
// size: of the whole file. One that was cut off, or is another version's, counts as none.
inline bool Good(const Head& h, std::uint64_t size) { return h.magic == Head{}.magic && h.version == Head{}.version && h.session && h.bytes && size == sizeof h + h.bytes; }

using Heads = std::array<Head, kFiles>;         // session 0: no good file there
inline int Newest(const Heads& h) { return !h[0].session && !h[1].session ? -1 : h[1].session > h[0].session ? 1 : 0; }
// The first save of a session goes over the older one, all later ones over the same: the last save of the session before always stays.
// A session ends when the host loads something that does not go on from it. A file that cannot be loaded any more counts as none here.
inline int PlaceFor(const Heads& h) { return Newest(h) == 0 ? 1 : 0; }

} // namespace st2::kept
