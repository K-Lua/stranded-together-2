// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The joints of a worn or thrown thing itself, watched for what the others have to know.
#include "players_bodies.hpp"

namespace st2::bodies {

class JointWatch {
public:
    pose::PiecePose posed;              // as it was told last
    // True: the others have to know. A big move at once, a small one when it is over: the Dollman never keeps still.
    bool Look(u8* model, u64 now) {
        std::vector<pose::Joint> at;
        const pose::Joint* rest = nullptr;
        if (!model || !JointsOf(model, at, rest)) return false;
        const auto differ = [&at](const pose::Joint* o, float cosine, float metres) {
            for (std::size_t i = 0; i < at.size(); ++i) if (pose::Differ(at[i], o[i], cosine, metres)) return true;
            return false;
        };
        if (seen_.size() != at.size() || differ(seen_.data(), 0.9999f, 0.005f)) still_ = now;   // 1.6 degrees
        seen_ = at;
        const pose::Joint* known = told_.size() == at.size() ? told_.data() : rest;
        const bool big = differ(known, 0.97f, 0.05f), middle = now - ms_ >= 2000 && differ(known, 0.995f, 0.02f);   // 28 and 11 degrees
        if (!big && !middle && !(now - still_ >= 500 && differ(known, 0.9998f, 0.004f))) return false;                // 2.3 degrees
        ms_ = now;
        told_ = at;
        posed = {};
        posed.joints = static_cast<u8>(at.size());
        for (std::size_t i = 0; i < at.size(); ++i) {
            const u8 k = static_cast<u8>(i);
            if (pose::Differ(at[i], rest[i], 0.99999f, 1e9f)) posed.rot.push_back({k, at[i].rot});
            if (pose::Differ(at[i], rest[i], -1, 0.002f)) posed.pos.push_back({k, at[i].pos});
        }
        return true;
    }
private:
    std::vector<pose::Joint> seen_, told_;   // at the last look, and as the others know them (empty: at rest)
    u64 still_ = 0, ms_ = 0;
};

} // namespace st2::bodies
