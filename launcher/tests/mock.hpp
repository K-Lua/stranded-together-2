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
