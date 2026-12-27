// Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
// Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
#pragma once
// Made-up states for looking at every page (--screenshot) without a game, Steam or friends.
#include <string>
#include <vector>

#include "../ui/app.hpp"

namespace st2::ui {

struct Mock { const char* name; Page page; };
const std::vector<Mock>& Mocks();                                      // the first is the usual state
bool ApplyMock(const std::string& name, Launcher& launcher, App& app);  // false: no such state

} // namespace st2::ui
