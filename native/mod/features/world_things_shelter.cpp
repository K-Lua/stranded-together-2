// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// The animals in the shelter, and those that were set free. Research: docs/re/world.md 16.
//
// A delivered animal comes into the list of the game that hands it in, and only there; an order to set one free moves it to its place out in the
// world. Shared is how many of a kind are where: which of two foxes it is nobody can tell. Where in the shelter one stands is each game's own.
#include "world_things.hpp"

namespace st2 {
namespace things {
namespace {
std::atomic<u32> g_loads{0};
}
u32 Loads() { return g_loads; }
} // namespace things

namespace {
using namespace shared_world;
using namespace things;

bind::Var<u8*> Mgr{"shelter", "ShelterManagerPtr"};
bind::Fn<void(u8* mgr, u32 species, u32 variant)> AddAnimal{"shelter", "Shelter_Add"};
bind::Fn<void(u8* mgr, u8* record)> RemoveAnimal{"shelter", "Shelter_Remove"};
bind::Fn<bool(u8* mgr, u8* record, u8 keep)> Unplace{"shelter", "Shelter_Unplace"};
bind::Fn<u8*(u8* to, const u8* from)> CopyRecord{"shelter", "Shelter_CopyRecord"};
bind::Fn<void(void* list, const u8* record)> PushRecord{"shelter", "Shelter_PushRecord"};
bind::Fn<void(u8* mgr)> Offers{"shelter", "Shelter_Offers"};
bind::Fn<void(void* unused, u8* reader)> LoadSave{"shelter", "Shelter_Load"};
bind::Fn<void(void* pointer)> ClearWeak{"shelter", "WeakPtr_Clear"};

constexpr u32 kFirstSpecies = 0x12, kLastSpecies = 0x1C;
#pragma pack(push, 1)
struct Totals { u32 ever = 0, kinds = 0; };                 // how many were ever brought, and which kinds
struct Count { Kind k; short n = 0; };
#pragma pack(pop)

decltype(LoadSave)::Ptr o_load = nullptr;
void OnLoad(void* unused, u8* reader) { o_load(unused, reader); ++g_loads; }

struct List { i32 count, capacity; u8* first; };
List* ListAt(u8* m, u8 n) {
    if (!n) return &At<List>(m, 0x10);
    u8* p = At<u8*>(m, 0x48);
    return p && n <= At<i32>(m, 0x40) ? &At<List>(p, 0x38u * (n - 1u) + 0x18) : nullptr;
}
bool Sane(const Kind& k) { return k.species >= kFirstSpecies && k.species <= kLastSpecies && k.variant < 4; }
Animals Read(u8* m) {
    Animals a;
    for (u8 n = 0; List* l = ListAt(m, n); ++n)
        for (i32 i = 0; l->first && i < l->count && i < 256; ++i)
            if (const Kind k{n, static_cast<u8>(At<u32>(l->first, 0x80u * i)), static_cast<u8>(At<u32>(l->first, 0x80u * i + 0x1C))}; Sane(k)) ++a[k];
    return a;
}
// One that a player carries out at this moment is the one that is set free, and the last to be taken away for any other reason.
u8* Find(u8* m, const Kind& k, bool carried) {
    u8* any = nullptr;
    List* l = ListAt(m, k.list);
    for (i32 i = 0; l && l->first && i < l->count; ++i) {
        u8* r = l->first + 0x80 * static_cast<i64>(i);
        if (At<u32>(r, 0) != k.species || At<u32>(r, 0x1C) != k.variant) continue;
        if ((At<u64>(r, 0x38) != 0) == carried) return r;
        any = r;
    }
    return any;
}
void Changed(u8* m, u8 list) { if (list && !ListAt(m, list)) return; if (list) At<u8>(At<u8*>(m, 0x48), 0x38u * (list - 1u) + 0x30) = 1; else At<u8>(m, 0x60) = 1; }
// What the terminal does when the order to set one free is handed in.
void Move(u8* m, u8* r, u8 to) {
    List* l = ListAt(m, to);
    if (!r || !l || l->count >= kPlaceFull) return;
    At<u64>(r, 0x38) = 0;
    Unplace(m, r, 0);
    alignas(16) u8 copy[0x80]{};
    CopyRecord(copy, r);
    At<u32>(r, 0x34) = 0;                                      // the likes given to it go with the copy
    RemoveAnimal(m, r);
    copy[0x79] = 1;
    PushRecord(l, copy);
    ClearWeak(copy + 0x40);
    Changed(m, to);
}
void Do(u8* m, const Step& s) {
    switch (s.what) {
    case Step::remove: if (u8* r = Find(m, s.k, false)) RemoveAnimal(m, r); break;
    case Step::move: Move(m, Find(m, {0, s.k.species, s.k.variant}, true), s.k.list); break;
    case Step::add:
        AddAnimal(m, s.k.species, s.k.variant);
        if (s.k.list) Move(m, Find(m, {0, s.k.species, s.k.variant}, false), s.k.list);
    }
    Changed(m, s.k.list);
    Changed(m, 0);
}
Totals Ever(u8* m) { return {At<u32>(m, 0x58), At<u32>(m, 0x5C)}; }
bool Counts(Reader& r, Animals& a) {
    for (u16 n = r.U16(); n--;) { const Count c = r.Pod<Count>(); if (!r.ok() || !Sane(c.k) || c.k.list > 64) return false; a[c.k] = c.n; }
    return r.done() && Fits(a);
}
void Write(Bytes& b, const Totals& t, const Animals& a) {
    things::Add(b, t);
    things::Add(b, static_cast<u16>(a.size()));
    for (const auto& [k, n] : a) things::Add(b, Count{k, static_cast<short>(n)});
}

class Shelter : public Feature {
public:
    Shelter() : Feature("shelter", 46) {}
    void Types() override {
        line_.Open([this](PlayerId, Reader& r) {               // host: what a guest's player did
            const Totals more = r.Pod<Totals>();
            Animals d;
            if (!Counts(r, d) || !Mgr || !*Mgr) return;
            u8* m = *Mgr;
            const Totals was = Ever(m);
            for (const Step& s : Steps(d)) Do(m, s);
            At<u32>(m, 0x58) = was.ever + std::min(more.ever, 100u);
            At<u32>(m, 0x5C) = was.kinds | more.kinds;
            Offers(m);                                          // his delivery asked this in his game: which animal may be set free next
            ++counters["by_guests"];
            Publish(m);
        });
    }
    void Setup() override {
        if (!hook::Install(LoadSave, &OnLoad, &o_load)) { state = FeatureState::failed; Feature::Note("a hook is missing: every game has its own animals"); }
    }
    void SessionStart() override {
        have_ = false;
        for (const session::Update& u : session::All(kBroken)) Learn(u);
    }
    void Before(float) override {
        if (session::Guest()) for (const session::Update& u : session::Updates(kBroken)) Learn(u);
        fresh_ |= line_.Turned();
        const Words::Side side = line_.side();
        const u64 now = NowMs();
        if (side == Words::nowhere || !Mgr || !*Mgr || now < next_ms_) return;
        next_ms_ = now + 500;
        u8* m = *Mgr;
        if (side == Words::host) { Publish(m); return; }
        if (!std::exchange(fresh_, false)) Tell(m);
        Remember(m);
        if (!line_.Calm() || !have_ || row_world_ != line_.world()) return;
        const Animals d = things::Changed(row_, last_);
        const Totals ever = Ever(m);
        if (d.empty() && ever.ever == ever_.ever && ever.kinds == ever_.kinds) return;
        for (const Step& s : Steps(d)) Do(m, s);
        At<u32>(m, 0x58) = ever_.ever;
        At<u32>(m, 0x5C) = ever_.kinds;
        Remember(m);
        ++counters["set"];
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (!g_world.in || !Mgr || !*Mgr) return Fail("no world");
        u8* m = *Mgr;
        const std::string c = a.empty() ? "state" : a[0];
        const auto arg = [&](std::size_t i) { return static_cast<u32>(i < a.size() ? std::strtoul(a[i].c_str(), nullptr, 10) : 0); };
        if (c == "state" || c == "hash") {
            Bytes b;
            Write(b, Ever(m), Read(m));
            Json j;
            j.Raw("hash", Hex(Hash(b.data(), b.size()))).Int("ever", Ever(m).ever).Int("kinds", Ever(m).kinds).Int("unconfirmed", static_cast<i64>(line_.open()));
            if (c == "hash") return Ok(j.Fields());
            j.Raw("animals", JsonList(Read(m), [](const auto& x) { return Json().Int("list", x.first.list).Int("species", x.first.species).Int("variant", x.first.variant).Int("n", x.second).Object(); }));
            std::string places = "[";
            for (u8 n = 1; ListAt(m, n); ++n) {
                const u8* res = At<u8*>(At<u8*>(m, 0x48), 0x38u * (n - 1u));
                if (n > 1) places += ',';
                places += Json().Str("id", Str(At<Guid>(res, 0x10))).Int("species", At<u32>(res, 0x30)).Object();
            }
            return Ok(j.Raw("places", places + "]").Fields());
        }
        if (c == "bring" && a.size() == 3 && Sane({0, static_cast<u8>(arg(1)), static_cast<u8>(arg(2))})) {     // what the terminal does at a delivery
            AddAnimal(m, arg(1), arg(2));
            At<u8>(m, 0x60) = 1;
            Offers(m);
            return Ok();
        }
        if (c == "free" && a.size() >= 3) {                    // and when one is set free; without a place it is only gone
            u8* r = Find(m, {0, static_cast<u8>(arg(1)), static_cast<u8>(arg(2))}, true);
            if (r && a.size() == 3) { RemoveAnimal(m, r); Changed(m, 0); return Ok(); }
            if (!r || !arg(3) || !ListAt(m, static_cast<u8>(arg(3)))) return Fail("no such animal or place");
            Move(m, r, static_cast<u8>(arg(3)));
            return Ok();
        }
        return Fail("state | hash | bring <species 18-28> <variant 0-3> | free <species> <variant> [place]");
    }

private:
    void Learn(const session::Update& u) {
        if (u.id() != kShelterRow || u.removed || u.data.empty()) return;
        Reader r(u.data[0]);
        const u64 world = r.U64();
        const Totals t = r.Pod<Totals>();
        Animals a;
        if (!Counts(r, a)) return;
        row_world_ = world;
        ever_ = t;
        row_ = std::move(a);
        have_ = true;
    }
    void Remember(u8* m) { last_ = Read(m); last_ever_ = Ever(m); }
    void Tell(u8* m) {
        const Animals d = things::Changed(Read(m), last_);
        const Totals t = Ever(m);
        if (d.empty() && t.ever == last_ever_.ever) return;
        Bytes b;
        Write(b, {t.ever > last_ever_.ever ? t.ever - last_ever_.ever : 0, t.kinds}, d);
        line_.Say(std::move(b));
        ++counters["told"];
    }
    void Publish(u8* m) {
        Bytes b;
        things::Add(b, line_.world());
        Write(b, Ever(m), Read(m));
        const ObjKey key = MakeKey(kBroken, kShelterRow);
        session::Create(key);
        session::Set(key, 0, b);                               // the same again costs nothing
    }

    Words line_{kEvShelter};
    Animals last_, row_;                                       // guest: his game when it was last looked at; the host's
    Totals last_ever_, ever_;
    u64 row_world_ = 0, next_ms_ = 0;
    bool have_ = false, fresh_ = true;
} g_feature;
} // namespace
} // namespace st2
