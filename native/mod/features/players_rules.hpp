// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Rules about the players' bodies that need no game: when a loaded character is given back, and whose headgear a guest wears.
#include <map>
#include <set>

#include "../common.hpp"

namespace st2::players {

// A character costs 30 to 300 MB. Whoever was not used for a minute is given back; who left may be back before that.
class Unused {
public:
    static constexpr u64 kAfter = 60000;
    explicit Unused(u64 now) : used_(now) {}
    void Use(u64 now) { used_ = now; }
    // `needed`: something of it is in the world, or this is no time in which anybody could be drawn.
    bool Over(u64 now, bool needed) {
        if (needed) used_ = now;
        return now - used_ >= kAfter;
    }
private:
    u64 used_;
};

// A character that takes long to load, on a slow disk or during a journey. After a minute he counts as not there, so that his player is seen
// as Sam meanwhile, but he is still welcome when he comes, and is asked for anew now and then: the game may have dropped the first request.
class Slow {
public:
    static constexpr u64 kLate = 60000, kAgain = 120000;
    void Asked(u64 now) { asked_ = now; }
    void There() { late_ = false; }
    bool Late(u64 now) { return late_ = late_ || now - asked_ >= kLate; }   // stays so through every new request, until he is there
    bool Again(u64 now) const { return now - asked_ >= kAgain; }
private:
    u64 asked_ = 0;
    bool late_ = false;
};

// A guest stands in the host's save and so comes into the world with the host's hat and mask on. On a character he picked himself they are
// nobody's choice and may hide the face, so they are left out until he has taken them off: what he puts on after that is his own.
// After a load, a journey or a scene the game puts them on some frames late, so neither coming nor going counts before it has lasted.
class Brought {
public:
    static constexpr u64 kSettle = 5000;
    void World(u64 world) { if (world != world_) { world_ = world; looked_ = false; on_.clear(); } }
    // Asked all the time while he stands in the world.
    void Look(const std::set<Guid>& on_head, u64 now) {
        if (!looked_) came_ = now;
        looked_ = true;
        if (now - last_ > 1000) for (auto& [piece, seen] : on_) seen = now;   // he was not in the world meanwhile
        last_ = now;
        for (const Guid& g : on_head) if (on_.contains(g) || now - came_ < kSettle) on_[g] = now;
        std::erase_if(on_, [&](const auto& x) { return now - x.second >= kSettle; });
    }
    bool Is(const Guid& piece) const { return !looked_ || on_.contains(piece); }   // before the first look nobody can have put on anything
private:
    u64 world_ = 0;
    u64 came_ = 0, last_ = 0;
    bool looked_ = false;
    std::map<Guid, u64> on_;            // when each was last seen on him
};

// The bodies have the mounts that follow the pose from the table of the local Sam. The game can unload that at any change of scene, and then his body names
// memory that is gone. there: the table is still loaded; spare: the local Sam has one that can take its place.
class MountTable {
public:
    enum Act { fine, let_go, wait, renew };     // let_go: nothing may hang on him any more; renew: what hung is gone by now
    Act Step(u64 now, bool there, bool spare) {
        if (!gone_) {
            if (there) return fine;
            gone_ = now;
            return let_go;
        }
        return spare && now - gone_ >= 500 ? renew : wait;
    }
private:
    u64 gone_ = 0;
};

// Pieces that fault in the same moment have one cause, and count once.
class FaultMoments {
public:
    bool Another(u64 now) {
        if (last_ && now - last_ < 2000) return false;
        last_ = now;
        return true;
    }
private:
    u64 last_ = 0;
};

} // namespace st2::players
