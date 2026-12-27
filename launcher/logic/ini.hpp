// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// An ini file that keeps what it does not know: other keys, comments and the order of lines stay as they are.
#include <string>
#include <string_view>
#include <vector>

namespace st2 {

class Ini {
public:
    static Ini Parse(std::string_view text);
    std::string Get(std::string_view section, std::string_view key, std::string_view fallback = {}) const;
    void Set(std::string_view section, std::string_view key, std::string_view value);
    std::string Text() const;

private:
    // The line of a key, or -1; `end` is where a new key of the section belongs (-1: there is no such section).
    int Find(std::string_view section, std::string_view key, int& end) const;
    std::vector<std::string> lines_;
};

} // namespace st2
