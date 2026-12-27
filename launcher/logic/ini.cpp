// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#include "ini.hpp"

#include "util.hpp"

namespace st2 {
namespace {
// A comment starts with ';' at the start of the value or after a blank.
std::size_t CommentAt(std::string_view v) {
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i] == ';' && (i == 0 || v[i - 1] == ' ' || v[i - 1] == '\t')) return i;
    return v.npos;
}
}  // namespace

Ini Ini::Parse(std::string_view text) {
    Ini ini;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    while (!text.empty()) {
        const std::size_t n = text.find('\n');
        std::string_view line = text.substr(0, n);
        if (line.ends_with('\r')) line.remove_suffix(1);
        ini.lines_.emplace_back(line);
        if (n == text.npos) break;
        text.remove_prefix(n + 1);
    }
    return ini;
}

int Ini::Find(std::string_view section, std::string_view key, int& end) const {
    bool inside = false;
    end = -1;
    for (int i = 0; i < static_cast<int>(lines_.size()); ++i) {
        const std::string line = Trim(lines_[i]);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            inside = SameText(Trim(std::string_view(line).substr(1, line.find(']') - 1)), section);
            if (inside) end = i + 1;
            continue;
        }
        if (!inside) continue;
        end = i + 1;
        if (SameText(Trim(std::string_view(line).substr(0, line.find('='))), key)) return i;
    }
    return -1;
}

std::string Ini::Get(std::string_view section, std::string_view key, std::string_view fallback) const {
    int end;
    const int at = Find(section, key, end);
    if (at < 0) return std::string(fallback);
    const std::size_t eq = lines_[at].find('=');
    if (eq == std::string::npos) return std::string(fallback);
    const std::string_view v = std::string_view(lines_[at]).substr(eq + 1);
    return Trim(v.substr(0, CommentAt(v)));
}

void Ini::Set(std::string_view section, std::string_view key, std::string_view value) {
    int end;
    const int at = Find(section, key, end);
    const std::string line = std::string(key) + '=' + std::string(value);
    if (at >= 0) {
        const std::size_t eq = lines_[at].find('=');
        const std::string rest = eq == std::string::npos ? "" : lines_[at].substr(eq + 1);
        const std::size_t c = CommentAt(rest);
        lines_[at] = c == rest.npos ? line : line + " " + rest.substr(c);
    } else if (end >= 0) {
        lines_.insert(lines_.begin() + end, line);
    } else {
        if (!lines_.empty() && !Trim(lines_.back()).empty()) lines_.emplace_back();
        lines_.push_back('[' + std::string(section) + ']');
        lines_.push_back(line);
    }
}

std::string Ini::Text() const {
    std::string s;
    for (const std::string& l : lines_) s += l + '\n';
    return s;
}

} // namespace st2
