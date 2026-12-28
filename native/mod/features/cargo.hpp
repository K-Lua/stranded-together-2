// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// What the other features may ask about the shared cargo. Game thread only; read from the shared table, not from the local world.
#include "../feature.hpp"

namespace st2::cargo {

// A piece on a player. It is parked (no entity) in every game but the carrier's own.
struct Held {
    u64 net = 0;               // the piece's name in all games
    u64 local = 0;             // its baggage id in this game, 0: no record here
    u32 name = 0;              // DSGameBaggageListItem +0x44, the kind
    u8 slot = 0;               // slot type: 1 backpack, 4-7 arms and waist, 8/9 right/left hand, 10-13 weapons and tools, ...
    u16 order = 0;             // stack << 8 | place in the stack
    // Relative to the carrier: position = body + offset[0..2] along the body's three axis vectors; axis i of the piece =
    // sum over j of rot[i * 3 + j] * axis j of the body.
    float offset[3]{}, rot[9]{};
    float cond[3]{};           // case, contents, amount
    u32 rev = 0;               // changes with every change of the piece
    Guid look;                 // the colour of its case as the table has it; empty: none
};
std::vector<Held> CarriedBy(PlayerId who);   // by slot and order; up to 0.1 s old, cheap enough to ask for every player in every frame
// How such a piece is drawn.
struct Model {
    Guid resource;             // its EntityResource; empty: not loaded in this game (now)
    Guid colour;               // the look of its case; empty: none
    u8 volume = 0;             // the room it takes: a back holds 28
};
Model ModelOf(const Held& piece);
bool BoardOnLine(double* pos);                // this player has a coffin board on his line: where
void LetGo();                                 // of what he pulls
u64 NetOf(u64 local);                         // 0: not shared
u64 LocalOf(u64 net);                         // 0: not here
u32 Delivered(u64 mission);                   // pieces of that order (piece index in the key ignored) delivered by anybody in this session, also before this game joined

} // namespace st2::cargo
