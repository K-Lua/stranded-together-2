// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "feature.hpp"

#include <algorithm>

#include "json.hpp"
#include "transfer.hpp"

namespace st2 {
namespace { std::mutex g_note_mutex; }

std::vector<Feature*>& Features() { static std::vector<Feature*> v; return v; }
Feature::Feature(const char* n, int o) : name(n), order(o) {
    auto& v = Features();
    v.insert(std::upper_bound(v.begin(), v.end(), this, [](const Feature* a, const Feature* b) { return a->order < b->order; }), this);
}
Feature* FindFeature(const std::string& name) { for (Feature* f : Features()) if (name == f->name) return f; return nullptr; }
void Feature::Note(const std::string& text) {
    std::lock_guard l(g_note_mutex);
    if (note == text) return;
    note = text;
    Log("%s: %s", name, text.c_str());
}
bool Feature::Acting() { return session::Up() && g_world.in && transfer::InSession(); }
std::string Feature::Fail(const std::string& why) { return Json().Bool("ok", false).Str("error", why).Object(); }
std::string Feature::Ok(const std::string& fields) { return "{\"ok\":true" + (fields.empty() ? "" : "," + fields) + "}"; }

} // namespace st2
