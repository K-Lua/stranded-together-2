// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
// How structures look and sound: hologram, music, the water of a hot spring, the colours of a private room. Research: docs/re/world.md 18.
//
// Each structure keeps up to six such choices, with its save record and without a need for its body. The game also picks one by chance when a
// structure is finished, each game its own; the host's counts.
#include "world_things.hpp"

namespace st2 {
namespace {
using namespace shared_world;
using namespace things;

bind::Var<u8*> Mgr{"looks", "ConstructionManagerPtr"};
bind::Fn<u8*(u8* mgr, u32 id)> FindById{"looks", "Construction_FindObjectById"};

#pragma pack(push, 1)
struct RowWire { u64 world = 0; u8 set = 0; u32 value[kLookKinds]{}; };
struct WordWire { u32 id = 0; u8 kind = 0, on = 0; u32 value = 0; };
#pragma pack(pop)

Looks Read(const u8* o) {
    Looks l;
    for (unsigned i = 0; i < kLookKinds; ++i) l.Put(i, At<u8>(o, 0x2F8 + 8 * i) != 0, At<u32>(o, 0x2FC + 8 * i));
    return l;
}
template <class R, class... A> R Virtual(u8* o, unsigned slot, A... a) { return reinterpret_cast<R (*)(u8*, A...)>(At<void*>(At<void*>(o, 0), slot))(o, a...); }
// By the structure's own functions: a hot spring does more than others. A value of 0 would let the game pick one by chance.
void Dress(u8* o, unsigned kind, bool on, u32 value) {
    u64 was = 0;
    if (!on) Virtual<void>(o, 0x2D8, static_cast<i32>(kind), &was);
    else if (!value) return;
    else if (kind < 4) Virtual<void>(o, 0x2C8, value, static_cast<i32>(kind), &was);
    else Virtual<void>(o, 0x2D0, value, static_cast<i32>(kind), static_cast<u8>(kind - 4), &was);
}
std::vector<u8*> Structures() {
    Srw l(*Mgr + 0x60, false);
    const u32 n = At<u32>(*Mgr, 0xB8);
    u8** p = At<u8**>(*Mgr, 0xC0);
    std::vector<u8*> v;
    if (p && n < 20000) for (u32 i = 0; i < n; ++i) if (p[i] && !At<u8>(p[i], 0x3CC)) v.push_back(p[i]);     // +0x3CC: on its way out
    return v;
}
u32 IdOf(const u8* o) { return At<u32>(o, 0x70); }

class StructureLooks : public Feature {
public:
    StructureLooks() : Feature("looks", 48) {}
    void Types() override {
        TypeInfo t;
        t.interval_ms = 250;
        t.priority = 0;
        session::Define(kLooks, "looks", t);
        line_.Open([this](PlayerId, Reader& r) {               // host: what a guest's player chose
            const WordWire w = r.Pod<WordWire>();
            if (!r.done() || w.kind >= kLookKinds || !Mgr || !*Mgr) return;
            if (wish_.size() >= 256 && !wish_.contains(w.id)) return;
            Looks& l = wish_[w.id];
            if (u8* o = FindById(*Mgr, w.id)) l = Read(o);      // not here: he built it a moment ago, and it is on its way
            l.Put(w.kind, w.on != 0, w.value);
            tries_.erase(w.id);
            Publish();
            ++counters["by_guests"];
        });
    }
    void SessionStart() override {
        rows_.clear();
        for (const session::Update& u : session::All(kLooks)) Learn(u);
    }
    void Before(float) override {
        if (session::Guest()) for (const session::Update& u : session::Updates(kLooks)) Learn(u);
        if (line_.Turned()) { last_.clear(); tries_.clear(); wish_.clear(); }
        const Words::Side side = line_.side();
        const u64 now = NowMs();
        if (side == Words::nowhere || !Mgr || !*Mgr || now < next_ms_) return;
        next_ms_ = now + 750;
        if (side == Words::host) { Publish(); return; }
        const std::vector<u8*> all = Structures();
        for (u8* o : all) Tell(o);
        if (line_.Calm())
            for (u8* o : all)
                if (const auto r = rows_.find(IdOf(o)); r != rows_.end() && r->second.world == line_.world()) {
                    Looks want{r->second.set, {}};
                    std::copy_n(r->second.value, kLookKinds, want.value);
                    if (Follow(o, want)) last_[IdOf(o)] = Read(o);
                }
    }

