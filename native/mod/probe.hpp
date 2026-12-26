#pragma once
// Looking into the running game from a test run's pipe: read, write, call, trace. Nobody else has a pipe.
#include "common.hpp"
namespace st2::probe {
bool Is(const std::string& command);
std::string Run(const std::vector<std::string>& args);   // JSON
extern const std::vector<std::string> kHelp;
}
