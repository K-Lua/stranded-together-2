#pragma once
// The control pipe (test runs): one command per line, one line of JSON back. Commands run on the game's thread.
#include "common.hpp"
namespace st2::pipe {
void Start();      // if test.pipe is set
void Frame();      // game thread: answers what is waiting
void Stop();
std::string Run(const std::string& line);
}