    std::string Command(const std::vector<std::string>& a) override {
        if (!g_world.in || !Mgr || !*Mgr) return Fail("no world");
        const std::string c = a.empty() ? "state" : a[0];
        if (c == "state" || c == "hash") {
            std::map<u32, Looks> v;
            for (const u8* o : Structures()) if (const Looks l = Read(o); l.set) v[IdOf(o)] = l;
            u64 h = Hash(nullptr, 0);
            for (const auto& [id, l] : v) h = Hash(&l, sizeof l, Hash(&id, sizeof id, h));
            Json j;
            j.Raw("hash", Hex(h)).Int("n", static_cast<i64>(v.size())).Int("rows", static_cast<i64>(session::Count(kLooks))).Int("unconfirmed", static_cast<i64>(line_.open()));
            if (c == "hash") return Ok(j.Fields());
            return Ok(j.Raw("looks", JsonList(v, [](const auto& x) { return Text(x.first, x.second); })).Fields());
        }
        u8* o = a.size() >= 2 ? FindById(*Mgr, static_cast<u32>(std::strtoul(a[1].c_str(), nullptr, 10))) : nullptr;
        if (!o) return Fail("state | hash | show <id> | set <id> <kind 0-5> <value> | clear <id> <kind>");
        const unsigned kind = a.size() >= 3 ? static_cast<unsigned>(std::strtoul(a[2].c_str(), nullptr, 10)) % kLookKinds : 0;
        if (c == "set" && a.size() == 4) Dress(o, kind, true, static_cast<u32>(std::strtoul(a[3].c_str(), nullptr, 0)));      // what its menu does
        if (c == "clear" && a.size() == 3) Dress(o, kind, false, 0);
        return Ok("\"looks\":" + Text(IdOf(o), Read(o)));
    }

private:
    static std::string Text(u32 id, const Looks& l) {
        std::string s;
        for (unsigned i = 0; i < kLookKinds; ++i) s += (i ? "," : "[") + (l.Has(i) ? std::to_string(l.value[i]) : "null");
        return Json().Int("id", id).Raw("is", s + "]").Object();
    }
    void Learn(const session::Update& u) {
        const u32 id = static_cast<u32>(u.id());
        RowWire w;
        tries_.erase(id);
        if (u.removed || u.data.empty() || !Load(u.data[0], w)) rows_.erase(id); else rows_[id] = w;
    }
    void Tell(u8* o) {
        const Looks now = Read(o);
        const auto [i, fresh] = last_.try_emplace(IdOf(o), now);
        if (fresh || i->second == now) return;
        for (unsigned k = 0; k < kLookKinds; ++k) {
            if (now.Same(i->second, k)) continue;
            Bytes b;
            things::Add(b, WordWire{IdOf(o), static_cast<u8>(k), now.Has(k), now.value[k]});
            line_.Say(std::move(b));
            ++counters["told"];
        }
        i->second = now;
    }
    // True: it was changed. A structure that does not take a look is not asked for ever.
    bool Follow(u8* o, const Looks& want) {
        const Looks here = Read(o);
        if (here == want || ++tries_[IdOf(o)] > 5) return false;
        for (unsigned k = 0; k < kLookKinds; ++k) if (!here.Same(want, k)) Dress(o, k, want.Has(k), want.value[k]);
        ++counters["set"];
        return true;
    }
    void Publish() {
        for (auto i = wish_.begin(); i != wish_.end();) {
            u8* o = FindById(*Mgr, i->first);
            if (o) Follow(o, i->second);
            i = o ? wish_.erase(i) : std::next(i);
        }
        for (const u8* o : Structures()) {
            const Looks l = Read(o);
            const ObjKey key = MakeKey(kLooks, IdOf(o));
            Looks& told = last_[IdOf(o)];
            if (told == l) continue;                               // also where nothing was ever chosen: no row
            told = l;
            RowWire w{line_.world(), l.set, {}};
            std::copy_n(l.value, kLookKinds, w.value);
            session::Create(key);
            session::Put(key, 0, w);
        }
        if (now_world_ == line_.world()) return;
        now_world_ = line_.world();
        for (const session::Update& u : session::All(kLooks)) {      // of the world before
            RowWire w;
            if (u.data.empty() || !Load(u.data[0], w) || w.world != now_world_) session::Remove(u.key);
        }
    }

    Words line_{kEvLooks};
    std::map<u32, Looks> last_;                                 // as it was when it was last looked at; on the host also: as the table has it
    std::map<u32, RowWire> rows_;                               // guest
    std::map<u32, Looks> wish_;                                 // host: chosen by a guest, and still to be done
    std::map<u32, int> tries_;
    u64 next_ms_ = 0, now_world_ = 0;
} g_feature;
} // namespace
} // namespace st2
