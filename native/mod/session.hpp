// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The line to the other players, as the features see it. The network runs on its own thread; everything here is for the game's thread.
#include "common.hpp"
#include "types.hpp"

namespace st2::session {

// One changed object, copied out of the replica, so that acting on it never holds up the network.
struct Update {
    ObjKey key = 0;
    PlayerId owner = kNobody;
    u64 fields = 0;                    // which ones are new
    bool added = false, removed = false, owner_changed = false;
    std::vector<Bytes> data;           // all fields (empty when removed)
    u64 id() const { return KeyId(key); }
    bool has(unsigned f) const { return fields >> f & 1; }
};

void Start();                          // by the settings; returns at once
void Stop();                           // says goodbye
void Pump();                           // once a frame, before the features: collects updates and events

bool Up();
bool Host();                           // role host and up
bool Guest();                          // role guest and up
bool HostRole();                       // by the settings, up or not
bool GuestRole();
PlayerId Self();
bool Synced();                         // the whole table is here: on a guest false from every (re)join until the host has told everything
u32 Epoch();                           // one more with every session start
std::vector<PlayerId> Players();       // everybody, this game included
std::string Name(PlayerId id);
double Ms();                           // the session's clock, the same in all games

void Define(u8 type, const char* name, TypeInfo info);
const std::vector<Update>& Updates(u8 type);   // of this frame

bool Create(ObjKey key, PlayerId owner = kNobody);
bool Set(ObjKey key, unsigned field, const Bytes& b);
bool Set(ObjKey key, unsigned field, const void* p, std::size_t n);
template <class T> bool Put(ObjKey key, unsigned field, const T& v) { return Set(key, field, &v, sizeof v); }
bool Remove(ObjKey key);
bool SetOwner(ObjKey key, PlayerId owner);
bool Mine(ObjKey key);
bool Get(ObjKey key, Update& out);     // a copy of the present state
std::vector<Update> All(u8 type);
std::size_t Count(u8 type);

// Things that happen once. Reliable and in order. from = who sent it (the host vouches for it).
using Handler = std::function<void(PlayerId from, Reader& r)>;
void OnEvent(u16 id, bool host_only, Handler h);
bool Send(PlayerId to, u16 id, Bytes data, Chan chan = Chan::events);   // to: kHost, a player, kEverybody
std::size_t BulkLeft(PlayerId to);
int Arriving();                        // guest: percent of the host's world that came in, -1 = none is on its way
RejectReason Refused();                // guest: the host does not take this player; asking goes on
bool HostClosed();                     // guest: the last line ended with the host's goodbye
std::string Failure();                 // why this side cannot begin at all; empty: it can
// The player accepted an invitation in Steam while this game runs; `connect` is what Steam hands over. A guest who is in no session joins
// that host at once. Anybody else has to quit his game first. Any thread.
void Accept(const std::string& connect);
void AcceptBySteam(const std::string& connect);    // for tests: the same, by way of the callback Steam would call
bool TakeAccepted();                   // guest, once: he wants into this session
u32 Declined();                        // how many invitations could not be followed so far

const std::string& GameVersion();      // "1.10.89.0", from the exe

std::string StatusJson();              // the session part of status.json, any thread
const char* StateName();
std::string Invite();                  // the join code, on the host
void OpenInvite();

} // namespace st2::session
