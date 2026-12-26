#include "bind.hpp"

#include <thread>

namespace st2::bind {
namespace {
struct Known { const char* name; u32 rva; const char* sig; u32 disp, next; };
const Known kKnown[] = {
#include "bindings.gen.inc"
    {nullptr, 0, "", 0, 0}};
std::vector<Item*>& Items() { static std::vector<Item*> v; return v; }

struct Sig {
    std::vector<u8> bytes, mask;
    explicit Sig(const char* s) {
        for (; *s; s += s[2] ? 3 : 2) {
            const bool wild = *s == '?';
            bytes.push_back(wild ? 0 : static_cast<u8>(std::strtoul(std::string(s, 2).c_str(), nullptr, 16)));
            mask.push_back(wild ? 0 : 0xFF);
        }
    }
    bool Match(const u8* p) const {
        for (std::size_t i = 0; i < bytes.size(); ++i) if ((p[i] & mask[i]) != bytes[i]) return false;
        return true;
    }
};
u8 *g_text = nullptr, *g_text_end = nullptr;

u8* Search(const Sig& s, unsigned& hits) {
    // The first bytes of a signature are never wild; memchr on the rarest of the first few would be faster, but this runs once per
    // game update at most, on several threads.
    u8* found = nullptr;
    hits = 0;
    const u8* end = g_text_end - s.bytes.size();
    for (const u8* p = g_text; p < end; ++p) {
        p = static_cast<const u8*>(std::memchr(p, s.bytes[0], static_cast<std::size_t>(end - p)));
        if (!p) break;
        if (s.Match(p)) { if (++hits > 1) return nullptr; found = const_cast<u8*>(p); }
    }
    return found;
}
u8* Target(const Known& k, u8* at) {
    if (!k.next) return at;
    i32 d;
    std::memcpy(&d, at + k.disp, 4);
    return at + k.next + d;
}
}  // namespace

Item::Item(const char* f, const char* n) : feature(f), name(n) { Items().push_back(this); }
u8* Base() { static u8* const b = reinterpret_cast<u8*>(GetModuleHandleW(nullptr)); return b; }

void Resolve(bool& known) {
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(Base() + reinterpret_cast<const IMAGE_DOS_HEADER*>(Base())->e_lfanew);
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    g_text = Base() + s->VirtualAddress;
    g_text_end = g_text + s->Misc.VirtualSize;
    known = nt->FileHeader.TimeDateStamp == 1782427206u;
    std::map<std::string, const Known*> by_name;
    for (const Known* k = kKnown; k->name; ++k) by_name[k->name] = k;
    std::atomic<std::size_t> next{0};
    std::atomic<unsigned> searched{0}, lost{0};
    auto& items = Items();
    const auto work = [&] {
        for (std::size_t i; (i = next++) < items.size();) {
            Item& it = *items[i];
            const auto k = by_name.find(it.name);
            if (k == by_name.end()) { ++lost; LogError("binding %s is not in bindings.gen.inc: run genbindings.py", it.name); continue; }
            const Known& w = *k->second;
            if (known) {
                // A function's first bytes still have to be the expected ones: another tool may have changed the game in memory.
                if (*w.sig && !w.next && !Sig(w.sig).Match(Base() + w.rva)) { ++lost; LogError("%s: the game's code was changed by something else", it.name); continue; }
                it.at = Base() + w.rva;
                continue;
            }
            if (!*w.sig) { ++lost; continue; }
            unsigned hits = 0;
            ++searched;
            if (u8* p = Search(Sig(w.sig), hits)) it.at = Target(w, p);
            else { ++lost; Log("binding %s: %u matches", it.name, hits); }
        }
    };
    if (known) work();
    else {
        std::vector<std::thread> t;
        for (int i = 0; i < 8; ++i) t.emplace_back(work);
        for (auto& x : t) x.join();
    }
    Log("bindings: %zu, searched %u, not found %u (%s build)", items.size(), searched.load(), lost.load(), known ? "known" : "unknown");
}

std::vector<std::string> Missing(const std::string& feature) {
    std::vector<std::string> v;
    for (const Item* i : Items()) if (!i->at && feature == i->feature) v.push_back(i->name);
    return v;
}

} // namespace st2::bind
