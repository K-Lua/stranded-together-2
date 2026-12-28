// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// The corpus, with its tips: what one player has found all can read. Entries only ever open, so the table is one row of bits, and what a game opens by
// itself joins it. What is new and what was read stays each player's own.
#include "campaign.hpp"
#include "campaign_rules.hpp"

namespace st2::campaign {

inline bind::Var<u8*> CorpusManager{"campaign", "g_CorpusManager"};
inline bind::Fn<void(u8* manager, u8* entry, u64, u16 flags)> CorpusUnlock{"campaign", "CorpusUnlock"};      // with the game's notice

class Corpus {
public:
    void SessionStart() {
        made_ = false;
        asked_at_ = 0;
        table_ = {};
        if (session::Update u; !session::HostRole() && session::Get(MakeKey(kCorpus, 0), u)) Learn(u);
    }
    void NewWorld(bool loaded) { if (loaded) tried_ = wanted_ = {}, asked_at_ = 0, next_ = 0; }
    void OnAsk(const CorpusBits& b) { for (std::size_t i = 0; i < b.size(); ++i) wanted_[i] |= b[i]; }
    void Step() {
        for (const auto& u : session::Updates(kCorpus)) Learn(u);
        if (!g_f.acting || !g_f.settled || !g_f.quiet || g_f.now < next_) return;
        next_ = g_f.now + 1000;
        const std::vector<Entry> all = All();
        if (all.empty()) return;
        here_ = {};
        for (std::size_t i = 0; i < all.size(); ++i) if (At<u16>(all[i].second, 0x10) & 4) here_[i / 8] |= static_cast<u8>(1 << i % 8);
        // A few at a time, so that their notices can be read. The game itself turns down an older version of an entry: that one is not tried again.
        const CorpusBits& goal = g_f.host ? wanted_ : table_;
        int left = 3;
        for (std::size_t i = 0; i < all.size() && left; ++i) {
            const u8 bit = static_cast<u8>(1 << i % 8);
            if (!(goal[i / 8] & bit) || here_[i / 8] & bit || tried_[i / 8] & bit) continue;
            tried_[i / 8] |= bit;
            CorpusUnlock(*CorpusManager, all[i].second, 0, 0);
            here_[i / 8] |= bit;
            --left;
            Count("corpus_opened")++;
        }
        if (g_f.host) {
            if (made_ && here_ == table_) return;
            if (!made_ && !(made_ = session::Create(MakeKey(kCorpus, 0)))) return;
            if (session::Put(MakeKey(kCorpus, 0), 0, here_)) table_ = here_;
        } else if (g_f.guest && CorpusNews(here_, table_) && g_f.now - asked_at_ > 10000) {
            if (Tell(kHost, kAskCorpus, here_)) asked_at_ = g_f.now, Count("corpus_asked")++;
        }
    }
    std::string State() const { return Json().Int("open", CorpusCount(here_)).Int("shared", CorpusCount(table_)).Bool("differ", here_ != table_).Object(); }
    std::string List() const { return Json().Int("entries", static_cast<i64>(All().size())).Raw("corpus", State()).Fields(); }
    static std::string Press() {      // opens the first closed entry, as a script would
        for (const Entry& e : All()) if (!(At<u16>(e.second, 0x10) & 4)) { CorpusUnlock(*CorpusManager, e.second, 0, 0); return {}; }
        return "all are open";
    }

private:
    using Entry = std::pair<u32, u8*>;
    static std::vector<Entry> All() {      // by number: that is the same in all games, the order in memory need not be
        std::vector<Entry> v;
        u8* m = CorpusManager ? *CorpusManager : nullptr;
        const i32 n = m && At<u8>(m, 0x31A92) ? At<i32>(m, 0x6418) : 0;
        for (i32 i = 0; i < n && i < 800; ++i) if (u8* e = m + 0x1918 + i * 0x18; const u8* data = At<u8*>(e, 8)) v.push_back({At<u32>(data, 0x58), e});
        std::sort(v.begin(), v.end());
        return v;
    }
    void Learn(const session::Update& u) { if (CorpusBits b; !session::HostRole() && Unpack(u, 0, b)) table_ = b; }

    CorpusBits here_{}, table_{}, wanted_{}, tried_{};      // open in this game; for everybody; asked for by guests; tried in this world
    u64 next_ = 0, asked_at_ = 0;
    bool made_ = false;
};

} // namespace st2::campaign
